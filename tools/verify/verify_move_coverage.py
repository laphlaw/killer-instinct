#!/usr/bin/env python3
"""Run the extracted KI1 action inventory through deterministic core scenarios.

The default run must match tests/fixtures/move-matrix.txt exactly. The file
records the native core's results, so a difference means behavior changed. After
confirming that a change is intended, refresh it with --write-expected.
"""

import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import subprocess

from audit_cinematic_coverage import FIGHTERS, ROOT, combat_tables
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from core_paths import core_path

CONTEXTS = ("neutral", "close", "close_low_life", "airborne")
FIELDS = (
    "seat",
    "context",
    "outcome",
    "ticks",
    "p1_error",
    "p2_error",
    "effects_errors",
    "hits",
    "finisher_type",
    "ultra_mode",
)
EXPECTED = ROOT / "tests/fixtures/move-matrix.txt"
CASE_COLUMNS = ("outcome", "ticks", "hits", "finisher_type", "ultra_mode")
ERROR_COLUMNS = ("p1_error", "p2_error", "effects_errors")


def compile_runner(output):
    runner = output / "move-coverage"
    sources = ("game", "simulation", "commands", "animation", "effects")
    subprocess.run(
        [
            "cc",
            "-std=c11",
            "-O2",
            "-ffp-contract=off",
            "-I",
            str(ROOT),
            str(ROOT / "tests/core/move_coverage.c"),
            *[str(core_path(ROOT, name + ".c")) for name in sources],
            "-lm",
            "-o",
            str(runner),
        ],
        check=True,
    )
    return runner


def scenario_results(run):
    results = {}
    for row in csv.DictReader(run.stdout.splitlines(), fieldnames=FIELDS):
        key = int(row["seat"]), int(row["context"])
        if key in results:
            raise ValueError(f"Duplicate scenario result {key}")
        results[key] = {
            "outcome": row["outcome"],
            "ticks": int(row["ticks"]),
            "p1_error": "0x" + row["p1_error"].zfill(8),
            "p2_error": "0x" + row["p2_error"].zfill(8),
            "effects_errors": int(row["effects_errors"]),
            "hits": int(row["hits"]),
            "finisher_type": int(row["finisher_type"]),
            "ultra_mode": int(row["ultra_mode"]),
        }
    return [
        {"seat": seat + 1, "context": context, **results.get((seat, index), {"outcome": "not_run"})}
        for seat in range(2)
        for index, context in enumerate(CONTEXTS)
    ]


def regressions_against(previous, current):
    indexed = {
        (row["fighter"], row["opponent"], row["action"], case["seat"], case["context"]): case
        for row in current
        for case in row["cases"]
    }
    regressions = []
    for row in previous:
        for case in row["cases"]:
            if case["outcome"] != "exited":
                continue
            key = row["fighter"], row["opponent"], row["action"], case["seat"], case["context"]
            new = indexed.get(key)
            if (
                new is None
                or new["outcome"] != "exited"
                or any(
                    case[field] and case[field] != new[field]
                    for field in ("finisher_type", "ultra_mode")
                )
            ):
                regressions.append({"case": list(key), "previous": case, "current": new})
    return regressions


def case_cell(case):
    """Every recorded field, omitting the errors when there are none."""
    columns = CASE_COLUMNS
    if any(int(str(case.get(column, 0)), 0) for column in ERROR_COLUMNS):
        columns += ERROR_COLUMNS
    return ",".join(str(case.get(column, "")) for column in columns)


def expected_lines(records):
    """One line per action: its key, then one cell per seat and starting context."""
    return {
        f"{row['fighter']} {row['action']} {row['script']} vs {row['opponent']}": [
            case_cell(case) for case in row["cases"]
        ]
        for row in records
    }


