#!/usr/bin/env python3
"""Exercise the native KI1 command selector with generated input histories.

The default run must match tests/fixtures/command-matrix.json exactly. It lists
every command slot that held input alone does not dispatch. After confirming
that a change is intended, refresh it with --write-expected.
"""

import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import subprocess

from audit_cinematic_coverage import FIGHTERS, ROOT, command_inventory, initializer, numbers, rows
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from core_paths import core_path

STANCES = ("standing", "crouching", "airborne")
OUTCOMES = (
    "held_history_dispatch",
    "synthetic_dispatch",
    "recognized_candidate",
    "no_witness",
    "null_slot",
)
CASE_FIELDS = ("fighter", "stance", "group", "slot", "seat", "facing", "program")
SEAT_FACINGS = {(seat, facing) for seat in (1, 2) for facing in (-1, 1)}
EXPECTED = ROOT / "tests/fixtures/command-matrix.json"
CONTROLLER_OUTCOMES = (
    "pre_entry_error",
    "no_action",
    "other_action",
    "post_entry_error",
    "still_active",
    "exited",
)
STATEFUL_PREDICATES = {
    0xE2: "combo_hits",
    0xE3: "last_landed_action",
    0xE5: "resource_count",
    0xE6: "last_selected_action",
    0xE8: "opponent_combo_hits",
}


def read_controller(fields, fighter):
    (
        trigger,
        selected,
        ticks,
        entered,
        exited,
        finisher_type,
        ultra_mode,
        result_owner,
        quality,
        p1_error,
        p2_error,
        effects_errors,
        distance,
        danger,
        rejected_tick,
        without_edge,
        opponent,
        depleted,
        posture,
        airborne,
        crouching,
        opener,
        opener_wait,
        opener_jump_delay,
        opener_rival_jump,
        last_landed,
        last_selected,
        combo_hits,
        starting_life,
        opponent_opened,
        opponent_combo_hits,
        breaker_tick,
        resource_count,
        prehold_ticks,
        initial_resources,
        initial_last_landed,
        combo_hits_seed,
        combo_ticks_seed,
        combo_flags_seed,
        combo_held_seed,
        encoded,
    ) = fields
    words = [int(encoded[i : i + 3], 16) for i in range(0, len(encoded), 3)]
    held, opponent_held = words[::2], words[1::2]
    combo_seed = tuple(
        map(int, (combo_hits_seed, combo_ticks_seed, combo_flags_seed, combo_held_seed))
    )
    if (
        len(encoded) % 6
        or not len(held) <= int(trigger) <= 256
        or int(trigger) == 0
        or not held
        and quality != "0"
        or any(word >= 1024 for word in words)
        or not 0 <= int(initial_resources) <= 5
        or not 0 <= int(initial_last_landed) <= 255
        or not (
            combo_seed == (0, 0, 0, 0)
            or 0 < combo_seed[0] <= 255
            and 0 < combo_seed[1] <= 260
            and 0 <= combo_seed[2] <= 7
            and 0 <= combo_seed[3] <= 1023
        )
    ):
        raise ValueError(f"Invalid controller history for {fighter}")
    return {
        "outcome": "also_started_without_edge"
        if without_edge == "1"
        else CONTROLLER_OUTCOMES[int(quality)],
        "trigger_tick": int(trigger) + int(depleted),
        "neutral_setup_ticks": int(depleted),
        "action_at_trigger": None if selected == "256" else int(selected),
        "ticks": int(ticks),
        "entered": entered == "1",
        "exited": exited == "1",
        "finisher_type": int(finisher_type),
        "ultra_mode": int(ultra_mode),
        "result_owner": int(result_owner),
        "p1_error": "0x" + p1_error,
        "p2_error": "0x" + p2_error,
        "effects_errors": int(effects_errors),
        "rejected_tick": rejected_tick == "1",
        "opponent_airborne_before_trigger": airborne == "1",
        "opponent_crouching_before_trigger": crouching == "1",
        "opener_action": None if opener == "256" else int(opener),
        "opponent_opened": opponent_opened == "1",
        "opener_neutral_ticks": int(opener_wait),
        "opener_jump_delay_ticks": int(opener_jump_delay),
        "opener_rival_jump_tick": int(opener_rival_jump),
        "last_landed_action_before_trigger": int(last_landed),
        "last_selected_action_before_trigger": int(last_selected),
        "combo_hits_before_trigger": int(combo_hits),
        "opponent_combo_hits_before_trigger": int(opponent_combo_hits),
        "breaker_tick": int(breaker_tick),
        "resource_count_before_trigger": int(resource_count),
        "release_prehold_ticks": int(prehold_ticks),
        "setup": {
            "opponent": FIGHTERS[int(opponent)],
            "stage": "Castle",
            "distance_q8": int(distance),
            "opponent_danger": danger == "1",
            "opponent_depleted": depleted == "1",
            "opponent_life_q8": int(starting_life),
            "initial_resources": int(initial_resources),
            "initial_last_landed": int(initial_last_landed),
            "initial_combo": combo_seed if combo_seed[0] else None,
            "opponent_input": ("neutral", "crouch", "jump")[int(posture)],
        },
        "held": held,
        "opponent_held": opponent_held,
    }


