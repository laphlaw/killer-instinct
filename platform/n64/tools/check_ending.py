#!/usr/bin/env python3
"""Verify the Eyedol fight, ending movies, credits skip and return to title in Ares."""

import argparse
import hashlib
import json
from pathlib import Path
from uuid import uuid4

from ares import Ares, DEFAULT_ARES

JAGO, EYEDOL = 3, 10
TITLE, READY, FIGHT, RESULT, ENDING, CREDITS, BOSS = 0, 2, 3, 4, 12, 14, 15
CREDITS_PICTURE = 71


def play(qa, report):
    match = report["match"] = qa.wait("UI_MATCH ", timeout=120)
    assert (match["character1"], match["character2"], match["cpu_mask"]) == (JAGO, EYEDOL, 2), match
    scenes = report["scenes"] = []
    transitions = report["transitions"] = []

    def transition(old, new, timeout=90):
        event = qa.wait("UI_PHASE ", timeout=timeout)
        transitions.append(event)
        assert (event["old"], event["phase"]) == (old, new), event
        return event["tick"]

    def picture(expected):
        shown = qa.wait("ENDING_SHOWN ", timeout=90)
        scenes.append(int(shown["scene"]))
        assert shown["scene"] == expected and shown["picture"] > 0, shown
        assert shown["winner"] == 0 and shown["bout"] == 11, shown

    transition(READY, FIGHT)
    ko = report["knockout"] = qa.wait("ENDING_KO ", timeout=15)
    assert ko["victim"] == 1 and ko["kind"] == 0, ko
    transition(FIGHT, RESULT)
    transition(RESULT, BOSS)
    for scene in (35, 36, 37):
        picture(scene)
    transition(BOSS, ENDING)
    for scene in (50, 51, 52):
        picture(scene)
    start = transition(ENDING, CREDITS)
    picture(CREDITS_PICTURE)
    qa.command("input press p1:a 100")
    elapsed = transition(CREDITS, TITLE, timeout=15) - start
    assert 0 < elapsed < 120, elapsed
    report["title"] = qa.wait(
        "UI_STATE ", lambda row: row["phase"] == TITLE and row["phase_tick"] >= 20, timeout=15
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--ares", type=Path, default=DEFAULT_ARES)
    args = parser.parse_args()
    if not __debug__:
        parser.error("Run without Python optimization to enable assertions")
    rom = args.rom.resolve(strict=True)
    digest = hashlib.sha256(rom.read_bytes()).hexdigest()
    args.output.mkdir(parents=True, exist_ok=False)
    qa = Ares(
        str(rom),
        f"ending-{digest[:8]}-{uuid4().hex[:8]}",
        executable=args.ares,
        save_dir=args.output,
    )
    report = dict(
        passed=False,
        Ares_only=True,
        physical_hardware=False,
        rom=str(rom),
        sha256=digest,
        log=str(qa.log_path),
    )
    receipt = args.output / "acceptance.json"
    try:
        play(qa, report)
        assert hashlib.sha256(rom.read_bytes()).hexdigest() == digest
        report["passed"] = True
    finally:
        qa.close()
        receipt.write_text(json.dumps(report, indent=2) + "\n")
        print(receipt)


if __name__ == "__main__":
    main()
