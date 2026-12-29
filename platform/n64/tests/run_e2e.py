#!/usr/bin/env python3
"""Run the standard N64 integration scenarios against one exact ROM."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
from uuid import uuid4

TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
from ares import DEFAULT_ARES  # noqa: E402


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--ares", type=Path, default=DEFAULT_ARES)
    args = parser.parse_args()
    if not __debug__:
        parser.error("Run without Python optimization to enable assertions")
    rom, ares = args.rom.resolve(), args.ares.resolve()
    if not rom.is_file() or rom.name != "Killer-Instinct.z64":
        parser.error(f"expected a built Killer-Instinct.z64: {rom}")
    if not ares.is_file():
        parser.error(f"controller-capable Ares executable does not exist: {ares}")
    digest = sha256(rom)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    # Each existing check records the ROM it actually opened.
    checks = [
        ("controls", "check_current_controls.py", ["--rom", rom], "--output", "acceptance.json"),
        (
            "arcade-ladder",
            "check_arcade_ladder_seed.py",
            ["--rom", rom],
            "--out",
            "ares-verification.json",
        ),
        ("practice", "check_practice_name.py", [rom], "--output", "ares-verification.json"),
        (
            "practice-combos",
            "check_combo_challenges.py",
            ["--rom", rom, "--tj-only"],
            "--output",
            "acceptance.json",
        ),
    ]
    results = {}
    report = dict(
        passed=False,
        Ares_only=True,
        physical_hardware=False,
        rom=str(rom),
        sha256=digest,
        emulator=str(ares),
        checks=results,
    )
    run_id = uuid4().hex[:8]
    for name, script, arguments, output_flag, receipt_name in checks:
        # The child scripts use the output directory name as part of their Ares log label.
        check_output = output / f"{name}-{run_id}"
        receipt = check_output / receipt_name
        saves = output / f"{name}-saves"
        saves.mkdir()
        print(f"N64 E2E: {name}", flush=True)
        run = subprocess.run(
            [sys.executable, TOOLS / script, *arguments, output_flag, check_output],
            env=dict(os.environ, ARES_QA=str(ares), ARES_SAVE_DIR=str(saves)),
        )
        valid = False
        if receipt.is_file():
            child = json.loads(receipt.read_text())
            valid = (
                child.get("passed") is True
                and child.get("Ares_only") is True
                and child.get("rom") == str(rom)
                and child.get("sha256") == digest
            )
        results[name] = dict(
            passed=run.returncode == 0 and valid,
            exit_code=run.returncode,
            receipt=str(receipt) if receipt.is_file() else None,
        )
    report["rom_unchanged"] = sha256(rom) == digest
    report["passed"] = report["rom_unchanged"] and all(
        result["passed"] for result in results.values()
    )
    receipt = output / "acceptance.json"
    receipt.write_text(json.dumps(report, indent=2) + "\n")
    print(receipt)
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())