def read_results(stdout, inventory):
    actions = {}
    expected = Counter()
    for (fighter, action), commands in inventory.items():
        for command in commands:
            key = fighter, command["stance"], command["program"]
            if actions.setdefault(key, action) != action:
                raise ValueError(f"Ambiguous action for command {key}")
            expected[key] += 4

    results = []
    seen = {}
    observed = Counter()
    for f, s, group, slot, seat, facing, program, outcome, *controls in csv.reader(
        stdout.splitlines()
    ):
        fighter, stance = FIGHTERS[int(f)], STANCES[int(s)]
        player, direction = int(seat) + 1, int(facing)
        address = hex(int(program, 16))
        key = fighter, stance, address
        if (
            outcome not in OUTCOMES
            or (player, direction) not in SEAT_FACINGS
            or (address == "0x0") != (outcome == "null_slot")
        ):
            raise ValueError(f"Invalid command result for {key}")
        placements = seen.setdefault((fighter, stance, int(group), int(slot), address), set())
        if (player, direction) in placements:
            raise ValueError(f"Duplicate command result for {key}")
        placements.add((player, direction))
        if outcome != "null_slot":
            observed[key] += 1
        result = {
            "fighter": fighter,
            "stance": stance,
            "group": int(group),
            "slot": int(slot),
            "seat": player,
            "facing": direction,
            "program": address,
            "action": actions.get(key),
            "outcome": outcome,
        }
        if controls:
            controller = read_controller(controls, fighter)
            if (
                outcome != "held_history_dispatch"
                or controller["exited"]
                and not controller["entered"]
                or controller["entered"]
                and controller["action_at_trigger"] != actions[key]
            ):
                raise ValueError(f"Inconsistent controller result for {key}")
            result["controller"] = controller
        results.append(result)
    if observed != expected or any(placements != SEAT_FACINGS for placements in seen.values()):
        raise ValueError(
            "Command results do not cover the recovered inventory in both seats and facings"
        )
    return results


def case_key(row):
    return tuple(row[field] for field in CASE_FIELDS)


def controller_exit_regressions(previous, exits):
    regressions = []
    for row in previous:
        old = row.get("controller", {})
        if old.get("outcome") != "exited":
            continue
        new = exits.get(case_key(row))
        if (
            new is None
            or any(
                old[field] and old[field] != new[field]
                for field in ("finisher_type", "ultra_mode", "result_owner")
            )
            or old.get("breaker_tick")
            and not new.get("breaker_tick")
        ):
            regressions.append(row)
    return regressions


def unverified_prerequisites(header, inventory, unverified):
    data = numbers(initializer(header, "cmd_bytes"))
    conditions = {}
    for address, offset, length in rows(header, "cmd_programs"):
        if address:
            conditions[hex(address)] = [
                {"condition": STATEFUL_PREDICATES[opcode], "operands": [a, b]}
                for opcode, a, b in zip(
                    data[offset : offset + length - 3 : 3],
                    data[offset + 1 : offset + length - 3 : 3],
                    data[offset + 2 : offset + length - 3 : 3],
                    strict=True,
                )
                if opcode in STATEFUL_PREDICATES
            ]
    missing = []
    for fighter, action in sorted(unverified):
        programs = sorted({command["program"] for command in inventory[fighter, action]})
        missing.append(
            {
                "fighter": fighter,
                "action": action,
                "all_commands_need_state": all(conditions[program] for program in programs),
                "commands": [
                    {"program": program, "prerequisites": conditions[program]}
                    for program in programs
                ],
            }
        )
    return missing


