#!/usr/bin/env python3
"""Check the N64 2025 narration, logo handoff and Start interruption in Ares."""

import argparse
from hashlib import sha256
import json
import os
from pathlib import Path

from ares import Ares


def check(rom, out, attempt, interrupt):
    saves = out / f"boot-{attempt}"
    saves.mkdir()
    os.environ["ARES_SAVE_DIR"] = str(saves)
    qa = Ares(str(rom), f"{out.name}-intro-{attempt}")
    try:
        boot = qa.wait("ARCADE_BOOT ", timeout=90)
        assert boot["phase"] == 16, boot
        start = qa.wait("ULTRA64_VOICE start ", timeout=90)
        if interrupt:
            qa.command("input press p1:start 150")
            title = qa.wait("UI_STATE ", lambda r: r["phase"] == 0 and r["phase_tick"] >= 15)
            assert any(line.startswith("ULTRA64_VOICE stop ") for line in qa.lines)
            return dict(log=str(qa.log_path), start=start, title=title)

        end = qa.wait("ULTRA64_VOICE complete ", timeout=30)
        assert end["samples"] == start["samples"], (start, end)
        logo = qa.wait("ARCADE_OPENING release scene=4 ", timeout=30)
        assert logo["first"] == 10 and logo["last"] == 219, logo
        # A completed voice alone would miss a hang loading the next logo.
        following = qa.wait("ARCADE_OPENING release scene=5 ", timeout=30)
        assert following["drawn"] > 1, following
        return dict(log=str(qa.log_path), start=start, end=end, ultra=logo, following=following)
    finally:
        qa.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    rom = args.rom.resolve()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    digest = sha256(rom.read_bytes()).hexdigest()
    runs = []
    for attempt in range(1, 5):
        run = check(rom, out, attempt, interrupt=attempt == 4)
        print(f"Boot {attempt} passed, log {run['log']}", flush=True)
        runs.append(run)
    assert sha256(rom.read_bytes()).hexdigest() == digest
    receipt = dict(
        passed=True,
        Ares_only=True,
        sha256=digest,
        rom=str(rom),
        scope="Three complete cold openings and Start during the 2025 voice on a fourth boot",
        runs=runs,
    )
    (out / "ares-verification.json").write_text(json.dumps(receipt, indent=2) + "\n")


if __name__ == "__main__":
    main()
