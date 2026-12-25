#!/usr/bin/env python3
"""Production forced-ROM routing/load_into guards with a host SDK-call mock.

ASan/UBSan check adapter ownership and the arena decoder. The SDK file reader
and physical cartridge access remain separate acceptance.
"""

import argparse
import json
import lzma
from pathlib import Path
import struct
import subprocess
import tempfile
from workspace import ROOT, file_sha256 as sha

MOCK = r"""
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
void mock_assert(const char *,...);
#define assertf(c,...) ((c)?(void)0:mock_assert(__VA_ARGS__))
bool debug_init_sdfs(const char *,int);
void debugf(const char *,...);
void *asset_load(const char *,int *);
FILE *asset_fopen(const char *,int *);
bool asset_loadf_into(FILE *,int *,void *,int *);
int dfs_open(const char *);int dfs_seek(unsigned,int,int);int dfs_size(unsigned);
int dfs_read(void *,int,int,unsigned);int dfs_close(unsigned);
"""
FIXTURE = r"""
#include "assets.h"
#include "cold_assets.h"
#include "platform/n64/third_party/lzma/LzmaDec.h"
#include <assert.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
static unsigned calls,opens,closes,live,peak,loads;
static int close_error;
void mock_assert(const char *format,...){(void)format;abort();}
bool debug_init_sdfs(const char*p,int n){(void)p;(void)n;abort();}
void debugf(const char*format,...){(void)format;}
void *asset_load(const char*p,int*n){(void)p;(void)n;abort();}
static FILE *fighter;
int dfs_open(const char*p){assert(!fighter&&!strcmp(p,"/fighter-stream.bin"));fighter=fopen("rom:/fighter-stream.bin","rb");return fighter?1:-1;}
int dfs_seek(unsigned h,int o,int w){assert(h==1&&fighter);return fseek(fighter,o,w);}
int dfs_size(unsigned h){(void)h;abort();}
int dfs_read(void*p,int n,int c,unsigned h){assert(h==1&&fighter);return (int)fread(p,1,n*c,fighter);}
int dfs_close(unsigned h){assert(h==1&&fighter);int r=fclose(fighter);fighter=NULL;return r;}
FILE *fixture_fopen(const char *path,const char *mode){
    ++calls;assert(!strncmp(path,"rom:/",5));assert(!strcmp(mode,"rb"));
    FILE*f=fopen(path,mode);if(f){++opens;++live;if(live>peak)peak=live;assert(live==1);}return f;
}
int fixture_fclose(FILE*f){assert(live==1);int result=fclose(f);--live;++closes;
    if(close_error){errno=EIO;return EOF;}return result;
}
bool asset_loadf_into(FILE*f,int*bytes,void*buffer,int*capacity){
    ++loads;assert(*bytes==37);if(*capacity<37){*capacity=37;return false;}
    assert(fread(buffer,1,37,f)==37);return true;
}
static unsigned services,stages;
FILE *asset_fopen(const char*p,int*n){(void)p;(void)n;abort();}
void ki_n64_audio_load_service(void){++services;}
bool ki_n64_audio_load_active(void){return false;}
bool ki_n64_cart64_stage_load(FILE*f,int n,void*b,unsigned c,int*o){
    char magic[4];++stages;assert(n==21&&c==64&&fread(magic,1,4,f)==4&&!memcmp(magic,"KIZ1",4));
    memset(b,0x5c,c);*o=64;return true;
}
static unsigned prob_setups;
SRes fixture_probs(CLzmaDec *d,const Byte *props,unsigned size,ISzAllocPtr alloc){
    ++prob_setups;
    return LzmaDec_AllocateProbs(d,props,size,alloc);
}

_Alignas(16) static unsigned char restored[180000],expected[180000];
static void check_preloads(const char *path,unsigned char *scratch,size_t extent){
    for(unsigned count=0;count<=2;count++){
        memset(restored,0xff,sizeof restored);
        bool borrowed=false;
        KiStagePreload *p=ki_n64_stage_preload_begin(path,scratch,1024,&borrowed);
        assert(p&&borrowed);
        for(unsigned i=0;i<count;i++) assert(ki_n64_stage_preload_step(p)==(i==0));
        assert(ki_n64_stage_preload_stop(p)==count*2&&!fighter);
        int bytes=-1;
        assert(ki_n64_asset_load_stage(path,restored,sizeof restored,&bytes,p));
        assert((size_t)bytes==extent&&!memcmp(restored,expected,extent)&&!fighter);
    }
}

int main(void){
    ki_n64_assets_init();assert(!strcmp(ki_n64_assets_source(),"rom"));
    _Alignas(16) unsigned char data[96];memset(data,0x69,sizeof data);int bytes=-1;
    assert(ki_n64_asset_load_into("/bank.bin",data+16,64,&bytes)&&bytes==37);
    for(unsigned i=0;i<37;++i)assert(data[16+i]==(unsigned char)(i*3+1));
    for(unsigned i=0;i<16;++i)assert(data[i]==0x69&&data[80+i]==0x69);
    /* A packed stage bank goes to the stage loader, not the SDK decoder. */
    assert(ki_n64_asset_load_into("/stage.bin",data+16,64,&bytes)&&bytes==64&&stages==1&&loads==1);
    for(unsigned i=0;i<16;++i)assert(data[i]==0x69&&data[80+i]==0x69);
    unsigned previous=calls;bytes=-7;
    assert(!ki_n64_asset_load_into("/bank.bin",NULL,64,&bytes));
    assert(!ki_n64_asset_load_into("/bank.bin",data+17,64,&bytes));
    assert(!ki_n64_asset_load_into("/bank.bin",data+16,64,NULL));
    assert(!ki_n64_asset_load_into("/bank.bin",data+16,UINT_MAX,&bytes));assert(calls==previous);
    memset(data,0x69,sizeof data);
    assert(!ki_n64_asset_load_into("/bank.bin",data+16,36,&bytes)&&bytes==-7);
    for(unsigned i=0;i<sizeof data;++i)assert(data[i]==0x69);
    assert(!ki_n64_asset_load_into("/missing.bin",data+16,64,&bytes));
    unsigned oldloads=loads;assert(!ki_n64_asset_load_into("/empty.bin",data+16,64,&bytes)&&bytes==-7);assert(loads==oldloads);
    close_error=1;assert(!ki_n64_asset_load_into("/bank.bin",data+16,64,&bytes));close_error=0;
    assert(opens==closes&&live==0&&peak==1&&loads==3&&calls==6&&stages==1&&services>=2*calls-2);
    assert(ki_n64_asset_load_into("/lzma.bin",data+16,64,&bytes)&&bytes==37);
    for(unsigned i=0;i<37;++i)assert(data[16+i]==(unsigned char)(i*3+1));
    bytes=-7;
    assert(!ki_n64_asset_load_into("/short.bin",data+16,64,&bytes)&&bytes==-7);
    FILE *reference=fopen("stage.raw","rb");assert(reference);
    size_t extent=fread(expected,1,sizeof expected,reference);fclose(reference);
    assert(ki_n64_asset_load_into("/embedded.bin",restored,sizeof restored,&bytes));
    assert((size_t)bytes==extent&&!memcmp(restored,expected,extent)&&!fighter);
    reference=fopen("paged.raw","rb");assert(reference);
    extent=fread(expected,1,sizeof expected,reference);fclose(reference);
    assert(ki_n64_asset_load_into("/paged.bin",restored,sizeof restored,&bytes));
    assert((size_t)bytes==extent&&!memcmp(restored,expected,extent));
    _Alignas(16) unsigned char scratch[1024];
    bool borrowed=true;
    assert(!ki_n64_stage_preload_begin("/mixed.bin",scratch,16,&borrowed)&&!borrowed);
    assert(!ki_n64_stage_preload_begin("/lzma.bin",scratch,sizeof scratch,&borrowed)&&!borrowed);
    assert(!ki_n64_stage_preload_begin("/short-dir.bin",scratch,sizeof scratch,&borrowed));
    assert(borrowed&&!fighter);
    check_preloads("/mixed.bin",scratch,extent);
    reference=fopen("grouped.raw","rb");assert(reference);
    extent=fread(expected,1,sizeof expected,reference);fclose(reference);
    prob_setups=0;
    assert(ki_n64_asset_load_into("/grouped.bin",restored,sizeof restored,&bytes));
    assert((size_t)bytes==extent&&!memcmp(restored,expected,extent));
    assert(prob_setups==2); /* Key pixels and motion only. */
    /* The production loader replaces the very bank holding the preload. */
    check_preloads("/grouped-poses.bin",restored+8*11400,extent);
    bytes=-7;
    assert(!ki_n64_asset_load_into("/bad-page.bin",restored,sizeof restored,&bytes)&&bytes==-7);
    assert(!ki_n64_asset_load_into("/bad-count.bin",restored,sizeof restored,&bytes)&&bytes==-7);
    assert(!ki_n64_asset_load_into("/bad-group.bin",restored,sizeof restored,&bytes)&&bytes==-7);
    assert(opens==closes&&live==0);
    printf("CART64_BACKEND_COMPLETE passed=1 sd_mounts=0 rom_only=1 invalid_cases=4 capacity_false=1 missing_false=1 empty_false=1 close_error_false=1 opens=%u closes=%u live=%u peak=%u\n",opens,closes,live,peak);
}
"""


