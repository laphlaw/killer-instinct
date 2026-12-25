#!/usr/bin/env python3
"""Run every T2 fidelity check and report one result.

Runs the core tests, the host checks, the move and command matrices, and the arcade reference
suite. All of them always run. Exits 1 if any fails and 2 if inputs are missing.
"""

import argparse
import os
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from arcade_inputs import require_directory

ROOT = Path(__file__).resolve().parents[2]
INPUTS = (
    "assets/generated/hit-effects.bin",
    "build/generated/combat_data.h",
    "build/generated/command_data.h",
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--output", type=Path, required=True, help="New directory for logs and reports"
    )
    parser.add_argument(
        "--reference-dir", type=Path, help="Private arcade captures (or ARCADE_REFERENCE_DIR)"
    )
    args = parser.parse_args()
    reference = require_directory(
        parser, args.reference_dir, "--reference-dir", "ARCADE_REFERENCE_DIR"
    )
    missing = [path for path in INPUTS if not (ROOT / path).is_file()]
    if missing:
        parser.error(f"Run gmake desktop-assets first. Missing: {', '.join(missing)}")
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)

    tools = ROOT / "tools/verify"
    checks = (
        ("Core AI tests", [sys.executable, tools / "run_core_ai_tests.py", "--out", out / "core"]),
        ("Host checks", [sys.executable, tools / "run_host_checks.py", "--output", out / "host"]),
        (
            "Move matrix",
            [sys.executable, tools / "verify_move_coverage.py", "--output", out / "moves"],
        ),
        (
            "Command matrix",
            [sys.executable, tools / "verify_command_coverage.py", "--output", out / "commands"],
        ),
        (
            "Arcade reference",
            [
                os.environ.get("MAKE", "gmake"),
                "--no-print-directory",
                "test-reference",
                f"VERIFY_DIR={out}",
            ],
        ),
    )
    environment = {**os.environ, "ARCADE_REFERENCE_DIR": str(reference)}
    results = []
    for name, command in checks:
        print(f"Running {name.lower()}", flush=True)
        log = out / f"{name.lower().replace(' ', '-')}.log"
        started = time.monotonic()
        with log.open("w") as stream:
            code = subprocess.run(
                [str(part) for part in command],
                cwd=ROOT,
                env=environment,
                stdout=stream,
                stderr=subprocess.STDOUT,
            ).returncode
        results.append((name, code, time.monotonic() - started, log))

    print("\nT2 fidelity")
    for name, code, seconds, log in results:
        print(f"  {'PASS' if not code else 'FAIL'}  {name} ({seconds:.0f} s)")
        if code:
            print(f"        exit {code}, see {log}")
            for line in log.read_text(errors="replace").splitlines()[-5:]:
                print(f"        {line[:200]}")
    failed = sum(bool(code) for _, code, _, _ in results)
    print(f"{len(results) - failed} of {len(results)} checks passed. Logs: {out}")
    return int(bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
