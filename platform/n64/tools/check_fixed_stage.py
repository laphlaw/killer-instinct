#!/usr/bin/env python3
"""Five original fixed KIGCv2 arenas through the current N64 renderer.

Reuses the maintained Catwalk host catalog check and original-disk pixel oracle.
Target fixture retains the production workspace and reserved bank across arenas.
Use --host-only or --build-only without an emulator. Target runs must be serial.
"""

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
from ares import Ares, ROOT, DEFAULT_ARES
from check_industrial_warehouse_stage import sha

OUT = ROOT / "build/n64"
ROM = OUT / "ki-fixed-stage-check.z64"
STAGES = (
    ("temple", 10, 220),
    ("factory", 12, 160),
    ("lava", 14, 230),
    ("castle", 1, 220),
    ("statue", 11, 400),
)
SOURCES = [
    ROOT / p
    for p in (
        "platform/n64/tests/arenas/fixed-stage-check.c",
        "platform/n64/tests/arenas/arena-catalog-host.c",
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
        "platform/n64/tools/check_industrial_warehouse_stage.py",
        "tools/verify/verify_stage_render.py",
        "tools/assets/build_flat_stage_cache.py",
    )
]
SOURCES += [ROOT / f"assets/generated/{name}/cache.bin" for name, _, _ in STAGES]