def expected_results(results):
    return {
        "held_history_dispatch": sum(row["outcome"] == "held_history_dispatch" for row in results),
        "exceptions": sorted(
            " ".join(map(str, (*case_key(row), row["outcome"])))
            for row in results
            if row["outcome"] != "held_history_dispatch"
        ),
    }


def compare_expected(path, results):
    expected, current = json.loads(path.read_text()), expected_results(results)
    old, new = set(expected["exceptions"]), set(current["exceptions"])
    mismatches = [f"expected: {row}" for row in sorted(old - new)]
    mismatches += [f"got: {row}" for row in sorted(new - old)]
    count = "held_history_dispatch"
    if expected[count] != current[count]:
        mismatches.append(f"{count}: expected {expected[count]}, got {current[count]}")
    return mismatches


def write_openers(sources, output, matchup):
    selected = {}
    for source_rank, source in enumerate(sources):
        for row in json.loads(source.read_text())["results"]:
            replay = row.get("controller", {})
            if replay.get("outcome") != "exited":
                continue
            held, other = replay["held"], replay.get("opponent_held", ())
            setup = replay["setup"]
            if (
                setup.get("initial_resources")
                or setup.get("initial_last_landed")
                or setup.get("initial_combo")
                or (any(other) and setup["opponent"] != matchup)
            ):
                continue
            interactive = bool(any(other))
            if not interactive:
                other = ()
            danger, depleted = setup["opponent_danger"], setup["opponent_depleted"]
            life = setup.get("opponent_life_q8", 0)
            if replay["neutral_setup_ticks"] != int(depleted):
                continue
            if (
                not 0 < len(held) <= 128
                or (interactive and len(other) != len(held))
                or any(not 0 <= word < 1024 for word in (*held, *other))
            ):
                continue
            key = (
                FIGHTERS.index(row["fighter"]),
                row["seat"] - 1,
                int(row["facing"] < 0),
                row["action"],
            )
            priority = interactive, source_rank, bool(danger or life), len(held)
            flags = int(interactive) | (2 if source_rank else 0)
            fixture = setup["distance_q8"], int(danger), int(depleted), life, flags
            if key not in selected or priority < selected[key][0]:
                selected[key] = priority, fixture, held, other
    if not selected:
        raise ValueError(f"No eligible opener histories in {sources}")
    output.write_text(
        "".join(
            " ".join(map(str, (*key, len(held), *fixture, *held, *other))) + "\n"
            for key, (_, fixture, held, other) in sorted(selected.items())
        )
    )
    return len(selected)


