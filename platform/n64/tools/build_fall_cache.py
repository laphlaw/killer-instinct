#!/usr/bin/env python3
"""Build an exact KIFC v2 fall-image cache using the default shared decoder.

The complete original packet is retained separately for metadata/palette/overlays.
KIFC has16BE U32 header words: magic/version/total/stage/packetbytes/packetFNV/
rawbytes/rawFNV/recordoffset64/recordbytes/palettewords128/firstpixels153600/
secondpixels86720/recordFNV/SDKcapacity/headerFNV(first60bytes). Raw payload is
ONLY the two complete image arrays,480640BE bytes, including source padding.
Its single DCA5 level1 record uses the existing pinned SDK32KiB lossless codec.
No ROM, emulator, shared game code or source packet is changed.
"""

import argparse
import hashlib
import json
import os
import struct
import subprocess
import sys
from pathlib import Path
from build_movie_cache import SdkLz4, dca_record, sdk_buffer_bytes
from n64_sdk import LIBDRAGON_SRC

ROOT = Path(__file__).resolve().parents[3]
SDK = LIBDRAGON_SRC
DRIVER = r"""
#include "runtime/fall_scene.h"
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
static KiFallAsset fall;
static void word(FILE*f,unsigned v){assert(fputc(v>>8,f)!=EOF&&fputc(v&255,f)!=EOF);}
int main(int argc,char**argv){assert(argc==4);unsigned stage=(unsigned)strtoul(argv[1],NULL,10);FILE*f=fopen(argv[2],"rb");assert(f&&!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>0&&!fseek(f,0,SEEK_SET));void*p=malloc(n);assert(p&&fread(p,1,n,f)==(size_t)n&&!fclose(f));assert(ki_fall_open(&fall,p,n,stage));f=fopen(argv[3],"wb");assert(f);for(unsigned i=0;i<320*480;++i)word(f,fall.first[i]);for(unsigned i=0;i<320*(6+240+25);++i)word(f,fall.second[i]);assert(!fclose(f));printf("FALL_CACHE_SOURCE stage=%u packet_bytes=%ld palette_words=128 first_pixels=153600 second_pixels=86720 raw_bytes=480640 frames=%u decoded_default=1\n",stage,n,fall.frames);free(p);}
"""


def identity(p):
    p = Path(p)
    return {"bytes": p.stat().st_size, "sha256": hashlib.sha256(p.read_bytes()).hexdigest()}


