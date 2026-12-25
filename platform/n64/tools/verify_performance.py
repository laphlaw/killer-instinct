#!/usr/bin/env python3
"""Measure the fight sweep and scenes in Ares and compare them with the recorded baseline."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

import explore_fight_performance as explorer
import fight_performance_limits as limits

PERFORMANCE = Path(__file__).resolve().parents[1] / "tests/performance"
BASELINE = PERFORMANCE / "ares-baseline.json"
PADS = (32, 256, 4096, 8192)
SUITES = {
    "sweep": ["--seed", "1", "--ticks", "180", "--duel"],
    "scenes": ["--scenes", PERFORMANCE / "scenes.json"],
}


def run(*arguments, saves=None):
    subprocess.run(
        [sys.executable, explorer.__file__, *map(str, arguments)],
        check=True,
        env=dict(os.environ, **({"ARES_SAVE_DIR": str(saves)} if saves else {})),
    )


def measure(folder):
    # Saved options can change what the game draws, so each run starts without any.
    saves = folder / "saves"
    saves.mkdir()
    run("ares", "--output", folder, saves=saves)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, required=True, help="Game build directory")
    parser.add_argument("--output", type=Path, required=True, help="Fresh output directory")
    parser.add_argument("--parent", type=Path, help="results.json from a run of the parent commit")
    parser.add_argument("--baseline", type=Path, default=BASELINE)
    parser.add_argument("--accept", metavar="REASON", help="Allow slower timing and record why")
    parser.add_argument(
        "--record", metavar="REASON", help="Write the baseline and record why it changed"
    )
    parser.add_argument(
        "--jobs",
        type=int,
        default=1,
        help="Ares runs at once. Identical ROMs differed slightly when run four at a time",
    )
    args = parser.parse_args()
    for reason in (args.accept, args.record):
        if reason is not None and not reason.strip():
            parser.error("Give a written reason")
    out = args.output.resolve()
    out.mkdir(parents=True)
    emulator = Path(explorer.DEFAULT_ARES)
    results = dict(
        rom_sha256=explorer.sha(args.game / explorer.ROM_NAME),
        emulator_sha256=hashlib.sha256(emulator.read_bytes()).hexdigest(),
        layout_pads=list(PADS),
        suites={},
    )
    folders = []
    for name, options in SUITES.items():
        pads = [word for pad in PADS for word in ("--layout-pad", pad)]
        run("build", "--parent", args.game, "--output", out / name, *options, *pads)
        folders += [out / name / f"layout-{pad}" for pad in PADS]
    with ThreadPoolExecutor(args.jobs) as pool:
        list(pool.map(measure, folders))
    for name in SUITES:
        results["suites"][name] = limits.summarize(*explorer.read_run(out / name, "ares"))
    (out / "results.json").write_text(json.dumps(results, indent=1) + "\n")
    print(out / "results.json")
    if args.record:
        args.baseline.write_text(json.dumps(dict(reason=args.record, **results), indent=1) + "\n")
        print(f"Recorded {args.baseline}")
        return 0

    passed = True
    for kind, path in (("cumulative", args.baseline), ("parent", args.parent)):
        if not path:
            continue
        before = json.loads(path.read_text())
        if before["emulator_sha256"] != results["emulator_sha256"]:
            print(
                "A different Ares build measured the baseline. Timing may not be comparable.",
                file=sys.stderr,
            )
        for name in SUITES:
            result = limits.compare(before["suites"][name], results["suites"][name], kind)
            print(
                f"{name} against {kind if kind == 'parent' else 'the baseline'}, mean change "
                "(positive is worse): "
                + ", ".join(f"{k} {v:+.3f}" for k, v in result["mean_change"].items())
            )
            passed &= limits.passed(result, args.accept, limits.LAYOUTS)
            results.setdefault("comparisons", []).append(dict(kind=kind, suite=name, **result))
    (out / "results.json").write_text(
        json.dumps(dict(results, accepted=args.accept, passed=passed), indent=1) + "\n"
    )
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
