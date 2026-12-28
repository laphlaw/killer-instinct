#!/usr/bin/env python3
"""Check both controllers, guarding and charge specials on an explicit N64 ROM."""

import argparse
import hashlib
import json
from pathlib import Path
import time
from uuid import uuid4

from ares import Ares, DEFAULT_ARES


# Frames before a state line at which each charge-special attempt is sent.
SPECIAL_LEADS = (11, 14, 17, 20)
GLACIUS, THUNDER, CANYON = 6, 5, 5


def play(qa, report, only_specials):
    def hold(button):
        qa.command(f"input hold {button} 600000")

    def press(button):
        qa.command(f"input press {button} 200")

    def release():
        qa.command("input release all")

    def ui(phase, predicate=lambda row: True):
        return qa.wait(
            "UI_STATE ", lambda row: row["phase"] == phase and predicate(row), timeout=120
        )

    def sample(predicate=lambda row: True):
        row = qa.wait("KI ", predicate, timeout=30)
        assert not any(row[key] for key in ("combat_error1", "combat_error2", "effects_error")), row
        return row

    def before_sample():
        # The retail ROM emits a complete control state every 60 frames.
        # Start short-lived actions just before that sample.
        qa.wait("KI_PERF ", lambda row: row["phase"] == 3 and row["frame"] % 60 == 46, timeout=30)

    def enter_match():
        first_line = len(qa.lines)
        press("p1:start")
        ui(1)
        release()
        hold("p2:start")
        qa.wait("LOCAL_PLAY ", lambda row: row["event"] == 3 and row["connected"] == 3)
        release()
        hold("p1:b")
        ui(1, lambda row: row["confirmed1"] == 1)
        release()
        hold("p2:b")
        qa.wait("UI_AV_START ", timeout=120)
        audio_start = qa.wait("AUDIO ")
        versus = qa.wait("UI_AV_END ")
        audio_end = qa.wait("AUDIO ")
        assert versus["frames"] == 47, versus
        assert audio_end["gaps"] == audio_start["gaps"], (audio_start, audio_end)
        report["tests"].append(dict(name="versus-playback", video=versus, audio_gaps=0))
        selected = qa.wait("VERSUS_RANDOM_STAGE ")
        assert selected["stage"] in {*range(16), 20}, selected
        match = qa.wait("UI_MATCH ", timeout=120)
        release()
        assert (match["stage"], match["cpu_mask"], match["character1"], match["character2"]) == (
            selected["stage"],
            0,
            0,
            1,
        ), match
        fight = qa.wait("KI_PERF ", lambda row: row["phase"] == 3)
        # The Ready phase begins while the logo is still spinning. The
        # selection replacement must stay active until the stage is visible.
        transition = qa.lines[first_line:]
        if any(line.startswith("ALT_MUSIC start credits=0 ") for line in transition):
            handoff = [
                line.split()[0]
                for line in transition
                if line.startswith(("UI_MATCH ", "ALT_MUSIC stop "))
            ]
            assert handoff == ["UI_MATCH", "ALT_MUSIC"], handoff
            report["tests"].append(dict(name="selection-music-handoff"))
        start = sample(lambda row: row["tick"] >= fight["tick"])
        assert start["stage"] == match["stage"] and start["life1"] == start["life2"] == 0x7800, (
            start
        )
        return match, start

    def quit_to_title(practice=False):
        press("p1:start")
        qa.wait("PLAYER_MENU ", lambda row: row["page"] == 1 and row["practice"] == practice)
        press("p1:up")  # The pause menu wraps from Resume to Quit.
        press("p1:a")
        flush = qa.wait("FIGHT_AUDIO_FLUSH ")
        assert flush["ring"] == flush["dma_busy"] == 0 and flush["queued"] <= 1, flush
        assert flush["reused_device"] == 1, flush
        release()
        ui(0, lambda row: row["phase_tick"] >= 20)
        return flush

    def check_practice_quit():
        def menu(page, row=None):
            state = qa.wait(
                "PLAYER_MENU ",
                lambda state: state["practice"]
                and state["page"] == page
                and (row is None or state["row"] == row),
            )
            release()
            release()  # Wait for the first release to be consumed.
            time.sleep(0.25)  # Let the game poll a neutral pad before repeating a button.
            return state

        # Practice is the row below Arcade.
        tick = ui(0)["tick"]
        hold("p1:down")
        moved = ui(0, lambda row: row["tick"] >= tick + 10)
        release()
        ui(0, lambda row: row["tick"] >= moved["tick"] + 10)
        hold("p1:a")
        selected = ui(1)
        release()
        ui(1, lambda row: row["tick"] >= selected["tick"] + 8)

        # The default fighters are Combo and Fulgore. Follow the arcade carousel right.
        for side, route in ((1, (3, THUNDER, GLACIUS)), (2, (10, 0, 3, THUNDER))):
            for character in route:
                hold("p1:right")
                moved = ui(1, lambda row: row[f"character{side}"] == character)
                release()
                ui(1, lambda row: row["tick"] >= moved["tick"] + 8)
            hold("p1:b")
            if side == 1:
                locked = ui(1, lambda row: row["confirmed1"] and not row["confirmed2"])
                release()
                ui(1, lambda row: row["tick"] >= locked["tick"] + 8)
        qa.wait("UI_PHASE ", lambda row: row["old"] == 1 and row["phase"] == 8)
        release()
        practice = qa.wait("PRACTICE_RESET ", timeout=60)
        qa.wait("KI_PERF ", lambda row: row["stage"] == practice["stage"])
        hold("p1:start")
        paused = menu(1, 0)
        hold("p1:up")
        menu(1, 8)  # Quit
        hold("p1:up")
        menu(1, 7)  # Combo Challenges
        hold("p1:up")
        menu(1, 6)  # Options
        hold("p1:a")
        menu(2, 0)
        hold("p1:down")
        menu(2, 1)  # Gameplay
        hold("p1:down")
        menu(2, 2)  # HUD offset
        hold("p1:right")
        changed = qa.wait("CRT_HUD_OFFSET ", lambda row: row["rows"] > 0)
        release()
        hold("p1:left")
        reset = qa.wait("CRT_HUD_OFFSET ", lambda row: row["rows"] == 0)
        release()
        hold("p1:b")
        returned = menu(1, 6)
        assert returned["game_tick"] == paused["game_tick"], (paused, returned)
        report["tests"].append(dict(name="practice-pause-freeze", tick=paused["game_tick"]))
        report["tests"].append(dict(name="practice-crt-hud-offset", changed=changed, reset=reset))
        if practice["stage"] != CANYON:
            hold("p1:up")
            menu(1, 5)  # Stage Select
            hold("p1:a")
            cursor = menu(6)
            for _ in range(16):
                if cursor["stage"] == CANYON:
                    break
                hold("p1:down")
                cursor = menu(6)
            assert cursor["stage"] == CANYON, cursor
            hold("p1:a")
            practice = qa.wait("PRACTICE_RESET ", timeout=60)
            release()
            qa.wait("KI_PERF ", lambda row: row["stage"] == CANYON)
        else:
            hold("p1:b")
            menu(0)

        assert (practice["fighter"], practice["dummy"], practice["stage"]) == (
            GLACIUS,
            THUNDER,
            CANYON,
        ), practice
        press("p1:z")
        reset = qa.wait("PRACTICE_RESET ")
        assert reset["stage"] == CANYON and 0 < reset["camera_distance"] < 100000, reset
        report["tests"].append(dict(name="canyon-practice-reset-camera", reset=reset))
        flush = quit_to_title(practice=True)
        assert flush["discarded"] > 0, flush
        press("p1:start")
        ui(1)
        release()
        report["tests"].append(dict(name="canyon-practice-quit", practice=practice, flush=flush))

    report["ready"] = qa.wait("READY ", timeout=150)
    boot = qa.wait("ARCADE_BOOT ", timeout=120)
    if boot["phase"] != 0:
        hold("p1:start")
    title = ui(0, lambda row: row["phase_tick"] >= 15)
    release()
    ui(0, lambda row: row["tick"] >= title["tick"] + 8)
    report["match"], state = enter_match()

    if not only_specials:
        for player, direction, sign in ((1, "left", -1), (2, "right", 1)):
            other = 3 - player
            before = state
            before_sample()
            hold(f"p{player}:{direction}")
            moved = sample(lambda row: row[f"pad{player}"] == sign and row[f"pad{other}"] == 0)
            release()
            assert (
                moved[f"p{player}x"] != before[f"p{player}x"]
                and moved[f"p{other}x"] == before[f"p{other}x"]
            ), moved
            report["tests"].append(
                dict(name=f"p{player}-port-isolation", before=before, after=moved)
            )
            hold(f"p{player}:down")
            crouch = sample(lambda row: row[f"crouch{player}"] and not row[f"crouch{other}"])
            release()
            sample(lambda row: not row[f"crouch{player}"])
            before_sample()
            press(f"p{player}:up")
            jump = sample(lambda row: row[f"airborne{player}"] and not row[f"airborne{other}"])
            release()
            state = sample(lambda row: row["tick"] > jump["tick"] and not row[f"airborne{player}"])
            report["tests"].append(
                dict(name=f"p{player}-crouch-jump-land", crouch=crouch, jump=jump, land=state)
            )

        hold("p1:right")
        near = sample(lambda row: abs(row["p2x"] - row["p1x"]) <= 68 * 256)
        release()
        before_sample()
        hold("p2:right")
        press("p1:c-down")
        guard = sample(lambda row: row["guard2"] and row["active1"])
        release()
        report["tests"].append(dict(name="p2-standing-back-guard", before=near, guard=guard))

    for player, back, forward, attack, action in (
        (1, "left", "right", "b", 55),
        (2, "right", "left", "c-right", 76),
    ):
        # A state line every 60 frames can miss a special that starts a little late.
        # Retry only when the next line proves it came out, giving the inputs more
        # time before the line on each attempt. Passing still needs one seen active.
        for attempt, lead in enumerate(SPECIAL_LEADS, 1):
            hold(f"p{player}:{back}")
            charge = sample(lambda row: row[f"pad{player}"] != 0)
            charged = sample(lambda row: row["tick"] >= charge["tick"] + 90)
            qa.wait(
                "KI_PERF ",
                lambda row: row["tick"] >= charged["tick"] and row["frame"] % 60 == 60 - lead,
                timeout=30,
            )
            release()
            hold(f"p{player}:{forward}")
            press(f"p{player}:{attack}")
            states = []
            while len(states) < 2:
                states.append(sample())
                if states[-1][f"action{player}"] == action and states[-1][f"active{player}"]:
                    break
            release()
            special = states[-1]
            assert special[f"action{player}"] == action, (
                f"p{player} special {action} did not come out on attempt {attempt}: {states}"
            )
            if special[f"active{player}"]:
                break
            sample(
                lambda row: row[f"pad{player}"] == 0
                and not row["active1"]
                and not row["active2"]
                and not row["reaction1"]
                and not row["reaction2"]
            )
        else:
            raise AssertionError(
                f"p{player} special {action} never seen active in {attempt} attempts: {states}"
            )
        report["tests"].append(
            dict(name=f"p{player}-charge-special-{action}", state=special, attempts=attempt)
        )

    settled = sample(lambda row: not row["active1"] and not row["active2"])
    assert settled["defeated1"] == settled["defeated2"] == 0, settled
    flush = quit_to_title()
    _, reset = enter_match()
    assert reset["bar1"] == reset["bar2"] == reset["reaction1"] == reset["reaction2"] == 0, reset
    report["tests"].append(dict(name="final-clean-reset", state=reset, flush=flush))
    if not only_specials:
        quit_to_title()
        check_practice_quit()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True, help="Exact ROM built for this check")
    parser.add_argument("--output", type=Path, required=True, help="New directory for the receipt")
    parser.add_argument(
        "--ares",
        type=Path,
        default=DEFAULT_ARES,
        help="Patched Ares executable with per-controller input support",
    )
    parser.add_argument("--only-specials", action="store_true")
    args = parser.parse_args()
    rom = args.rom.resolve()
    if not rom.is_file():
        parser.error(f"ROM does not exist: {rom}")
    if not args.ares.is_file():
        parser.error(f"Ares executable does not exist: {args.ares}")
    sha = hashlib.sha256(rom.read_bytes()).hexdigest()
    args.output.mkdir(parents=True, exist_ok=False)
    qa = Ares(str(rom), f"current-controls-{sha[:8]}-{uuid4().hex[:8]}", executable=args.ares)
    report = dict(
        passed=False,
        Ares_only=True,
        physical_hardware=False,
        rom=str(rom),
        sha256=sha,
        log=str(qa.log_path),
        tests=[],
    )
    try:
        play(qa, report, args.only_specials)
        assert hashlib.sha256(rom.read_bytes()).hexdigest() == sha, "ROM changed during the test"
        report["passed"] = True
    finally:
        qa.close()
        (args.output / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