def check_workspace(text):
    pointers = ("bank", "workspace", "image", "interpolated", "half", "refs")
    rows = []
    for line in text.splitlines():
        if line.startswith("KI_STAGE_WORKSPACE "):
            rows.append(
                {
                    k: v if k == "action" else int(v, 16 if k in pointers else 10)
                    for k, v in re.findall(r"(\w+)=(\S+)", line)
                }
            )
    assert len(rows) == 10, "Require an open/close pair for every retained arena"
    original = {k: rows[0][k] for k in pointers}
    assert all(original.values()) and len(set(original.values())) == len(pointers)
    for i, (name, arena, _) in enumerate(STAGES):
        logical = (ROOT / f"assets/generated/{name}/cache.bin").stat().st_size
        for action, row in zip(("open", "close"), rows[2 * i : 2 * i + 2]):
            assert (row["action"], row["arena"]) == (action, arena)
            assert {k: row[k] for k in pointers} == original, (
                "Workspace/bank addresses changed across close/reopen"
            )
            assert row["capacity"] == 2344064 and row["logical"] == logical < row["capacity"]
            if action == "open":
                assert row["adopted"] == int(i == 0)
            else:
                assert row["cleared"] == row["bank_guard"] == row["tail_guard"] == 1
    assert re.findall(
        r"KI_STAGE_WORKSPACE_COMPLETE arenas=(\d+) adoption=(\d+) reopens=(\d+) retained_bytes=(\d+) bank_capacity=(\d+)",
        text,
    ) == [("5", "1", "4", "480512", "2344064")]
    return {
        "arenas": 5,
        "adoptions": 1,
        "reopens": 4,
        "retained_bytes": 480512,
        "bank_capacity": 2344064,
        "stable_pointers": original,
        "bank_and_unused_tail_guards": True,
        "rows": rows,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host-only", action="store_true")
    parser.add_argument("--build-only", action="store_true")
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--ares", default=DEFAULT_ARES)
    parser.add_argument("--timeout", type=float, default=120)
    args = parser.parse_args()
    if sum((args.host_only, args.build_only, args.skip_build)) > 1:
        parser.error("Choose at most one of --host-only, --build-only, --skip-build")
    out = OUT / "fixed-stage"
    index = 1
    while out.exists():
        out = OUT / f"fixed-stage-{index}"
        index += 1
    out.mkdir(parents=True)
    commands = []

    def run(command, log):
        commands.append(command)
        with (out / log).open("w") as stream:
            subprocess.run(command, cwd=ROOT, stdout=stream, stderr=subprocess.STDOUT, check=True)
        return (out / log).read_text()

    # One maintained host check covers old0/3/15 plus all five new catalog rows.
    host_command = [
        sys.executable,
        str(ROOT / "platform/n64/tools/check_industrial_warehouse_stage.py"),
        "--host-only",
    ]
    host_result = json.loads(run(host_command, "host-check.log"))
    assert host_result["passed"]
    host_path = Path(host_result["report"])
    host = json.loads(host_path.read_text())
    assert (
        host["passed"]
        and host["catalog"]["fixed_arenas"] == 8
        and host["catalog"]["variable_arenas"] == 3
    )
    assert (
        host["catalog"]["camera_comparisons"] == 524368
        and host["catalog"]["unknown_rejections"] == 8
    )
    host_identity = sha(host_path)
    if args.host_only:
        report = {
            "passed": True,
            "scope": "Maintained host catalog guards only; no new target execution.",
            "host_report": str(host_path),
            "host_report_sha256": host_identity,
            "host": host,
            "script_sha256": sha(Path(__file__)),
            "commands": commands,
            "emulator": False,
            "hardware": False,
        }
        (out / "host-acceptance.json").write_text(json.dumps(report, indent=2) + "\n")
        print(
            json.dumps(
                {
                    "passed": True,
                    "host": host["catalog"],
                    "report": str(out / "host-acceptance.json"),
                },
                indent=2,
            )
        )
        return
    build = ["gmake", "-f", "platform/n64/Makefile", "-j3", "fixed-stage-check"]
    if not args.skip_build:
        run(build, "build.log")
    identities = {str(p): sha(p) for p in [*SOURCES, Path(__file__), ROM]}
    build_receipt = OUT / "fixed-stage-build.json"
    if args.skip_build:
        assert json.loads(build_receipt.read_text())["identities"] == identities, (
            "Prepared fixed-stage build changed"
        )
    else:
        build_receipt.write_text(
            json.dumps({"build_command": build, "identities": identities}, indent=2) + "\n"
        )
    if args.build_only:
        print(
            json.dumps(
                {"built_rom": str(ROM), "rom_sha256": sha(ROM), "host_report": str(host_path)},
                indent=2,
            )
        )
        return
    emulator = None
    report = {
        "passed": False,
        "scope": __doc__,
        "hardware": False,
        "host_report": str(host_path),
        "host_report_sha256": host_identity,
        "identities": identities,
        "commands": commands,
        "emulator": str(args.ares),
        "emulator_sha256": sha(Path(args.ares)),
    }
    try:
        emulator = Ares(ROM.name, out.name, executable=args.ares)
        try:
            emulator.wait("KI fixed-stage family COMPLETE", timeout=args.timeout)
        finally:
            emulator.close()
        text = emulator.log_path.read_text(errors="replace")
        assert "KI fixed-stage family COMPLETE arenas=5" in text
        assert "ASSERTION FAILED:" not in text and "CPU EXCEPTION" not in text
        completed = re.findall(r"KI fixed-stage check COMPLETE arena=(\d+) label=(\w+)", text)
        assert completed == [(str(arena), name.title()) for name, arena, _ in STAGES]
        workspace = check_workspace(text)
        results = []
        for name, arena, divisor in STAGES:
            assert f"KI stage check arena={arena} label={name.title()}" in text
            oracle = out / f"{name}-source-oracle.json"
            run(
                [
                    sys.executable,
                    str(ROOT / "tools/verify/verify_stage_render.py"),
                    str(emulator.log_path),
                    "--stage",
                    name,
                    "--report",
                    str(oracle),
                ],
                f"{name}-source-oracle.log",
            )
            result = json.loads(oracle.read_text())
            assert (
                result["all_hashes_match"]
                and result["coarse_planes_checked"] == 14
                and result["fractional_views_checked"] == 42
            )
            assert result["retained_descriptors"] == 100 and result["retained_motion_maps"] == 99
            assert result["original_camera_divisor"] == divisor
            assert set(result["boundary_inputs"]) == {0, 1, 791, 792, 793, 1583, 1584}
            assert set(result["camera_inputs"]) == {
                -1,
                0,
                divisor - 1,
                divisor,
                792 * divisor - 1,
                792 * divisor,
                793 * divisor,
                794 * divisor - 1,
                1585 * divisor - 1,
                2147483647,
            }
            negatives = {
                int(camera): int(mapped)
                for camera, mapped in re.findall(
                    name.title() + r" adapter negative_camera=(-?\d+) mapped=(\d+)", text
                )
            }
            assert negatives == {-divisor: 0, -2147483648: 0}
            results.append(
                {
                    "arena": arena,
                    "source_format": result,
                    "adapter_negative_camera_guards": negatives,
                    "oracle_report_sha256": sha(oracle),
                }
            )
        for path, wanted in identities.items():
            assert sha(Path(path)) == wanted, path
        assert sha(host_path) == host_identity and sha(Path(args.ares)) == report["emulator_sha256"]
        report.update(
            passed=True,
            stages=results,
            coarse_planes_checked=70,
            fractional_views_checked=210,
            retained_workspace=workspace,
            adapter_negative_camera_scope="Existing Mac adapter guards only; negative quotient source unsigned-clamp equivalence is not claimed.",
            limitations=[
                "Original-disk source-format views with existing whole-image clamp and scratch-edge exclusions.",
                "No natural fight/core-state/audio/UI-return/cadence/SD or physical hardware acceptance.",
                "Castle stairs use the unchanged shared core; retained Sabre launch/contact discrepancies remain open.",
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
            {
                "passed": True,
                "arenas": len(results),
                "coarse_planes": 70,
                "fractional_views": 210,
                "report": str(out / "acceptance.json"),
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