def cold_stage_fixture(rom):
    def compress(data):
        return lzma.compress(
            data,
            format=lzma.FORMAT_RAW,
            filters=[dict(id=lzma.FILTER_LZMA1, dict_size=1 << 20, lc=3, lp=0, pb=2)],
        )

    raw = bytes(i * 3 + 1 for i in range(37))
    stream = b"KIL1" + struct.pack(">I", len(raw)) + compress(raw)
    (rom / "lzma.bin").write_bytes(stream)
    (rom / "short.bin").write_bytes(stream[:-1])

    # One camera view with signed, wrapped pixel offsets and two source key banks.
    count = 4800
    planes = (
        bytes([1]) * count
        + bytes([2]) * count
        + bytes(count // 8)
        + bytes([0x55]) * (count // 8)
        + bytes(count // 8)
    )
    maps = compress(planes)
    prefix = bytes([0x5A]) * len(planes)
    motion = b"motion"
    accumulator = 0
    bits = 0
    references = bytearray()
    for i in range(count):
        index = (i % 2) * 76800 + ((i // 80 * 4 + 1) % 240) * 320 + (i % 80 * 4 - 1) % 320
        accumulator = (accumulator << 18) | index
        bits += 18
        while bits >= 8:
            bits -= 8
            references.append((accumulator >> bits) & 255)
        accumulator &= (1 << bits) - 1
    expected = prefix + references + motion
    (rom.parent / "stage.raw").write_bytes(expected)
    # Exercise a short run and a whole group of eight pixels with two flag bits pending.
    pose = bytearray(8)
    pose[6] = 1
    pose.append(27)
    for chunk in (maps[:1], maps[1:3]):
        pixels = 8 * len(chunk) - 2
        pose.extend([chunk[0] & 0xC0, 0, pixels])
        value = int.from_bytes(chunk, "big")
        pose.extend(0x40 | ((value >> shift) & 1) for shift in reversed(range(pixels)))
    keys, tail = compress(prefix), compress(motion)
    archive = struct.pack(
        ">4s9I",
        b"KIS3",
        len(expected),
        len(prefix),
        1,
        len(keys),
        len(maps),
        len(tail),
        3,
        1,
        len(pose),
    )
    (rom / "embedded.bin").write_bytes(
        archive + struct.pack(">2I", 0, len(pose)) + maps[3:] + keys + tail
    )

    # Eight views exercise both a raw page and a short Zstd page. The latter
    # is a single run of zeroes, so no host Zstd encoder is needed.
    views = 8
    size = views * len(planes)
    dense = lzma.compress(
        bytes(6000 * views),
        format=lzma.FORMAT_RAW,
        filters=[dict(id=lzma.FILTER_LZMA1, dict_size=1 << 20, lc=0, lp=0, pb=0)],
    )
    first = struct.pack(">I", len(dense)) + dense + struct.pack(">H", 32768) + bytes(32768)

    def run_page(*runs):
        size = sum(count for count, value in runs)
        frame = b"\x28\xb5\x2f\xfd\x60" + struct.pack("<H", size - 256)
        for i, (count, value) in enumerate(runs):
            block = (count << 3) | 2 | (i == len(runs) - 1)
            frame += block.to_bytes(3, "little") + bytes([value])
        return frame

    run = run_page((size - views * 6000 - 32768, 0))
    key_pixels = b"\x55" * size
    keys = lzma.compress(
        key_pixels,
        format=lzma.FORMAT_RAW,
        filters=[dict(id=lzma.FILTER_LZMA1, dict_size=1 << 20, lc=0, lp=1, pb=1)],
    )
    # Zero displacements reference each 4x4 block at its original position.
    bits = "".join(f"{y * 320 + x:018b}" for y in range(0, 240, 4) for x in range(0, 320, 4))
    expected = key_pixels + int(bits, 2).to_bytes(10800, "big") * views + motion
    (rom.parent / "paged.raw").write_bytes(expected)
    header = struct.pack(
        ">4s9I",
        b"KIS4",
        len(expected),
        size,
        views,
        len(keys),
        len(first) + 2 + len(run),
        len(tail),
        0,
        0,
        0,
    )
    # Split the dense stream length across two poses to test resumable reads.
    directory = bytearray()
    for offset in (0, 2):
        value = int.from_bytes(first[offset : offset + 2], "big")
        extra = bytes(6) + bytes([1, 0, 18, (value >> 8) & 0xC0, 0, 14])
        extra += bytes(0x40 | ((value >> shift) & 1) for shift in reversed(range(14)))
        directory.extend(struct.pack(">2I", len(pose), len(extra)))
        pose.extend(extra)
    (rom / "mixed.bin").write_bytes(
        header[:28]
        + struct.pack(">3I", 4, 2, len(extra))
        + directory
        + first[4:]
        + struct.pack(">H", len(run))
        + run
        + keys
        + tail
    )
    (rom / "short-dir.bin").write_bytes((rom / "mixed.bin").read_bytes()[:44])
    for name, length in [("paged", len(run)), ("bad-page", len(run) + 1)]:
        (rom / f"{name}.bin").write_bytes(
            header + first + struct.pack(">H", length) + run + keys + tail
        )

    # Use every group, including the same displacements in the second bank.
    # Remaining blocks use identity mapping in group zero.
    n = views * 4800
    raw = bytearray(65536)
    raw[n - 7 : n] = bytes([2, 4, 6, 8, 10, 12, 14])
    raw[n : n + 8] = bytes([18, 4, 16, 0, 0, 4, 16, 18])
    # Three Zstd runs keep the compressed page clear of the decoder workspace.
    bank = 2 * n + n // 8 - len(raw)
    remaining = size - len(raw)
    last = run_page((bank, 0), (1, 0x0F), (remaining - bank - 1, 0))
    first = run_page((32768, 0))
    pages = (
        struct.pack(">H", len(first))
        + first
        + b"\x80\x00"
        + raw[32768:]
        + struct.pack(">H", len(last))
        + last
    )
    first_refs = (9 * 320 + 3, 2 * 320 + 5, 8 * 320 + 10, 12)
    first_refs += (76820, 76800 + 2 * 320 + 25, 76800 + 8 * 320 + 30, 76800 + 9 * 320 + 35)
    result = bytearray(expected)
    result[size : size + 18] = int("".join(f"{i:018b}" for i in first_refs), 2).to_bytes(18, "big")
    (rom.parent / "grouped.raw").write_bytes(result)
    for name, counts in [
        ("grouped", (n - 7, 1, 1, 1)),
        ("bad-count", (n, 1, 1, 1)),
        ("bad-group", (n - 7, 2, 1, 0)),
    ]:
        maps = struct.pack(">9I", 0, *counts, 1, 1, 1, 1) + pages
        info = header[:20] + struct.pack(">I", len(maps)) + header[24:]
        (rom / f"{name}.bin").write_bytes(info + maps + keys + tail)
        if name == "grouped":
            # The first four map bytes are zero, split across two fighter poses.
            start = len(pose)
            pose.extend(bytes(6) + bytes([1, 0, 18, 0, 0, 14]) + bytes(14))
            entry = struct.pack(">2I", start, len(pose) - start)
            (rom / "grouped-poses.bin").write_bytes(
                info[:28]
                + struct.pack(">3I", 4, 2, len(pose) - start)
                + entry * 2
                + maps[4:]
                + keys
                + tail
            )
    (rom / "fighter-stream.bin").write_bytes(struct.pack(">4s3I", b"KFI1", len(pose), 0, 0) + pose)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "build/n64-cart64-backend-1")
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    source = ROOT / "platform/n64/src/io/assets.c"
    header = ROOT / "platform/n64/src/io/assets.h"
    pins = {
        str(p): sha(p)
        for p in [
            source,
            source.with_name("files.inc"),
            header,
            source.with_name("cold_assets.c"),
            source.with_name("cold_assets.h"),
            ROOT / "platform/n64/src/frontend/media/movie_zstd.c",
            ROOT / "platform/n64/third_party/lzma/LzmaDec.c",
            ROOT / "platform/n64/src/diagnostics/boot_trace.h",
            Path(__file__),
        ]
    }
    mock = out / "include"
    mock.mkdir()
    (mock / "libdragon.h").write_text(MOCK)
    fixture = out / "cart64-backend.c"
    fixture.write_text(FIXTURE)
    obj = out / "production-assets.o"
    binary = out / "cart64-backend"
    flags = [
        "cc",
        "-std=c11",
        "-D_POSIX_C_SOURCE=200809L",
        "-O1",
        "-g",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-fsanitize=address,undefined",
        "-fno-omit-frame-pointer",
        "-I" + str(mock),
        "-I" + str(header.parent),
        "-I" + str(ROOT),
    ]
    cold_obj = out / "cold-assets.o"
    commands = [
        flags
        + [
            "-Dfclose=fixture_fclose",
            "-DLzmaDec_AllocateProbs=fixture_probs",
            "-c",
            str(source.with_name("cold_assets.c")),
            "-o",
            str(cold_obj),
        ],
        flags
        + ["-Dfopen=fixture_fopen", "-Dfclose=fixture_fclose", "-c", str(source), "-o", str(obj)],
        flags
        + [
            str(fixture),
            str(obj),
            str(cold_obj),
            str(ROOT / "platform/n64/src/frontend/media/movie_zstd.c"),
            str(ROOT / "platform/n64/third_party/lzma/LzmaDec.c"),
            "-o",
            str(binary),
        ],
    ]
    for i, command in enumerate(commands):
        with (out / f"build-{i}.log").open("w") as log:
            subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
    cases = []
    for name, marker in [("valid", b"KI-N64-ASSETS-1\n"), ("corrupt", b"BROKEN-MARKER\n")]:
        with tempfile.TemporaryDirectory(prefix="ki-cart64-backend-") as temporary:
            cwd = Path(temporary)
            rom = cwd / "rom:"
            sd = cwd / "sd:/ki-port/assets"
            rom.mkdir()
            sd.mkdir(parents=True)
            (rom / "bank.bin").write_bytes(bytes(i * 3 + 1 for i in range(37)))
            (rom / "empty.bin").write_bytes(b"")
            (rom / "stage.bin").write_bytes(b"KIZ1" + bytes(17))
            cold_stage_fixture(rom)
            (sd / "bank.bin").write_bytes(b"\xff" * 37)
            (sd / "asset-set.txt").write_bytes(marker)
            logpath = out / f"{name}.log"
            with logpath.open("w") as log:
                subprocess.run(
                    [str(binary)], cwd=cwd, stdout=log, stderr=subprocess.STDOUT, check=True
                )
            assert "CART64_BACKEND_COMPLETE passed=1" in logpath.read_text()
            cases.append(dict(marker=name, log=str(logpath), log_sha256=sha(logpath)))
    for path, digest in pins.items():
        assert sha(Path(path)) == digest, path
    result = dict(
        passed=True,
        scope=__doc__,
        cases=cases,
        host_sanitizers=["address", "undefined"],
        identities=pins,
        commands=commands,
        mock_sha256=sha(mock / "libdragon.h"),
        fixture_sha256=sha(fixture),
        native_decompression=False,
        production_arena_decompression=True,
        hardware=False,
    )
    (out / "acceptance.json").write_text(json.dumps(result, indent=2) + "\n")
    print(
        json.dumps(
            dict(passed=True, cases=len(cases), receipt=str(out / "acceptance.json")), indent=2
        )
    )


if __name__ == "__main__":
    main()
