#!/usr/bin/env python3
"""Bounded full-buffer ASan/UBSan comparison to preserved pre-clipping source.
Original packets are retained group6/200 particles and fighter additive groups.
No extraction/emulator or gameplay-state edits.
"""

import argparse, hashlib, json, os, re, shutil, struct, subprocess
from pathlib import Path
from workspace import ROOT, file_identity as identity, N64_GCCPREFIX, N64_INST

OLD = "8c5e62a1cbbbed5f393368375ce79b9840085092bf19371e24c85863becc9667"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", type=Path, default=ROOT / "build/n64-additive-clipping-check")
    ap.add_argument(
        "--candidate-header",
        type=Path,
        help="Compare a private candidate against the current shared primitive",
    )
    ap.add_argument(
        "--target", action="store_true", help="Build standalone SDK comparison ROM, never launch it"
    )
    ap.add_argument("--target-log", type=Path, help="Qualify a completed parent-owned emulator run")
    a = ap.parse_args()
    o = a.out.resolve()
    if a.target_log:
        r = json.loads((o / "target-build.json").read_text())
        text = a.target_log.read_text()
        assert text.count(r["expected_marker"]) == 1 and "Assertion failed" not in text
        for name, want in {**r["inputs"], **r["outputs"]}.items():
            assert identity(o / name) == want, name
        result = {
            "passed": True,
            "scope": "Actual N64 old/new1078cases/3234fullbuffers+canaries;3surface modes/original527packets+largeclippingcontrols. No livegameperformance/wholeoriginal/hardware claim.",
            "build": identity(o / "target-build.json"),
            "log": identity(a.target_log),
            "marker": r["expected_marker"],
        }
        (o / "target-acceptance.json").write_text(json.dumps(result, indent=2) + "\n")
        print(json.dumps(result, indent=2))
        return
    o.mkdir(exist_ok=False, parents=True)
    if a.candidate_header:
        (o / "old.h").write_bytes((ROOT / "core/effects/hit_effects_render.h").read_bytes())
        (o / "new.h").write_bytes(a.candidate_header.read_bytes())
        (o / "test.c").write_bytes((ROOT / "tests/render/additive_clipping.c").read_bytes())
    else:
        old = subprocess.check_output(
            ["git", "show", "bab7fc0511db907e53dd9473d235db1d0a2f38f3:core/hit_effects_render.h"],
            cwd=ROOT,
        )
        assert hashlib.sha256(old).hexdigest() == OLD
        (o / "old.h").write_bytes(old)
        (o / "new.h").write_bytes((ROOT / "core/effects/hit_effects_render.h").read_bytes())
        (o / "test.c").write_bytes((ROOT / "tests/render/additive_clipping.c").read_bytes())

    inputs = {
        str(p): identity(p)
        for p in [
            Path(__file__).resolve(),
            ROOT / "tests/render/additive_clipping.c",
            ROOT / "core/effects/hit_effects_render.h",
        ]
    }
    cases = []
    if a.candidate_header:
        inputs[str(a.candidate_header.resolve())] = identity(a.candidate_header)

    def load(name):
        p = ROOT / name
        inputs[str(p)] = identity(p)
        return p.read_bytes()

    fx = load("assets/generated/hit-effects.bin")
    effects = load("assets/generated/fighter-effects.bin")
    meta = load("core/generated/fighter_stream_data.h").decode()
    load("core/generated/hit_effects_data.h")
    pal = struct.unpack_from("<128H", fx, 2616)

    def add(raw, v, l=0, r=320, b=240, palette=pal):
        cases.append((raw, v, l, r, b, palette))

    def frame(raw, i):
        n = struct.unpack_from("<I", raw, 4)[0]
        off = struct.unpack_from("<I", raw, 4 + i * 4)[0]
        while off == n and i > 1:
            i -= 1
            off = struct.unpack_from("<I", raw, 4 + i * 4)[0]
        return raw[off:]

    original = []
    for off, sz, n in [(10440, 4960, 12), (34296, 1400, 5)]:
        for i in range(1, n + 1):
            original.append(frame(fx[off : off + sz], i))
    part = meta.split("ki_fighter_character_effect_groups", 1)[1].split("};", 1)[0]
    seen = set()
    for fields in re.findall(r"\{([0-9,]+)\}", part):
        row = list(map(int, fields.split(",")))
        if len(row) != 6 or not row[1] or row[0] in seen:
            continue
        seen.add(row[0])
        raw = effects[row[0] : row[0] + row[1]]
        for i in sorted({1, (row[2] + 1) // 2, row[2]}):
            original.append(frame(raw, i))
    assert len(seen) == 170 and len(original) == 527, (
        "Changed original additive catalog; inspect instead of silently reducing coverage"
    )
    for raw in original:
        for face in (-1, 1):
            add(raw, (160 * 65536, 180 * 65536, 4096, 4096, face, 1))
    # Exact observed237x scale plus edge/offscreen DDA and invalid-facing fallback.
    particle = original[0]
    for scale, x, y, face, l, r, b in [
        (972068, 160, 180, 1, 0, 320, 240),
        (972068, -400, 900, -1, 17, 301, 240),
        (140915, 319, -2, -1, 0, 320, 240),
        (82035, 0, 239, 1, 40, 280, 200),
        (4095, 320, 241, -1, -20, 340, 240),
        (4097, -1, 0, 1, 320, 0, 240),
        (4096, 160, 100, 0, 0, 320, 240),
        (4096, 160, 100, 2, 0, 320, 240),
    ]:
        add(particle, (x * 65536 + 32768, y * 65536 + 16384, scale, scale, face, 1), l, r, b)
    # Exercise full16-bit packed carry and distinct surface conversions.
    carry = tuple(((i * 0x8421) ^ 0xFFFF) & 65535 for i in range(128))
    raw = struct.pack("<hhHH", 0, 0, 8, 1) + bytes([4, 0, 255, 0])
    for face in (-1, 1):
        for x in (-9, 0, 319, 330):
            add(raw, (x * 65536, 120 * 65536, 32769, 32769, face, 1), -4, 324, 240, carry)
    # Nonadditive path remains unchanged, including neighboring-row edge writes.
    body = struct.pack("<hhHH", 0, 0, 3, 1) + bytes([7, 0x3E, 0, 3, 2, 4, 6])
    for face in (-1, 1):
        for x in (-1, 0, 319, 320):
            add(body, (x * 65536, 120 * 65536, 4096, 4096, face, 0), 0, 320)
    with (o / "cases.bin").open("wb") as f:
        f.write(struct.pack("<I", len(cases)))
        for raw, v, l, r, b, p in cases:
            f.write(struct.pack("<I9i", len(raw), *v, l, r, b) + struct.pack("<128H", *p) + raw)
    wrapper = """#include <stdint.h>\nstatic int mode;\n#define KI_FX_BGR_SURFACE (mode==1)\n#define KI_FX_BGR15_SURFACE (mode==2)\n#include "HEADER"\nvoid NAME(uint16_t*p,const int32_t*v,const uint8_t*r,const uint16_t*pal,int l,int right,int b,int m){mode=m;KiHitEffectVisual s={v[0],v[1],v[2],v[3],v[4],v[5]};ki_hit_effect_draw_rect_raw(p,&s,r,pal,l,right,b);}\n"""
    for name in ("old", "new"):
        (o / (name + ".c")).write_text(
            wrapper.replace("HEADER", name + ".h").replace("NAME", name + "_draw")
        )
    cmd = [
        "xcrun",
        "clang",
        "-I" + str(ROOT),
        "-std=c11",
        "-O2",
        "-g",
        "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all",
        "-fno-omit-frame-pointer",
        str(o / "test.c"),
        str(o / "old.c"),
        str(o / "new.c"),
        "-o",
        str(o / "host"),
    ]
    p = subprocess.run(cmd, capture_output=True, text=True)
    (o / "compile.log").write_text(p.stdout + p.stderr)
    p.check_returncode()
    env = dict(
        os.environ,
        ASAN_OPTIONS="detect_leaks=0",
        UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1",
    )
    p = subprocess.run(
        [str(o / "host"), str(o / "cases.bin")], capture_output=True, text=True, env=env
    )
    (o / "host.log").write_text(p.stdout + p.stderr)
    p.check_returncode()
    assert "ADDITIVE_CLIP_PASS " in p.stdout
    for path, want in inputs.items():
        assert identity(Path(path)) == want
    report = {
        "passed": True,
        "scope": __doc__,
        "cases": len(cases),
        "full_buffers": len(cases) * 3,
        "original_packets": len(original),
        "original_additive_groups": len(seen),
        "old_header": identity(o / "old.h"),
        "new_header": identity(o / "new.h"),
        "inputs": inputs,
        "corpus": identity(o / "cases.bin"),
        "binary": identity(o / "host"),
        "command": cmd,
        "log": p.stdout,
        "limits": [
            "Old/new exactness preserves prior source qualification; no new whole-arcade accuracy claim",
            "No N64 runtime, performance, natural-route or hardware acceptance",
        ],
    }
    (o / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))
    if a.target:
        sdk = N64_INST
        (o / "romfs").mkdir()
        shutil.copy2(o / "cases.bin", o / "romfs/cases.bin")
        lines = [
            "BUILD_DIR := .",
            "N64_INST := " + str(sdk),
            f"N64_GCCPREFIX := {N64_GCCPREFIX}",
            "export N64_INST N64_GCCPREFIX",
            'N64_ROM_TITLE := "KI Additive Clip Check"',
            "N64_ROM_EXPANSIONPAK := required",
            "include $(N64_INST)/include/n64.mk",
            "N64_C_AND_CXX_FLAGS += -L$(N64_LIBDIR)",
            "N64_CFLAGS += -fno-fast-math -frounding-math -ffp-contract=off",
            ".DEFAULT_GOAL := all",
            "all: ki-additive-clip-check.z64",
            "ki-additive-clip-check.z64: cases.dfs",
            "ki-additive-clip-check.elf: old.o new.o test.o",
            "cases.dfs: romfs/cases.bin",
            "\t$(N64_MKDFS) $@ romfs",
        ]
        for name in ("old", "new", "test"):
            lines += [
                name + ".o: " + name + ".c",
                "\t$(N64_CC) $(N64_CFLAGS) -fstack-usage -c $< -o $@",
            ]
        (o / "Makefile").write_text("\n".join(lines) + "\n")
        p = subprocess.run(["gmake", "-j3"], cwd=o, capture_output=True, text=True)
        (o / "target-build.log").write_text(p.stdout + p.stderr)
        p.check_returncode()
        (o / "target-build.json").write_text(
            json.dumps(
                {
                    "host_receipt": identity(o / "acceptance.json"),
                    "inputs": {
                        x: identity(o / x)
                        for x in (
                            "old.h",
                            "new.h",
                            "old.c",
                            "new.c",
                            "test.c",
                            "cases.bin",
                            "Makefile",
                        )
                    },
                    "outputs": {
                        x: identity(o / x)
                        for x in (
                            "old.o",
                            "new.o",
                            "test.o",
                            "ki-additive-clip-check.elf",
                            "ki-additive-clip-check.z64",
                        )
                    },
                    "expected_marker": "ADDITIVE_CLIP_PASS cases=1078 buffers=3234 hash=232eb123 guards=1",
                    "target_run": False,
                },
                indent=2,
            )
            + "\n"
        )
        print("TARGET READY", o / "ki-additive-clip-check.z64")


if __name__ == "__main__":
    main()
