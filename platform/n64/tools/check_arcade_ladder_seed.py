#!/usr/bin/env python3
"""Check the N64 arcade ladder across cold Ares launches with controller input."""

import argparse
from hashlib import sha256
import json
from pathlib import Path

from ares import Ares


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    rom = args.rom.resolve()
    digest = sha256(rom.read_bytes()).hexdigest()
    assert rom.name == "Killer-Instinct.z64"
    args.out.mkdir(parents=True, exist_ok=False)
    runs = []
    for attempt, entry_tick in enumerate((20, 110, 230)):
        ares = Ares(str(rom), f"{args.out.name}-{attempt}")
        try:
            boot = ares.wait("ARCADE_BOOT ", timeout=120)
            if boot["phase"] != 0:
                ares.command("input hold start 600000")
                ares.wait("UI_STATE ", lambda state: state["phase"] == 0, timeout=90)
                ares.command("input release all")
            ares.wait(
                "UI_STATE ",
                lambda state: state["phase"] == 0 and state["phase_tick"] >= entry_tick,
                timeout=90,
            )
            ares.command("input press start 200")
            ares.wait("UI_STATE ", lambda state: state["phase"] == 1, timeout=90)
            ares.command("input release all")
            ares.command("input press a 200")
            ares.wait("ARCADE_LADDER ", timeout=90)
            line = next(line for line in ares.lines if line.startswith("ARCADE_LADDER "))
            opponents = list(map(int, line.split("=")[1].split(",")))
            assert sorted(opponents) == list(range(11)), opponents
            assert opponents[8:] == [9, 1, 10], opponents
            ares.command("input release all")
            name = ares.wait("LADDER_NAME ", timeout=90)
            versus = ares.wait("UI_AV_START ", timeout=90)
            # Even the shortest name outlasts the old half-second hold.
            assert versus["tick"] - name["tick"] >= name["ticks"] > 30, (name, versus)
            match = ares.wait("UI_MATCH ", timeout=90)
            assert match["character2"] == opponents[0] and match["cpu_mask"] == 2, match
            runs.append(
                dict(
                    opponents=opponents,
                    name=name,
                    versus=versus,
                    match=match,
                    log=str(ares.log_path),
                )
            )
            print(f"N64 launch {attempt + 1}: {opponents}", flush=True)
        finally:
            ares.close()
        assert not any("ASSERTION FAILED" in line or "CPU EXCEPTION" in line for line in ares.lines)
    assert len({tuple(run["opponents"][:8]) for run in runs}) > 1, runs
    assert sha256(rom.read_bytes()).hexdigest() == digest
    receipt = {
        "passed": True,
        "Ares_only": True,
        "sha256": digest,
        "rom": str(rom),
        "scope": "Three cold boots, ladder order, opponent name before VS and first CPU match",
        "runs": runs,
    }
    (args.out / "ares-verification.json").write_text(json.dumps(receipt, indent=2) + "\n")


if __name__ == "__main__":
    main()
