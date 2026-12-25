#!/usr/bin/env python3
"""Actual Catwalk15 source-format renderer plus bounded host catalog guards.

Use --host-only without a target build/run, or --build-only to prepare a ROM.
Run Ares serially with other emulator work. Every check uses a fresh log directory.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
from ares import Ares, ROOT, DEFAULT_ARES

OUT = ROOT / "build/n64"
ROM = OUT / "ki-catwalk-stage-check.z64"
SOURCES = [
    ROOT / p
    for p in (
        "platform/n64/tests/arenas/industrial-warehouse-stage-check.c",
        "platform/n64/src/arenas/arena_catalog.h",
        "platform/n64/src/arenas/flat/flat_stage.c",
        "platform/n64/src/arenas/flat/flat_stage.h",
        "platform/n64/src/arenas/flat/stage_decode_rsp.c",
        "platform/n64/src/arenas/flat/stage_decode.inc",
        "platform/n64/src/arenas/flat/stage_decode_rsp.h",
        "platform/n64/src/arenas/flat/rsp_stage_decode.S",
        "platform/n64/src/io/assets.c",
        "platform/n64/src/io/assets.h",
        "platform/n64/Makefile",
        "platform/n64/tools/prepare_assets.py",
        "tools/verify/verify_stage_render.py",
        "tools/assets/build_flat_stage_cache.py",
        "assets/generated/catwalk/cache.bin",
    )
]


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host-only", action="store_true")
    parser.add_argument("--build-only", action="store_true")
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--ares", default=DEFAULT_ARES)
    parser.add_argument("--timeout", type=float, default=60)
    args = parser.parse_args()
    if sum((args.host_only, args.build_only, args.skip_build)) > 1:
        parser.error("Choose at most one of --host-only, --build-only, --skip-build")
    out = OUT / "catwalk-stage"
    index = 1
    while out.exists():
        out = OUT / f"catwalk-stage-{index}"
        index += 1
    out.mkdir(parents=True)
    commands = []

    def run(command, log):
        commands.append(command)
        with (out / log).open("w") as stream:
            subprocess.run(command, cwd=ROOT, stdout=stream, stderr=subprocess.STDOUT, check=True)
        return (out / log).read_text()

    test = ROOT / "platform/n64/tests/arenas/arena-catalog-host.c"
    host_inputs = {
        str(p): sha(p)
        for p in (test, ROOT / "platform/n64/src/arenas/arena_catalog.h", Path(__file__))
    }
    host = out / "catalog-host"
    run(
        [
            "cc",
            "-std=c11",
            "-O2",
            "-g",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fsanitize=address,undefined",
            "-fno-omit-frame-pointer",
            "-I" + str(ROOT),
            "-I" + str(ROOT / "platform/n64"),
            str(test),
            "-o",
            str(host),
        ],
        "host-build.log",
    )
    host_hash = sha(host)
    text = run([str(host)], "host-check.log")
    line = next(line for line in text.splitlines() if line.startswith("CATALOG_CHECK "))
    catalog = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", line)}
    assert catalog == {
        "passed": 1,
        "fixed_arenas": 8,
        "variable_arenas": 3,
        "camera_comparisons": 524368,
        "unknown_rejections": 8,
        "existing0and3_unchanged": 1,
    }
    for path, wanted in host_inputs.items():
        assert sha(Path(path)) == wanted, path
    host_report = {
        "passed": True,
        "scope": "Pure host catalog paths/music/counts and signed camera mapping; not N64 execution or whole original arena fidelity.",
        "catalog": catalog,
        "identities": host_inputs,
        "binary_sha256": host_hash,
        "host_sanitizers": ["address", "undefined"],
        "commands": list(commands),
    }
    (out / "host-acceptance.json").write_text(json.dumps(host_report, indent=2) + "\n")
    if args.host_only:
        print(
            json.dumps(
                {"passed": True, "host": catalog, "report": str(out / "host-acceptance.json")},
                indent=2,
            )
        )
        return
    build = ["gmake", "-f", "platform/n64/Makefile", "-j3", "catwalk-stage-check"]
    if not args.skip_build:
        run(build, "build.log")
    identities = {str(p): sha(p) for p in [*SOURCES, Path(__file__), ROM]}
    build_receipt = OUT / "catwalk-stage-build.json"
    if args.skip_build:
        assert json.loads(build_receipt.read_text())["identities"] == identities, (
            "Prepared Catwalk build changed"
        )
    else:
        build_receipt.write_text(
            json.dumps({"build_command": build, "identities": identities}, indent=2) + "\n"
        )
    if args.build_only:
        print(
            json.dumps(
                {
                    "built_rom": str(ROM),
                    "rom_sha256": sha(ROM),
                    "host_report": str(out / "host-acceptance.json"),
                },
                indent=2,
            )
        )
        return
    emulator = None
    report = {
        "passed": False,
        "scope": __doc__,
        "hardware": False,
        "host": host_report,
        "identities": identities,
        "commands": commands,
        "emulator": str(args.ares),
        "emulator_sha256": sha(Path(args.ares)),
    }
    try:
        emulator = Ares(ROM.name, out.name, executable=args.ares)
        try:
            emulator.wait("KI stage check COMPLETE", timeout=args.timeout)
        finally:
            emulator.close()
        text = emulator.log_path.read_text(errors="replace")
        assert "KI stage check arena=15 label=Catwalk" in text
        assert "ASSERTION FAILED:" not in text and "CPU EXCEPTION" not in text
        oracle = out / "source-oracle.json"
        run(
            [
                sys.executable,
                str(ROOT / "tools/verify/verify_stage_render.py"),
                str(emulator.log_path),
                "--stage",
                "catwalk",
                "--report",
                str(oracle),
            ],
            "source-oracle.log",
        )
        result = json.loads(oracle.read_text())
        assert (
            result["all_hashes_match"]
            and result["coarse_planes_checked"] == 14
            and result["fractional_views_checked"] == 42
        )
        assert set(result["boundary_inputs"]) == {0, 1, 791, 792, 793, 1583, 1584}
        assert set(result["camera_inputs"]) == {
            -1,
            0,
            309,
            310,
            245519,
            245520,
            245830,
            246016,
            491349,
            2147483647,
        }
        negatives = {
            int(camera): int(mapped)
            for camera, mapped in re.findall(
                r"Catwalk adapter negative_camera=(-?\d+) mapped=(\d+)", text
            )
        }
        assert negatives == {-310: 0, -2147483648: 0}
        for path, wanted in identities.items():
            assert sha(Path(path)) == wanted, path
        assert sha(host) == host_hash and sha(Path(args.ares)) == report["emulator_sha256"]
        report.update(
            passed=True,
            source_format=result,
            adapter_negative_camera_guards=negatives,
            adapter_negative_camera_scope="Existing Mac adapter guard only; negative quotient source unsigned-clamp equivalence is not claimed.",
            limitations=[
                "Existing whole-image clamping and original scratch-edge exclusions retained.",
                "No natural fight/core-state/audio/UI-return/cadence/SD or physical hardware acceptance.",
            ],
        )
    except Exception as error:
        report["error"] = repr(error)
        raise
    finally:
        if emulator:
            report.update(
                emulator_command=emulator.args,
                emulator_closed=emulator.process.poll() is not None,
                log=str(emulator.log_path),
                log_sha256=sha(emulator.log_path),
                settings_sha256=sha(emulator.settings_file),
                stderr_sha256=sha(emulator.stderr_path),
            )
        (out / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            {"passed": True, "source_format": result, "report": str(out / "acceptance.json")},
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
