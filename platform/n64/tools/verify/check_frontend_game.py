#!/usr/bin/env python3
"""Run the production N64 frontend with the actual shared session and fake media on the host."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
from workspace import ROOT, file_identity as identity

N64 = ROOT / "platform/n64"
SOURCES = [
    *(
        N64 / name
        for name in (
            "tests/frontend/frontend-game-host.c",
            "src/frontend/frontend.c",
            "src/frontend/local_selection.c",
            "src/frontend/records_frontend.c",
        )
    ),
    *(
        ROOT / "runtime" / f"{name}.c"
        for name in (
            "session",
            "records",
            "records_ui",
            "selection",
            "selection_art",
            "ending",
            "movie",
            "attract",
            "cabinet_ui",
        )
    ),
]
ASSETS = (
    "selection-ui.bin",
    "selection-art.bin",
    "ending-metadata.bin",
    "cabinet-title.bin",
    "records-attract.bin",
)
LIBDRAGON = """#pragma once
#include <stdint.h>
#include <stddef.h>
#include <assert.h>
#include <stdarg.h>
#include "surface.h"
typedef struct {int free;} heap_stats_t;
void sys_get_heap_stats(heap_stats_t*);
uint64_t get_ticks(void);
#define CachedAddr(p) (p)
#define TIMER_MICROS(t) ((unsigned)(t))
#define assertf(c,...) assert(c)
static inline surface_t surface_make_linear(void*p,unsigned f,unsigned w,unsigned h){(void)f;(void)w;(void)h;return(surface_t){.buffer=p,.width=w,.height=h,.stride=w*2};}
#define FMT_RGBA16 2
static inline void graphics_set_color(uint32_t fore,uint32_t back){(void)fore;(void)back;}
static inline void graphics_draw_text(surface_t *fb,int x,int y,const char *text){
    (void)fb;(void)x;(void)y;(void)text;
}
static inline void debugf(const char *format,...){(void)format;}
#define TICKS_PER_SECOND 46875000u
int dfs_rom_size(const char *);
void data_cache_hit_writeback(const volatile void *,unsigned long);
void data_cache_hit_invalidate(volatile void *,unsigned long);
void data_cache_hit_writeback_invalidate(volatile void *,unsigned long);
void data_cache_writeback_invalidate_all(void);
void sys_hw_memset16(void *,uint16_t,size_t);
void rdpq_attach(const surface_t *,const surface_t *);
void rdpq_set_mode_copy(_Bool);
void rdpq_set_mode_standard(void);
enum {FILTER_BILINEAR,DITHER_BAYER_NONE,DITHER_NONE_NONE,TILE0};
#define RGBA32(...) 0
#define RDPQ_COMBINER1(...) 0
static inline void rdpq_mode_combiner(unsigned mode){(void)mode;}
static inline void rdpq_set_prim_color(unsigned color){(void)color;}
static inline void rdpq_set_env_color(unsigned color){(void)color;}
static inline void rdpq_triangle(const int *fmt,const float *a,const float *b,const float *c){
    (void)fmt;(void)a;(void)b;(void)c;
}
static const int test_trifmt_tex = 0;
#define TRIFMT_TEX test_trifmt_tex
static inline void rdpq_tex_upload_sub(int tile,const surface_t *tex,const void *parms,
                                       int x0,int y0,int x1,int y1){
    (void)tile;(void)tex;(void)parms;(void)x0;(void)y0;(void)x1;(void)y1;
}
void rdpq_mode_filter(int);
void rdpq_mode_dithering(int);
typedef struct {float scale_x,scale_y;_Bool filtering;} rdpq_blitparms_t;
void rdpq_tex_blit(const surface_t *,float,float,const rdpq_blitparms_t *);
void rdpq_detach_wait(void);
"""
SURFACE = """#pragma once
#include <stdint.h>
typedef struct {uint16_t flags,width,height,stride;void *buffer;} surface_t;
#define SURFACE_FLAGS_TEXFORMAT 0x001f
#define SURFACE_FLAGS_OWNEDBUFFER 0x0020
#define SURFACE_FLAGS_TEXINDEX 0x0f00
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument(
        "--assets",
        type=Path,
        default=Path(
            os.environ.get("N64_FMV_ATTRACT_FRAMES_DIR", ROOT / "assets/generated/selection")
        ),
    )
    args = parser.parse_args()
    out = (ROOT / args.output).resolve()
    out.mkdir(parents=True, exist_ok=False)
    (out / "libdragon.h").write_text(LIBDRAGON)
    (out / "surface.h").write_text(SURFACE)
    inputs = {
        str(path): identity(path) for path in [*SOURCES, *(args.assets / name for name in ASSETS)]
    }
    command = [
        "cc",
        "-std=gnu11",
        "-O1",
        "-g",
        "-w",
        "-DKI_EFFECT_OPTIONS=1",
        "-DKI_RECORDS_BACKDROP_EXTERNAL=1",
        "-DKI_MOVIE_FAST_IDCT=0",
        "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all",
        f"-I{out}",
        f"-I{ROOT}",
        f"-I{N64}",
        *map(str, SOURCES),
        "-lm",
        "-o",
        str(out / "check"),
    ]
    with (out / "build.log").open("w") as log:
        subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True, cwd=ROOT)
    run = subprocess.run([str(out / "check"), str(args.assets)], capture_output=True, text=True)
    (out / "check.log").write_text(run.stdout + run.stderr)
    assert run.returncode == 0, run.stdout + run.stderr
    line = next(line for line in run.stdout.splitlines() if line.startswith("FRONTEND_GAME "))
    row = {key: int(value) for key, value in re.findall(r"(\w+)=(\d+)", line)}
    assert (
        row["passed"] == 1
        and row["movie_calls"]
        and row["metadata_opens"] == 5
        and row["saves"] == 2
    ), row
    assert inputs == {path: identity(Path(path)) for path in inputs}, "Source drift during check"
    report = dict(
        passed=True,
        scope=__doc__,
        controls=row,
        sanitizers=["address", "undefined"],
        inputs=inputs,
        command=command,
        limitations="Actual frontend, session, selection, records and credits logic with "
        "file, audio, device and media stubs; no native boot, natural combat, EEPROM or cartridge.",
    )
    (out / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n")
    print(line)
    print(out / "acceptance.json")


if __name__ == "__main__":
    main()
