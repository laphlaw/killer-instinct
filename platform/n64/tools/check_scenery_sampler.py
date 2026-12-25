#!/usr/bin/env python3
"""Original raw painter vs piecewise GPU sampling; isolated Ares prerequisite.

No production stage renderer, texture-cache lease or frame-rate claim.
"""

from pathlib import Path
import argparse, json, subprocess, shlex, shutil
from build_baseline import ROOT as r, ident
from ares import Ares
from check_flat_baseline import QA
from n64_sdk import N64_GCCPREFIX, N64_INST

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--output", type=Path, required=True)
p.add_argument("--build-only", action="store_true")
a = p.parse_args()
o = a.output.resolve()
o.mkdir(exist_ok=False, parents=True)
driver = r / "platform/n64/tests/arenas/scenery-sampler-check.c"
pins = {
    str(q): ident(q)
    for q in [
        Path(__file__),
        driver,
        r / "core/effects/hit_effects_render.h",
        r / "core/render_rows.h",
    ]
}
recipe = (
    f"BUILD_DIR := .\nN64_INST := {N64_INST}\nN64_GCCPREFIX := {N64_GCCPREFIX}\nexport N64_INST N64_GCCPREFIX\ninclude $(N64_INST)/include/n64.mk\nN64_C_AND_CXX_FLAGS += -L$(N64_LIBDIR)\nN64_CFLAGS += -I"
    + str(r)
    + ' -Wno-error=misleading-indentation\nN64_ROM_TITLE := "KI Sampler Feasibility"\nN64_ROM_EXPANSIONPAK := required\n.DEFAULT_GOAL := all\nall: ki-sampler.z64\nki-sampler.elf: check.o\ncheck.o: '
    + str(driver)
    + "\n\t$(N64_CC) $(N64_CFLAGS) -MMD -MP -c $< -o $@\n"
)
(o / "Makefile").write_text(recipe)
with (o / "build.log").open("w") as f:
    subprocess.run(["gmake", "-j3"], cwd=o, check=True, stdout=f, stderr=subprocess.STDOUT)
for d in o.glob("*.d"):
    for name in shlex.split(d.read_text().replace("\\\n", " ").split(":", 1)[1]):
        q = Path(name)
        q = q if q.is_absolute() else o / q
        if q.is_file():
            pins[str(q.resolve())] = ident(q)
rom = o / "ki-sampler.z64"
(o / "build.json").write_text(
    json.dumps(dict(compiled=True, behavior_verified=False, ROM=ident(rom), inputs=pins), indent=2)
    + "\n"
)
if not a.build_only:
    q = Ares(str(rom), o.name, executable=QA, run_for_ms=600000)
    result = None
    error = None
    try:
        result = q.wait("SCENERY_SAMPLER_COMPLETE ", timeout=580)
    except Exception as exc:
        error = repr(exc)
    finally:
        q.close()
    passed = bool(
        not error
        and result["buffers"] == 1176
        and result["axis_cases"] == 780
        and result["combined_cases"] == 396
        and result["original_primitive"] == result["exact"] == result["guards"] == 1
        and result["max_segments"] <= 2
        and result["max_rectangles"] <= 4
    )
    report = dict(
        passed=passed,
        physical_hardware=False,
        ROM=ident(rom),
        result=result,
        error=error,
        inputs=pins,
        log=dict(path=str(q.log_path), **ident(q.log_path)),
        limits="Ares only:780axis cases plus396combined2D cases with transparent RLE holes versus current shared raw painter; floor-like scales372..3293 plus horizontal/2D controls4096/8192, six fractional phases. Piecewise point sampling only: no original edge blends, full camera/stage/actual images/caches or frame-rate/physical acceptance.",
    )
    (o / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n")
    assert passed, report
    print(json.dumps({k: v for k, v in report.items() if k != "inputs"}))
assert all(ident(Path(k)) == v for k, v in pins.items())