def compare_expected(path, records, fighter):
    expected = {}
    for line in path.read_text().splitlines():
        key, *cells = line.split(" | ")
        if not fighter or key.startswith(fighter + " "):
            expected[key] = cells
    if not expected:
        raise ValueError(f"No expected results in {path}")
    current = expected_lines(records)
    cases = [f"seat {seat + 1} {context}" for seat in range(2) for context in CONTEXTS]
    mismatches = []
    for key in sorted(expected.keys() | current.keys()):
        if key not in expected or key not in current:
            mismatches.append(
                f"{key}: {'missing' if key in expected else 'not in the expected file'}"
            )
            continue
        mismatches.extend(
            f"{key}, {case}: expected {old}, got {new}"
            for case, old, new in zip(cases, expected[key], current[key], strict=True)
            if old != new
        )
    return mismatches


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--effects", type=Path, default=ROOT / "assets/generated/hit-effects.bin")
    parser.add_argument("--fighter", choices=FIGHTERS)
    parser.add_argument(
        "--all-opponents", action="store_true", help="Repeat each action against the entire roster"
    )
    parser.add_argument(
        "--baseline", type=Path, help="Reject regressions from a matching prior matrix"
    )
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Fail if any scenario stops with an error or cannot run",
    )
    parser.add_argument(
        "--write-expected",
        action="store_true",
        help="Replace the expected results after an intended behavior change",
    )
    args = parser.parse_args()
    if args.write_expected and (args.fighter or args.all_opponents):
        parser.error("--write-expected requires the default full run")
    baseline = json.loads(args.baseline.read_text())["results"] if args.baseline else []
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    runner = compile_runner(out)
    _, inventory = combat_tables((ROOT / "build/generated/combat_data.h").read_text())
    records = []
    counts = Counter()
    for fighter, roots in zip(FIGHTERS, inventory, strict=True):
        if args.fighter and args.fighter != fighter:
            continue
        attacker = FIGHTERS.index(fighter)
        opponents = (
            FIGHTERS if args.all_opponents else ("Sabrewulf" if fighter == "Combo" else "Combo",)
        )
        for kind, action, script in roots:
            if kind != "action":
                continue
            for opponent in opponents:
                run = subprocess.run(
                    [
                        runner,
                        args.effects.resolve(),
                        str(attacker),
                        str(FIGHTERS.index(opponent)),
                        str(action),
                    ],
                    capture_output=True,
                    text=True,
                )
                cases = scenario_results(run)
                counts.update(case["outcome"] for case in cases)
                records.append(
                    {
                        "fighter": fighter,
                        "opponent": opponent,
                        "action": action,
                        "script": hex(script),
                        "cases": cases,
                        "returncode": run.returncode,
                        **({"stderr": run.stderr.rstrip()} if run.stderr else {}),
                    }
                )
    failed_runs = [row for row in records if row["returncode"]]
    mismatches = []
    if args.write_expected:
        if failed_runs:
            parser.error("Not recording expected results from a failed run")
        EXPECTED.write_text(
            "".join(
                " | ".join((key, *cells)) + "\n" for key, cells in expected_lines(records).items()
            )
        )
    elif not args.all_opponents:
        mismatches = compare_expected(EXPECTED, records, args.fighter)
    report = {
        "scope": "Scripted action entry in the shared native combat core at Castle, "
        "both seats and four starter contexts. Commands, visuals, and full branch "
        "reachability require separate fixtures.",
        "actions": len({(row["fighter"], row["action"]) for row in records}),
        "action_matchups": len(records),
        "scenario_counts": dict(counts),
        "results": records,
        "regressions": regressions_against(baseline, records),
        "mismatches": mismatches,
    }
    (out / "move-coverage.json").write_text(json.dumps(report, indent=2) + "\n")
    print(
        f"{report['actions']} action descriptors across {len(records)} action matchups, {dict(counts)}"
    )
    if report["regressions"]:
        print(f"{len(report['regressions'])} previously completed scenarios regressed")
    for row in failed_runs:
        print(f"Runner failed for {row['fighter']} action {row['action']}: {row['returncode']}")
    if mismatches:
        print(f"{len(mismatches)} scenarios differ from {EXPECTED.relative_to(ROOT)}")
        print("\n".join(mismatches[:20]))
    elif not args.all_opponents and not args.write_expected:
        print("All scenarios match the expected results")
    return bool(
        failed_runs
        or mismatches
        or report["regressions"]
        or args.strict
        and (counts["error"] or counts["not_run"] or counts["setup_unreached"])
    )


if __name__ == "__main__":
    raise SystemExit(main())
