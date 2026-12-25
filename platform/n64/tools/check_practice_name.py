#!/usr/bin/env python3
"""Check Practice entry audio and shortcuts in Ares."""

import argparse
import hashlib
import json
from pathlib import Path
import re

from ares import Ares

# Native character ID, right-side DCS command, source track frames, and carousel path.
DUMMIES = {
    "fulgore": (1, 1380, 147, ()),
    "combo": (0, 1366, 214, (10, 0)),
    "jago": (3, 1364, 129, (10, 0, 3)),
    "eyedol": (10, 1382, 120, (10,)),
}


def check_practice_shortcuts(qa, practice):
    def wait_in_fight():
        frame = qa.wait("KI_PERF ")["frame"]
        qa.wait("KI_PERF ", lambda row: row["frame"] >= frame + 10)

    def reset_count():
        return sum(line.startswith("PRACTICE_RESET ") for line in qa.lines)

    wait_in_fight()
    assert reset_count() == 1, qa.log_path
    qa.command("input hold p1:z 600000")
    wait_in_fight()
    assert reset_count() == 1, qa.log_path
    before_shortcuts = len(qa.lines)
    qa.command("input release all")
    reset = qa.wait("PRACTICE_RESET ")
    for key in ("fighter", "dummy", "stage", "palette1", "palette2", "cpu_mask", "auto_refill"):
        assert reset[key] == practice[key], (reset, practice)
    if practice["camera_distance"]:
        assert 0 < reset["camera_distance"] < practice["camera_distance"] / 2, (reset, practice)
    first_frame = qa.wait("KI_PERF ")
    wait_in_fight()
    qa.command("input hold p1:z 600000")
    qa.command("input press p1:c-left 200")
    saved = qa.wait("PRACTICE_POSITION ", lambda row: row["save"])
    assert saved["ok"] == 1, saved
    qa.command("input release all")

    # The default Z+B chord sets Ultra Ready. Release B before releasing Z.
    wait_in_fight()
    qa.command("input hold p1:z 600000")
    wait_in_fight()
    qa.command("input press p1:b 200")
    health = qa.wait("PRACTICE_HEALTH ", lambda row: row["bar"] == 1)
    frame = qa.wait("KI_PERF ")["frame"]
    qa.wait("KI_PERF ", lambda row: row["frame"] >= frame + 30)
    qa.command("input release all")
    wait_in_fight()
    assert reset_count() == 2, qa.log_path

    qa.command("input hold p1:z 600000")
    qa.command("input press p1:c-right 200")
    restored = qa.wait("PRACTICE_POSITION ", lambda row: not row["save"])
    assert restored["ok"] == 1, restored
    for key in ("bytes", "tick", "p1x", "p2x", "life2", "bar2"):
        assert restored[key] == saved[key], (restored, saved)
    qa.command("input release all")
    wait_in_fight()
    assert reset_count() == 2, qa.log_path
    assert not any(line.startswith("AUDIO_RESET ") for line in qa.lines[before_shortcuts:]), (
        qa.log_path
    )
    # Unbound Z+R used to launch a demo or switch the Canyon deck renderer.
    for port in ("p1", "p2"):
        qa.command(f"input hold {port}:z 600000")
        wait_in_fight()
        qa.command(f"input hold {port}:r 600000")
        wait_in_fight()
        qa.command("input release all")
        wait_in_fight()
    assert not any(
        line.startswith(("RESET ", "CANYON_DECK_RENDERER ")) for line in qa.lines[before_shortcuts:]
    ), qa.log_path
    assert reset_count() == 2, qa.log_path
    return dict(
        reset=reset, reset_frame_vi_delta=first_frame["dvi"], chord=health, restored=restored
    )