def fnv(data):
    h = 2166136261
    for n in data:
        h = ((h ^ n) * 16777619) & 0xFFFFFFFF
    return h


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--stage", type=int, choices=(6, 7, 8, 9), default=9)
    ap.add_argument("--packet", type=Path)
    ap.add_argument("--output", type=Path)
    ap.add_argument("--work", type=Path)
    ap.add_argument("--sdk", type=Path, default=SDK)
    ap.add_argument("--cc", default="cc")
    a = ap.parse_args()
    packet = (a.packet or ROOT / f"assets/generated/stage{a.stage}/fall.bin").resolve()
    output = (a.output or ROOT / f"assets/generated/stage{a.stage}/fall-cache.bin").resolve()
    work = (a.work or ROOT / f"build/n64-fall-cache-builder-stage{a.stage}").resolve()
    work.mkdir(parents=True, exist_ok=True)
    output.parent.mkdir(parents=True, exist_ok=True)
    sdk = a.sdk.resolve()
    commands = []

    def run(cmd, name, env=None):
        cmd = list(map(str, cmd))
        commands.append(cmd)
        r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, env=env)
        (work / (name + ".log")).write_text(r.stdout + r.stderr)
        r.check_returncode()
        return r.stdout

    driver = work / "export.c"
    driver.write_text(DRIVER)
    sources = [driver, ROOT / "runtime/fall_scene.c", ROOT / "runtime/movie.c"]
    sdk_paths = [
        sdk / p
        for p in (
            "tools/common/lz4_compress.c",
            "tools/common/lz4/lz4.c",
            "tools/common/lz4/lz4.h",
            "tools/common/lz4/lz4hc.c",
            "tools/common/lz4/lz4hc.h",
            "src/asset.c",
            "src/asset_internal.h",
            "src/compress/lz4_dec_internal.h",
            "include/asset.h",
        )
    ]
    pins = {
        str(p): identity(p)
        for p in sources
        + sdk_paths
        + [packet, Path(__file__).resolve(), ROOT / "platform/n64/tools/build_movie_cache.py"]
    }
    flags = [
        "-std=gnu11",
        "-O2",
        "-g",
        "-fno-fast-math",
        "-ffp-contract=off",
        "-frounding-math",
        "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all",
        "-I" + str(ROOT / "platform/desktop/macos"),
        "-I" + str(ROOT),
    ]
    helpers = os.environ.get("KI_NATIVE_HELPERS")
    if helpers:
        exe = Path(helpers) / ("export-fall.exe" if os.name == "nt" else "export-fall")
        manifest = Path(helpers) / "manifest.json"
        pins[str(manifest)] = identity(manifest)
        compiler = json.loads(manifest.read_text())["compiler"]
        object_pins = {}
    else:
        compiler = run([a.cc, "--version"], "compiler")
        objects = []
        for i, p in enumerate(sources):
            obj = work / f"{i}.o"
            run(
                [a.cc, *flags, "-MMD", "-MF", obj.with_suffix(".d"), "-c", p, "-o", obj],
                "compile-" + str(i),
            )
            objects.append(obj)
            for dep in (
                obj.with_suffix(".d").read_text().replace("\\\n", " ").split(":", 1)[1].split()
            ):
                path = Path(dep)
                path = path if path.is_absolute() else ROOT / path
                pins.setdefault(str(path), identity(path))
        object_pins = {str(p): identity(p) for p in objects}
        exe = work / "export"
        run([a.cc, "-fsanitize=address,undefined", *objects, "-lm", "-o", exe], "link")
    binary = identity(exe)
    raw_path = work / "fall-be.raw"
    text = run(
        [exe, a.stage, packet, raw_path],
        "export",
        dict(os.environ, ASAN_OPTIONS="detect_leaks=0", UBSAN_OPTIONS="halt_on_error=1"),
    )
    assert "raw_bytes=480640" in text
    library = work / ("sdk-lz4.dylib" if sys.platform == "darwin" else "sdk-lz4.so")
    if helpers:
        library = Path(helpers) / library.name
    else:
        run(
            [
                a.cc,
                "-O2",
                *(["-dynamiclib"] if sys.platform == "darwin" else ["-shared", "-fPIC"]),
                sdk / "tools/common/lz4_compress.c",
                "-o",
                library,
            ],
            "compressor-build",
        )
    codec = SdkLz4(library, 32)
    raw = raw_path.read_bytes()
    assert len(raw) == 480640
    compressed = codec.compress(raw)
    assert codec.decompress(compressed, len(raw)) == raw
    record = dca_record(compressed, len(raw), 32)
    capacity = sdk_buffer_bytes(len(compressed), len(raw))
    words = [
        int.from_bytes(b"KIFC", "big"),
        2,
        64 + len(record),
        a.stage,
        packet.stat().st_size,
        fnv(packet.read_bytes()),
        len(raw),
        fnv(raw),
        64,
        len(record),
        128,
        153600,
        86720,
        fnv(record),
        capacity,
        0,
    ]
    header = struct.pack(">16I", *words)
    words[-1] = fnv(header[:60])
    output.write_bytes(struct.pack(">16I", *words) + record)
    for p, v in pins.items():
        assert identity(p) == v, p
    for p, v in object_pins.items():
        assert identity(p) == v, p
    assert identity(exe) == binary
    receipt = {
        "passed": True,
        "scope": "Default shared original fall decoder ->all complete BE image words ->SDK32KiB lossless roundtrip. Palette/metadata/overlay remain original packet. No target/device/timing acceptance.",
        "stage": a.stage,
        "source_inputs": pins,
        "objects_at_first_link": object_pins,
        "binary": binary,
        "compressor": identity(library),
        "commands": commands,
        "summary": text.strip(),
        "raw": identity(raw_path),
        "output": identity(output),
        "compressed_bytes": len(compressed),
        "record_bytes": len(record),
        "output_capacity": capacity,
        "header_words": words,
        "compiler": compiler,
        # ZIP downloads and Docker build contexts have no Git metadata.
        "source_commit": (
            subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
            if (ROOT / ".git").exists()
            else None
        ),
    }
    (work / "acceptance.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print(
        json.dumps(
            {
                "output": str(output),
                "identity": receipt["output"],
                "raw": len(raw),
                "sdk_capacity": capacity,
                "record": len(record),
            }
        )
    )


if __name__ == "__main__":
    main()