def merge_controller_reports(paths, output, header, inventory):
    opponents, seeded_opponents = {}, {}
    witnesses, seeded_witnesses = {}, {}
    finishes, breakers = set(), set()
    for path in paths:
        report = json.loads(path.read_text())
        fixture = report.get("controller_fixture") or {}
        opponent = fixture.get("opponent")
        seeds_resources = report.get("controller_seed_resources", False)
        seeds_contact = report.get("controller_seed_contact", False)
        seeds_combo = report.get("controller_seed_combo", False)
        seeded = seeds_resources or seeds_contact or seeds_combo
        by_opponent = seeded_opponents if seeded else opponents
        fixture_key = f"{opponent} (combo)" if seeds_combo else opponent
        if opponent not in FIGHTERS or fixture_key in by_opponent:
            raise ValueError(f"Expected a distinct, named opponent for this setup in {path}")
        if report["regressions"] or report["controller_regressions"]:
            raise ValueError(f"Controller regressions in {path}")
        exits = set()
        seeded_exits = set()
        observed = set()
        for row in report["results"]:
            key = row["fighter"], row["action"]
            if row["action"] is not None:
                observed.add(key)
            controller = row.get("controller")
            if not controller or controller["outcome"] != "exited":
                continue
            initial_resources = controller["setup"].get("initial_resources", 0)
            initial_last_landed = controller["setup"].get("initial_last_landed", 0)
            initial_combo = controller["setup"].get("initial_combo")
            if (
                key not in inventory
                or row["outcome"] != "held_history_dispatch"
                or controller["setup"]["opponent"] != opponent
                or not (controller["entered"] and controller["exited"])
                or controller["action_at_trigger"] != row["action"]
                or controller["effects_errors"]
                or controller["rejected_tick"]
                or not 0 <= initial_resources <= 5
                or (initial_resources and not seeds_resources)
                or not 0 <= initial_last_landed <= 255
                or (initial_last_landed and not seeds_contact)
                or (initial_combo and (not seeds_combo or opponent != "Sabrewulf"))
                or int(controller["p1_error"], 16)
                or int(controller["p2_error"], 16)
            ):
                raise ValueError(f"Invalid controller exit for {key} in {path}")
            exits.add(key)
            if seeded:
                if initial_resources or initial_last_landed or initial_combo:
                    seeded_exits.add(key)
                    priority = (
                        not initial_combo,
                        row["seat"] == 1 and row["facing"] == 1,
                        -controller["trigger_tick"],
                    )
                    if key not in seeded_witnesses or priority > seeded_witnesses[key][0]:
                        seeded_witnesses[key] = priority, row
                continue
            finished = controller["result_owner"] == 10 - row["seat"] and bool(
                controller["finisher_type"] or controller["ultra_mode"] == 2
            )
            broke = (
                controller["opponent_opened"]
                and controller["breaker_tick"] >= controller["trigger_tick"]
            )
            if finished:
                finishes.add(key)
            if broke:
                breakers.add(key)
            # Preserve the strongest event evidence, then prefer the standard
            # player-one orientation used by the rendered replay fixture.
            priority = finished, broke, row["seat"] == 1 and row["facing"] == 1
            if key not in witnesses or priority > witnesses[key][0]:
                witnesses[key] = priority, row
        if observed != inventory.keys() or len(exits) != report["controller_actions_exited"]:
            raise ValueError(f"Controller inventory mismatch in {path}")
        by_opponent[fixture_key] = {
            "report": str(path.resolve()),
            "verified_actions": len(seeded_exits if seeded else exits),
        }

    missing_opponents = sorted(set(FIGHTERS) - opponents.keys())
    unverified = inventory.keys() - witnesses.keys()
    seeded_only = unverified.intersection(seeded_witnesses)
    all_witnesses = seeded_witnesses | witnesses
    contact_only = {
        key
        for key in seeded_only
        if seeded_witnesses[key][1]["controller"]["setup"].get("initial_last_landed")
    }
    combo_only = {
        key
        for key in seeded_only
        if seeded_witnesses[key][1]["controller"]["setup"].get("initial_combo")
    }
    merged = output / "command-roster-coverage.json"
    merged.write_text(
        json.dumps(
            {
                "opponents": opponents,
                "missing_opponents": missing_opponents,
                "controller_actions_exited": len(witnesses),
                "controller_finishing_handoffs": sorted(finishes),
                "controller_breakers": sorted(breakers),
                "controller_actions_unverified": sorted(unverified),
                "seeded_opponents": seeded_opponents,
                "controller_actions_seeded_only": sorted(seeded_only),
                "controller_actions_seeded_contact": sorted(contact_only),
                "controller_actions_seeded_combo": sorted(combo_only),
                "controller_actions_unexercised": sorted(unverified - seeded_only),
                "controller_unverified_prerequisites": unverified_prerequisites(
                    header, inventory, unverified
                ),
                "results": [all_witnesses[key][1] for key in sorted(all_witnesses)],
            },
            indent=2,
        )
        + "\n"
    )
    print(f"{len(witnesses)}/{len(inventory)} actions exited across {len(opponents)} opponents")
    print(f"{len(finishes)} finishing actions and {len(breakers)} breakers verified")
    if seeded_opponents:
        print(
            f"{len(seeded_only)} additional actions exited from explicit fixture state"
            f" ({len(contact_only)} with a preloaded last landed action, {len(combo_only)} with preloaded hitstun)"
        )
    print(merged)
    return bool(unverified or missing_opponents)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument(
        "--baseline", type=Path, help="Reject loss of previously confirmed dispatches and exits"
    )
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Require held-history dispatch at every populated slot",
    )
    parser.add_argument(
        "--controller",
        action="store_true",
        help="Step the game core with button histories from a prepared Castle matchup",
    )
    parser.add_argument(
        "--opponent", choices=FIGHTERS, help="Use this opponent in the game-core replays"
    )
    parser.add_argument(
        "--depleted",
        action="store_true",
        help="Start applicable fights with the opponent's last bar empty and let the core enter danger",
    )
    parser.add_argument(
        "--spacing-matrix",
        action="store_true",
        help="Retry unwitnessed exits at several distances and against crouch and jump inputs",
    )
    parser.add_argument(
        "--opener-report",
        type=Path,
        help="Use verified controller histories as candidate preceding attacks",
    )
    parser.add_argument(
        "--extra-opener-report",
        type=Path,
        action="append",
        default=[],
        help="Supply additional known controller histories when the main report lacks an opener",
    )
    parser.add_argument(
        "--combo-windows",
        action="store_true",
        help="Search periods of actual combo hitstun using the verified openers",
    )
    parser.add_argument(
        "--seed-resources",
        action="store_true",
        help="Initialize the resource count in controller fixtures for resource-gated commands",
    )
    parser.add_argument(
        "--seed-contact",
        action="store_true",
        help="Initialize the last landed action in controller fixtures for contact-gated commands",
    )
    parser.add_argument(
        "--seed-combo",
        action="store_true",
        help="Initialize a Sabrewulf hit reaction for combo-gated commands",
    )
    parser.add_argument("--effects", type=Path, default=ROOT / "assets/generated/hit-effects.bin")
    parser.add_argument(
        "--merge-controller-reports",
        nargs="+",
        type=Path,
        help="Combine named-opponent sweep reports into replayable action coverage",
    )
    parser.add_argument(
        "--write-expected",
        action="store_true",
        help="Replace the expected results after an intended behavior change",
    )
    args = parser.parse_args()
    if args.write_expected and (args.controller or args.merge_controller_reports):
        parser.error("--write-expected requires the default run")
    if args.merge_controller_reports and (
        args.controller
        or args.opponent
        or args.depleted
        or args.spacing_matrix
        or args.opener_report
        or args.extra_opener_report
        or args.combo_windows
        or args.baseline
        or args.seed_resources
        or args.seed_contact
        or args.seed_combo
    ):
        parser.error("Report merging takes existing reports and does not run controller trials")
    if not args.controller and (
        args.opponent
        or args.depleted
        or args.spacing_matrix
        or args.opener_report
        or args.seed_resources
        or args.seed_contact
        or args.seed_combo
    ):
        parser.error("Replay setup options require --controller")
    if (args.combo_windows or args.extra_opener_report) and not args.opener_report:
        parser.error("--combo-windows and --extra-opener-report require --opener-report")
    if args.seed_combo and args.opponent != "Sabrewulf":
        parser.error("The recorded combo reaction fixture requires --opponent Sabrewulf")
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    header = (ROOT / "build/generated/command_data.h").read_text()
    inventory = command_inventory(header)
    if args.merge_controller_reports:
        incomplete = merge_controller_reports(
            args.merge_controller_reports, output, header, inventory
        )
        return int(args.strict and incomplete)
    fixture = {"opponent": args.opponent, "depleted": args.depleted}
    runner = output / "command-coverage"
    sources = ("game", "simulation", "combat", "animation", "effects")
    subprocess.run(
        [
            "cc",
            "-std=c11",
            "-O2",
            "-ffp-contract=off",
            "-I",
            str(ROOT),
            str(ROOT / "tests/core/command_coverage.c"),
            *[str(core_path(ROOT, name + ".c")) for name in sources],
            "-lm",
            "-o",
            str(runner),
        ],
        check=True,
    )
    command = [str(runner)]
    opener_count = 0
    if args.controller:
        opponent = FIGHTERS.index(args.opponent) if args.opponent else len(FIGHTERS)
        command.extend(
            [
                str(args.effects.resolve()),
                str(opponent),
                str(int(args.depleted)),
                str(int(args.spacing_matrix)),
            ]
        )
        if args.opener_report:
            opener_path = output / "opener-inputs.txt"
            opener_count = write_openers(
                [args.opener_report, *args.extra_opener_report], opener_path, args.opponent
            )
            command.append(str(opener_path))
            if args.combo_windows:
                command.append("1")
        if args.seed_resources:
            command.append("--seed-resources")
        if args.seed_contact:
            command.append("--seed-contact")
        if args.seed_combo:
            command.append("--seed-combo")
    stdout = subprocess.run(command, capture_output=True, text=True, check=True).stdout
    results = read_results(stdout, inventory)
    confirmed = {case_key(row) for row in results if row["outcome"] == "held_history_dispatch"}
    controls = [row for row in results if "controller" in row]
    exits = {
        case_key(row): row["controller"]
        for row in controls
        if row["controller"]["outcome"] == "exited"
    }
    regressions = []
    controller_regressions = []
    if args.baseline:
        baseline = json.loads(args.baseline.read_text())
        if (
            args.controller
            and baseline.get("controller_fixture") is not None
            and (
                baseline["controller_fixture"] != fixture
                or baseline.get("controller_seed_resources", False) != args.seed_resources
                or baseline.get("controller_seed_contact", False) != args.seed_contact
                or baseline.get("controller_seed_combo", False) != args.seed_combo
            )
        ):
            parser.error("Controller baseline uses a different fixture")
        previous = baseline["results"]
        regressions = [
            row
            for row in previous
            if row["outcome"] == "held_history_dispatch" and case_key(row) not in confirmed
        ]
        if args.controller:
            controller_regressions = controller_exit_regressions(previous, exits)
    mismatches = []
    if args.write_expected:
        EXPECTED.write_text(json.dumps(expected_results(results), indent=2) + "\n")
    elif not args.controller:
        mismatches = compare_expected(EXPECTED, results)
    counts = Counter(row["outcome"] for row in results)
    control_counts = Counter(row["controller"]["outcome"] for row in controls)
    if args.controller and len(controls) != len(confirmed):
        raise ValueError(
            "Game-core replay did not account for all generated held-history dispatches"
        )
    report = output / "command-coverage.json"
    actions = {(row["fighter"], row["action"]) for row in results if row["action"] is not None}
    verified_actions = {
        (row["fighter"], row["action"]) for row in controls if case_key(row) in exits
    }
    unverified = actions - verified_actions if args.controller else set()
    finishes = {
        (row["fighter"], row["action"])
        for row in controls
        if case_key(row) in exits
        and row["controller"]["result_owner"] == (10 - row["seat"])
        and (row["controller"]["finisher_type"] or row["controller"]["ultra_mode"] == 2)
    }
    breakers = {
        (row["fighter"], row["action"])
        for row in controls
        if case_key(row) in exits
        and row["controller"]["opponent_opened"]
        and row["controller"]["breaker_tick"] >= row["controller"]["trigger_tick"]
    }
    report.write_text(
        json.dumps(
            {
                "counts": counts,
                "controller_counts": control_counts,
                "controller_fixture": fixture if args.controller else None,
                "controller_spacing_matrix": args.spacing_matrix,
                "controller_opener_count": opener_count,
                "controller_combo_windows": args.combo_windows,
                "controller_seed_resources": args.seed_resources,
                "controller_seed_contact": args.seed_contact,
                "controller_seed_combo": args.seed_combo,
                "controller_actions_exited": len(verified_actions),
                "controller_finishing_handoffs": sorted(finishes),
                "controller_breakers": sorted(breakers),
                "controller_actions_unverified": sorted(unverified),
                "controller_unverified_prerequisites": unverified_prerequisites(
                    header, inventory, unverified
                )
                if args.controller
                else [],
                "regressions": regressions,
                "controller_regressions": controller_regressions,
                "mismatches": mismatches,
                "results": results,
            },
            indent=2,
        )
        + "\n"
    )
    print(", ".join(f"{counts[outcome]} {outcome}" for outcome in OUTCOMES))
    if args.baseline:
        print(
            f"{len(regressions)} selector and {len(controller_regressions)} controller regressions against baseline"
        )
    if args.controller:
        print(f"Game-core controller replays {dict(control_counts)}")
        print(
            f"{len(verified_actions)}/{len(actions)} actions entered from a controller edge and exited"
        )
        print(f"{len(finishes)} finishing actions exited and reached the winner's result handoff")
        if breakers:
            print(f"{len(breakers)} actions produced a breaker after the opponent's opener")
    print(report)
    if mismatches:
        print(f"{len(mismatches)} differences from {EXPECTED.relative_to(ROOT)}")
        print("\n".join(mismatches[:20]))
    elif not args.controller and not args.write_expected:
        print("All command slots match the expected results")
    incomplete = len(confirmed) + counts["null_slot"] != len(results)
    incomplete |= args.controller and len(verified_actions) != len(actions)
    return int(
        bool(mismatches or regressions or controller_regressions or (args.strict and incomplete))
    )


if __name__ == "__main__":
    raise SystemExit(main())
