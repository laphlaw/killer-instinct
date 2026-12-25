#!/usr/bin/env python3
"""Qualify exact pitched LE16 copy against source/retained native panorama."""

import argparse, hashlib, json, re, subprocess, shutil
from pathlib import Path
from ares import Ares, ROOT
from n64_sdk import N64_GCCPREFIX

PREFIX = str(N64_GCCPREFIX / "bin/mips64-elf-")
BASE = ROOT / "build/n64-layered-objects-game-1"
QA = None  # ares.Ares reads ARES_QA


def ident(p):
    return {"bytes": p.stat().st_size, "sha256": hashlib.sha256(p.read_bytes()).hexdigest()}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--native", action="store_true")
    a = p.parse_args()
    o = a.output.resolve()
    o.mkdir(parents=True, exist_ok=False)
    (o / "source-inputs").mkdir()
    native = a.native
    files = [
        ROOT / "platform/n64/tests/arenas/layered-panorama-check.c",
        ROOT / "platform/n64/src/render/display/pitched_copy.c",
        ROOT / "platform/n64/src/render/display/pitched_copy.h",
        ROOT / "platform/n64/src/render/display/rsp_pitched_copy.S",
        ROOT / "platform/n64/src/arenas/layered/layered_panorama.c",
        ROOT / "runtime/layered_stage.c",
        Path(__file__),
    ]
    pins = {str(q): ident(q) for q in files}
    for i, q in enumerate(pins):
        shutil.copy2(q, o / "source-inputs" / (str(i) + "-" + Path(q).name))
    (o / "initial-pins.json").write_text(json.dumps(pins, indent=2) + "\n")
    driver = files[0]
    commands = []
    error = None
    complete = None
    rom = None
    sizes = None
    if not native:
        cmd = [
            "xcrun",
            "clang",
            "-std=gnu11",
            "-O2",
            "-g",
            "-fsanitize=address,undefined",
            "-fno-sanitize-recover=all",
            "-ffp-contract=off",
            "-MMD",
            "-MP",
            "-DKI_PITCH_CPU=ki_layered_panorama",
            "-I" + str(ROOT),
            str(driver),
            str(files[1]),
            str(files[4]),
            str(files[5]),
            "-o",
            str(o / "check"),
        ]
        commands.append(cmd)
        with (o / "build.log").open("w") as log:
            subprocess.run(cmd, check=True, stdout=log, stderr=subprocess.STDOUT)
        text = subprocess.check_output([str(o / "check")], text=True)
        (o / "check.log").write_text(text)
        passed = "PITCHED_COMPLETE cases=178 pixels=13670400" in text
    else:
        original = BASE / "objects/layered_stage_shared.o"
        shutil.copy2(original, o / "original.o")
        pins[str(original)] = ident(original)
        recipe = (BASE / "Makefile").read_text().split("./object-unroll.o:")[0]
        recipe = recipe.replace("N64_LDFLAGS += --wrap=ki_layered_objects\n", "")
        sources = {"check.o": driver, "pitched_copy.o": files[1], "layered_panorama.o": files[4]}
        for name, src in sources.items():
            recipe += f"./{name}: {src}\n\t$(N64_CC) $(N64_CFLAGS) -DKI_PITCH_CPU=ki_layered_panorama -MMD -MP -c $< -o $@\n"
        shutil.copy2(files[3], o / files[3].name)
        recipe = re.sub(r"^SOURCE_DIR := .*$", "SOURCE_DIR := .", recipe, flags=re.M)
        recipe += ".DEFAULT_GOAL := all\nall: ki-pitched-copy.z64\nki-pitched-copy.elf: ./check.o ./pitched_copy.o ./layered_panorama.o ./rsp_pitched_copy.o ./original.o\n"
        (o / "Makefile").write_text(recipe)
        with (o / "build.log").open("w") as log:
            subprocess.run(
                ["gmake", "-j2"], cwd=o, check=True, stdout=log, stderr=subprocess.STDOUT
            )
        sizes = {}
        for line in subprocess.check_output(
            [PREFIX + "size", "-A", str(o / "rsp_pitched_copy.elf")], text=True
        ).splitlines():
            f = line.split()
            if f and f[0] in [".text", ".data", ".bss"]:
                sizes[f[0]] = int(f[1])
        assert sizes[".text"] <= 4096 and sizes[".data"] + sizes[".bss"] + 16 <= 4096
        rom = ident(o / "ki-pitched-copy.z64")
        q = Ares(str(o / "ki-pitched-copy.z64"), o.name, executable=QA)
        try:
            complete = q.wait("PITCHED_COMPLETE ", timeout=180)
        except Exception as e:
            error = repr(e)
        finally:
            q.close()
        text = q.log_path.read_text()
        pins[str(q.log_path)] = ident(q.log_path)
        passed = (
            not error
            and complete["cases"] == 180
            and complete["colors"] == 65536
            and complete["guards"] == complete["immutable"] == 1
        )
    rows = [
        {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", l)}
        for l in text.splitlines()
        if l.startswith("PITCHED_CASE ")
    ]
    passed = passed and len(rows) == (150 if native else 148)
    for dep in o.glob("*.d"):
        for word in dep.read_text().replace("\\\n", " ").split()[1:]:
            q = Path(word)
            if q.is_file():
                pins[str(q)] = ident(q)
    for i, q in enumerate(pins):
        shutil.copy2(q, o / "source-inputs" / (str(i) + "-" + Path(q).name))
    assert all(ident(Path(k)) == v for k, v in pins.items())
    result = {
        "passed": passed,
        "native": native,
        "ROM": rom,
        "RSP_sizes": sizes,
        "complete": complete,
        "cases": rows,
        "commands": commands,
        "pins": pins,
        "error": error,
        "limits": "Full178host/180native component buffers, source immutable/guards, full65536colors, DMA pitch/alignment/bounds/clip/fallback gates. All original old overlays untouched; standalone new overlay. Component costs include CPU prepare/cache/queue/wait. No actual-scene/Game/audio/physical/wholegame/59FPS/peakmemory acceptance.",
    }
    (o / "acceptance.json").write_text(json.dumps(result, indent=2) + "\n")
    assert passed, result
    print(
        json.dumps(
            {
                k: v
                for k, v in result.items()
                if k in ["passed", "native", "ROM", "RSP_sizes", "complete"]
            }
        )
    )
    print(json.dumps([v for v in rows if v["dense"]]))


if __name__ == "__main__":
    main()
