#!/usr/bin/env python3
"""Build the cumulative KI1 N64 baseline and record its source/package identity.

Uses current sources and existing private extracted assets. No emulator or
physical verification is implied by the build receipt.
"""

import argparse, hashlib, json, shlex, subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def ident(p):
    return dict(bytes=p.stat().st_size, sha256=hashlib.sha256(p.read_bytes()).hexdigest())


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, default=ROOT / "build/n64-main-baseline-1")
    a = p.parse_args()
    out = a.output.resolve()
    assert out.is_relative_to(ROOT / "build")
    out.mkdir(parents=True, exist_ok=True)
    cmd = ["gmake", "-f", str(ROOT / "platform/n64/perf.mk"), "-j4", "KI_N64_PERF_OUT=" + str(out)]
    with (out / "build.log").open("w") as log:
        subprocess.run(cmd, cwd=ROOT, check=True, stdout=log, stderr=subprocess.STDOUT)
    rom = out / "ki-perf.z64"
    assert rom.stat().st_size <= 64 * 1024 * 1024, "Cartridge capacity exceeded"
    package = json.loads((out / "package/package.json").read_text())
    assert package["passed"]
    deps = set()
    for d in out.glob("*.d"):
        for name in shlex.split(d.read_text().replace("\\\n", " ").split(":", 1)[1]):
            q = Path(name)
            q = q if q.is_absolute() else out / q
            if q.is_file():
                deps.add(q.resolve())
    # Includes SDK flags and only the accepted explicit N64 feature preset. This
    # frozen helper recipe supports bounded QA variants; perf.mk stays primary.
    source = (ROOT / "platform/n64/perf.mk").read_text()
    header = source[
        source.index("BUILD_DIR := .") : source.index(
            ".DEFAULT_GOAL := all", source.index("BUILD_DIR := .")
        )
    ]
    header = "ROOT := " + str(ROOT) + "\nOUT := " + str(out) + "\n" + header
    objects = [
        Path(l[5:])
        for l in (out / "ki-perf.map").read_text().splitlines()
        if l.startswith("LOAD ") and l.endswith(".o") and not l[5:].startswith("/")
    ]
    assert len(objects) >= 80 and len(set(q.name for q in objects)) == len(objects)
    recipe = (
        header
        + "\n.DEFAULT_GOAL := all\nall: ki-perf.z64\nki-perf.z64: "
        + str(out / "package/vadpcm.dfs")
        + "\nki-perf.elf: "
        + " ".join("./" + q.name for q in objects)
        + "\n"
    )
    (out / "Makefile").write_text(recipe)
    linked = {q.name: ident(out / q) for q in objects}
    assert "arcade_ai.o" in linked and "custom_cpu.o" not in linked
    deps |= {
        ROOT / "platform/n64/perf.mk",
        ROOT / "platform/n64/Makefile",
        ROOT / "core/sources.mk",
        Path(__file__).resolve(),
        out / "source-generation.json",
        out / "package/package.json",
    }
    quiet = subprocess.run(
        ["gmake", "-f", str(ROOT / "platform/n64/perf.mk"), "KI_N64_PERF_OUT=" + str(out), "-q"],
        cwd=out,
        capture_output=True,
        text=True,
    )
    assert quiet.returncode == 0, quiet.stderr
    r = dict(
        compiled=True,
        behavior_verified=False,
        ROM=ident(rom),
        DFS=ident(out / "package/vadpcm.dfs"),
        DFS_path=str(out / "package/vadpcm.dfs"),
        main_commit=subprocess.check_output(
            ["git", "rev-parse", "main"], cwd=ROOT, text=True
        ).strip(),
        source_commit=subprocess.check_output(
            ["git", "rev-parse", "HEAD"], cwd=ROOT, text=True
        ).strip(),
        objects=linked,
        source_compiled_objects=len(linked),
        inputs={str(q): ident(q) for q in sorted(deps)},
        command=cmd,
        incremental_up_to_date=True,
        within64MiB=True,
        limits="Current-source cumulative N64 build, shared recovered CPU, approved hybrid audio and deferred FMVs. Runtime and hardware acceptance are separate.",
    )
    (out / "build.json").write_text(json.dumps(r, indent=2) + "\n")
    print(json.dumps({k: v for k, v in r.items() if k not in ("objects", "inputs")}, indent=2))


if __name__ == "__main__":
    main()
