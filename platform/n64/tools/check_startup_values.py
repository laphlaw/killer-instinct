#!/usr/bin/env python3
"""Check in Ares that the running game holds the locked startup values.

The ROM is a game build with SESSION_HOOKS=platform/n64/tests/runtime/startup-values.
It prints every value in tests/startup_values.json at boot and after a short fight in
each arena. tests/host/test_startup_values.py checks the same table without a ROM.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re

from ares import Ares

TABLE = json.loads((Path(__file__).resolve().parents[1] / "tests/startup_values.json").read_text())
FLAT = {0, 1, 2, 3, 4, 10, 11, 12, 13, 14, 15}
ARENAS = FLAT | {5, 6, 7, 8, 9, 20}


def fields(line):
    return {key: int(value) for key, value in re.findall(r"(\w+)=(\d+)", line)}


def differences(lines):
    """Compare a startup-values log with the table. Return every mismatch."""
    wrong, reports, drawn, boot = [], {}, {}, []
    for line in lines:
        tag, _, rest = line.partition(" ")
        if tag == "STARTUP_AT":
            values = reports[rest] = {}
        elif tag == "STARTUP_VALUE":
            value, expression = rest.split(" ", 1)
            values[expression] = int(value)
        elif tag == "STARTUP_DRAWN":
            row = fields(rest)
            drawn[row.pop("arena")] = row
        elif tag == "STARTUP_RAW":
            boot.append({key: value for key, value in fields(rest).items() if key != "heap_free"})
        elif tag == "BG_OPTION":
            wrong.append(f"background option changed: {rest}")
    places = {"boot", *(f"arena{arena}" for arena in ARENAS)}
    if reports.keys() != places:
        wrong.append(f"reports: expected {sorted(places)}, got {sorted(reports)}")
    for place, values in reports.items():
        if values.keys() != {row[1] for row in TABLE}:
            wrong.append(f"{place}: the ROM and the table list different expressions")
        wrong += [
            f"{place}: {name}: expected {expected}, got {values.get(read)}"
            for name, read, _, expected in TABLE
            if values.get(read) != expected
        ]
    # RAW is requested at boot and refused by the first flat arena.
    if boot != [dict(requested=1, menu=1, refused=0)]:
        wrong.append(f"RAW at boot: {boot}")
    if drawn.keys() != ARENAS:
        wrong.append(f"arenas drawn: {sorted(drawn)}")
    for arena, row in drawn.items():
        if arena in FLAT:
            expected = dict(flat=1, raw=0, refused=1, half=3, pipeline=1, nearest=1, command=6)
            if row != expected:
                wrong.append(f"arena {arena} background: expected {expected}, got {row}")
        elif (row["flat"], row["raw"], row["refused"]) != (0, 1, 0):
            wrong.append(f"arena {arena} background: {row}")
    refusals = [line for line in lines if line.startswith("BG_OPTION_REFUSED ")]
    if len(refusals) != 1 or fields(refusals[0])["option"] != 2:
        wrong.append(f"RAW refusals: {refusals}")
    # The refused path still warps fractional scrolls through the half plane.
    if not any(
        line.startswith("STAGE_RAW_ACTIVE calls=1 ") and " fallback=0 " in line for line in lines
    ):
        wrong.append("no half-plane background warp")
    return wrong


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--ares", type=Path, default=os.environ.get("ARES_QA"))
    args = parser.parse_args()
    rom, output = args.rom.resolve(), args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    digest = hashlib.sha256(rom.read_bytes()).hexdigest()
    qa = Ares(str(rom), f"startup-values-{digest[:8]}-{os.getpid()}", executable=args.ares)
    try:
        qa.wait("STARTUP_DONE ", timeout=240)
    finally:
        qa.close()
    wrong = differences(qa.lines)
    if hashlib.sha256(rom.read_bytes()).hexdigest() != digest:
        wrong.append("the ROM changed during the run")
    receipt = output / "acceptance.json"
    receipt.write_text(
        json.dumps(
            dict(
                passed=not wrong,
                Ares_only=True,
                rom=str(rom),
                sha256=digest,
                log=str(qa.log_path),
                values=len(TABLE),
                differences=wrong,
            ),
            indent=2,
        )
        + "\n"
    )
    print(receipt)
    for line in wrong:
        print(line)
    return 1 if wrong else 0


if __name__ == "__main__":
    raise SystemExit(main())
