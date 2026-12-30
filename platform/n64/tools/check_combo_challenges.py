#!/usr/bin/env python3
"""Play each Practice Combo Challenge from the cartridge menus in Ares."""

import argparse
import hashlib
import json
import os
from pathlib import Path
from tempfile import TemporaryDirectory
import time
from uuid import uuid4

from ares import Ares

TARGETS = (63, 62, 55, 50, 49, 45, 39, 39, 36, 35, 80)
PAUSE, CATALOG, FIGHTER = 1, 10, 14
CINDER, CINDER_KILLER = 4, 10
TJ, TJ_KILLER = 2, 11
EYEDOL, EYEDOL_KILLER = 10, 15
KILLER_ROUTES = {
    CINDER: (CINDER_KILLER, 20),
    TJ: (TJ_KILLER, 27),
    8: (18, 23),
    7: (17, 24),
    9: (16, 20),
    6: (14, 20),
    1: (13, 24),
    0: (12, 37),
}


def play(qa, tests, fighter_only=None):
    def press(button):
        qa.command(f"input hold p1:{button} 600000")
        time.sleep(0.13)
        qa.command("input release all")
        time.sleep(0.13)

    def menu(page, row):
        return qa.wait("PLAYER_MENU ", lambda event: event["page"] == page and event["row"] == row)

    qa.wait("READY ", timeout=110)
    boot = qa.wait("ARCADE_BOOT ")
    if boot["phase"] != 0:
        press("start")
    qa.wait("UI_STATE ", lambda event: event["phase"] == 0 and event["phase_tick"] >= 23)
    start = len(qa.lines)
    press("down")
    press("a")
    qa.wait("UI_STATE ", lambda event: event["phase"] == 1)
    press("b")
    press("b")
    practice = qa.wait("PRACTICE_RESET ")
    assert not any(line.startswith("LOAD_BADGE ") for line in qa.lines[start:])
    qa.wait("KI_PERF ", lambda event: event["stage"] == practice["stage"] and event["tick"] >= 12)

    press("start")
    menu(PAUSE, 0)
    press("up")
    menu(PAUSE, 8)
    press("up")
    menu(PAUSE, 7)
    press("a")
    menu(CATALOG, 0)

    def start_challenge(row):
        start = len(qa.lines)
        press("a")
        watch = qa.wait("COMBO_WATCH ", lambda event: event["route"] == row)
        # A challenge on the current stage does not need to load it again.
        lines = qa.lines[start:]
        loaded = any(line.startswith("BG_SAMPLE_STAGE ") for line in lines)
        badge = [line for line in lines if line.startswith("LOAD_BADGE ")]
        if loaded:
            assert any(line.startswith("LOAD_BADGE begin ") for line in badge), badge
            assert any(line.startswith("LOAD_BADGE frames=") for line in badge), badge
        else:
            assert not badge, badge
        return watch

    def watch_route(fighter, row, hits, option):
        watch = start_challenge(row)
        assert watch["target"] == hits and watch["setup"] == (row == 3), watch
        if row == 0:
            press("up")
            press("right")
            qa.wait("COMBO_STEP ", lambda event: event["direction"] == 1)
            forward = int(
                next(
                    line.rsplit("=", 1)[1]
                    for line in reversed(qa.lines)
                    if line.startswith("COMBO_STEP direction=1 ")
                )
            )
            press("left")
            back = qa.wait("COMBO_STEP ", lambda event: event["direction"] == -1)
            assert back["frame"] == forward - 1, (forward, back)
            press("up")
        if watch["setup"]:
            setup = qa.wait("COMBO_SETUP ", timeout=90)
            assert setup["flight"] >= 120 and setup["watching"] == 1, setup
            tests.append(dict(name="fulgore-slow-fireball", result=setup))
        result = qa.wait("COMBO_RESULT ", lambda event: event["route"] == row, timeout=150)
        assert result["hits"] == hits and result["watching"] == 1, result
        tests.append(dict(name="combo-replay", watch=watch, result=result))
        if row == 0:
            voice = qa.wait("COMBO_VOICE ")
            qa.wait("COMBO_RESTART ", lambda event: event["route"] == row)
            press("a")
            attempt = qa.wait("COMBO_TRY ", lambda event: event["route"] == row)
            press("z")
            press("start")
            tests.append(
                dict(
                    name="combo-transport", forward=forward, back=back, voice=voice, attempt=attempt
                )
            )
        elif option or row == EYEDOL_KILLER:
            press("a")
            attempt = qa.wait("COMBO_TRY ", lambda event: event["route"] == row)
            assert attempt["stage"] == watch["stage"] and not attempt["setup"], attempt
            press("start")
            name = {CINDER_KILLER: "cinder-killer-try", TJ_KILLER: "tj-killer-try"}.get(
                row, "killer-try"
            )
            tests.append(dict(name=name, attempt=attempt))
        else:
            press("b")
        # The Combo Challenges list opens over the challenge, on its fighter, until the
        # player returns to Practice.
        browse = qa.wait("COMBO_BROWSE ", lambda event: event["route"] == row)
        assert browse["stage"] == watch["stage"], (watch, browse)
        menu(CATALOG, fighter)
        print(f"Combo Challenge {row + 1}: {hits} hits", flush=True)

    for fighter, hits in enumerate(TARGETS):
        if fighter:
            press("down")
            menu(CATALOG, fighter)
        if fighter_only is not None and fighter != fighter_only:
            continue
        press("a")
        menu(FIGHTER, 0)
        watch_route(fighter, EYEDOL_KILLER if fighter == EYEDOL else fighter, hits, 0)
        if fighter in KILLER_ROUTES:
            press("a")
            menu(FIGHTER, 0)
            press("down")
            menu(FIGHTER, 1)
            route, killer_hits = KILLER_ROUTES[fighter]
            watch_route(fighter, route, killer_hits, 1)
        if fighter_only is not None:
            break

    def return_to_practice(button):
        start = len(qa.lines)
        press(button)
        back = qa.wait("COMBO_BACK ")
        assert not any(line.startswith("LOAD_BADGE ") for line in qa.lines[start:])
        return back

    restored = return_to_practice("b")
    assert restored["stage"] == practice["stage"], restored
    menu(PAUSE, 7)
    tests.append(dict(name="combo-back-to-practice", restored=restored))

    press("a")
    menu(CATALOG, 0)
    press("a")
    menu(FIGHTER, 0)
    start_challenge(0)
    press("a")
    qa.wait("COMBO_TRY ", lambda event: event["route"] == 0)
    press("start")
    menu(CATALOG, 0)
    press("up")
    menu(CATALOG, len(TARGETS))
    resumed = return_to_practice("a")
    assert resumed == restored, (resumed, restored)
    menu(0, 0)
    qa.wait(
        "KI_PERF ",
        lambda event: event["stage"] == resumed["stage"] and event["tick"] > resumed["tick"],
    )
    press("start")
    paused = menu(PAUSE, 0)
    assert paused["game_tick"] > resumed["tick"], (paused, resumed)
    tests.append(dict(name="combo-resume-practice", restored=resumed, paused=paused))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path, help="New receipt directory")
    focus = parser.add_mutually_exclusive_group()
    focus.add_argument(
        "--cinder-only",
        dest="fighter",
        action="store_const",
        const=CINDER,
        help="Focus replay checks on Cinder",
    )
    focus.add_argument(
        "--tj-only",
        dest="fighter",
        action="store_const",
        const=TJ,
        help="Focus replay checks on TJ Combo",
    )
    args = parser.parse_args()
    rom = args.rom.resolve(strict=True)
    sha = hashlib.sha256(rom.read_bytes()).hexdigest()
    args.output.mkdir(parents=True)
    report = dict(
        passed=False, Ares_only=True, physical_hardware=False, rom=str(rom), sha256=sha, tests=[]
    )
    with TemporaryDirectory() as saves:
        os.environ["ARES_SAVE_DIR"] = saves
        qa = Ares(str(rom), f"combo-challenges-{uuid4().hex[:8]}")
        try:
            report["log"] = str(qa.log_path)
            play(qa, report["tests"], args.fighter)
            assert hashlib.sha256(rom.read_bytes()).hexdigest() == sha, "ROM changed during test"
            report["passed"] = True
        finally:
            qa.close()
            (args.output / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