def check(rom, output, dummy, button, emulator):
    sha = hashlib.sha256(rom.read_bytes()).hexdigest()
    assert rom.name == "Killer-Instinct.z64", rom
    qa = Ares(str(rom), f"{output.name}-{sha[:8]}", executable=emulator)

    def ui(phase, predicate=lambda row: True):
        return qa.wait(
            "UI_STATE ", lambda row: row["phase"] == phase and predicate(row), timeout=60
        )

    def hold(key):
        qa.command(f"input hold p1:{key} 600000")

    def release():
        qa.command("input release all")

    try:
        qa.wait("READY ", timeout=100)
        boot = qa.wait("ARCADE_BOOT ", timeout=100)
        if boot["phase"] != 0:
            hold("start")
            ui(0, lambda row: row["phase_tick"] >= 15)
            release()
        ui(0, lambda row: row["phase_tick"] >= 23)
        # Practice is the row below Arcade.
        for _ in range(1):
            tick = ui(0)["tick"]
            hold("down")
            tick = ui(0, lambda row: row["tick"] >= tick + 10)["tick"]
            release()
            ui(0, lambda row: row["tick"] >= tick + 10)
        hold("a")
        selected = ui(1)
        release()
        ui(1, lambda row: row["tick"] > selected["tick"] + 8)
        hold("b")
        first = ui(1, lambda row: row["confirmed1"] and not row["confirmed2"])
        release()
        ui(1, lambda row: row["tick"] > first["tick"] + 12)
        for character in DUMMIES[dummy][3]:
            hold("right")
            moved = ui(1, lambda row: row["character2"] == character)
            release()
            ui(1, lambda row: row["tick"] >= moved["tick"] + 8)
        hold(button)
        locked = qa.wait("UI_PHASE ", lambda row: row["old"] == 1 and row["phase"] == 8)
        release()
        for index, key in enumerate(("a", "b", "start"), start=1):
            ui(8, lambda row: row["phase_tick"] >= index * 10)
            hold(key)
            if key != "start":
                ui(8, lambda row: row["phase_tick"] >= index * 10 + 5)
                release()
        practice = qa.wait("PRACTICE_RESET ", timeout=40)
        qa.wait(
            "KI_PERF ",
            lambda row: row["tick"] >= 12
            and not any(row[key] for key in ("combat_error1", "combat_error2", "effects_error")),
        )
        release()
        shortcuts = check_practice_shortcuts(qa, practice)
    finally:
        qa.close()

    def events(prefix):
        return [
            (i, {k: int(value) for k, value in re.findall(r"(\w+)=(-?\d+)", line)})
            for i, line in enumerate(qa.lines)
            if line.startswith(prefix)
        ]

    start = events("PRACTICE_NAME_AUDIO start ")
    done = events("PRACTICE_NAME_AUDIO done ")
    stages = events("PRACTICE_RANDOM_STAGE ")
    load_audio = events("PRACTICE_LOAD_AUDIO ")
    report = dict(
        passed=False,
        Ares_only=True,
        rom=str(rom),
        sha256=sha,
        log=str(qa.log_path),
        dummy=dummy,
        button=button,
        locked=locked,
        practice=practice,
        shortcuts=shortcuts,
        name_start=start,
        name_done=done,
        stage_load=stages,
        load_audio=load_audio,
    )
    receipt = output / "ares-verification.json"
    try:
        assert not any("ASSERTION FAILED:" in line or "CPU EXCEPTION" in line for line in qa.lines)
        assert len(start) == len(done) == len(stages) == len(load_audio) == 1, report
        (start_at, started), (done_at, played), (stage_at, _) = start[0], done[0], stages[0]
        audio_at, audio = load_audio[0]
        character, command, frames, _ = DUMMIES[dummy]
        assert practice["dummy"] == character and practice["cpu_mask"] == 0
        assert started["tick"] == locked["tick"] and started["command"] == command
        assert started["frames"] == frames and played["played"] >= started["end"]
        assert played["tick"] - started["tick"] >= frames * 0.00768 * 58.98 - 1
        assert start_at < done_at < stage_at < audio_at
        assert audio["gaps"] == 0 and audio["music"] > 0, report
        assert not any(
            line.startswith(("AUDIO_GAP ", "AUDIO_RESET ", "PLAYER_MENU "))
            for line in qa.lines[start_at:audio_at]
        )
        assert not any(line.startswith("UI_MEDIA ") for line in qa.lines[start_at:stage_at])
        assert hashlib.sha256(rom.read_bytes()).hexdigest() == sha
        report["passed"] = True
    finally:
        receipt.write_text(json.dumps(report, indent=2) + "\n")
    print(receipt)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--dummy", choices=DUMMIES, default="fulgore")
    parser.add_argument("--button", choices=("a", "start"), default="a")
    parser.add_argument("--ares", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    check(args.rom.resolve(), args.output.resolve(), args.dummy, args.button, args.ares)
