"""Build, capture, and summarize the N64 No Mercy scanout replay."""

import argparse
import itertools
import json
import shutil
import subprocess
import sys
import tempfile
from bisect import bisect_left
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "tools"))

import explore_fight_performance as explorer  # noqa: E402
from ares import Ares  # noqa: E402

SCENES = HERE / "no-mercy-scenes.json"
HOOK_PATCH = HERE / "no-mercy-hooks.patch"
FATAL_MARKERS = ("ASSERTION FAILED", "CPU EXCEPTION", "RDPQ VALIDATION ERROR", "EXPLORE_CPU_STOP")


def prepare_hooks(destination, timings, scene_path):
    shutil.copytree(explorer.HOOKS, destination)
    with HOOK_PATCH.open() as patch:
        subprocess.run(["patch", "-p1"], cwd=destination, stdin=patch, check=True)
    scenes = json.loads(scene_path.read_text())["scenes"]
    actions = ", ".join(str(scene["action"]) for scene in scenes)
    (destination / "finisher-actions.h").write_text(
        "#pragma once\n"
        f"#define KI_NO_MERCY_TIMINGS {int(timings)}\n"
        f"static const unsigned finisher_expected_action[] = {{{actions}}};\n"
    )


def build(args):
    output = args.output.resolve()
    if output.exists():
        raise ValueError(f"Output already exists: {output}")
    hooks = output.with_name(output.name + "-hooks")
    prepare_hooks(hooks, args.timings, args.scenes)
    explorer.HOOKS = hooks
    sys.argv[1:] = [
        "build",
        "--parent",
        str(args.parent.resolve()),
        "--output",
        str(output),
        "--scenes",
        str(args.scenes),
        "--scanout",
    ]
    explorer.main()


def check(condition, message):
    if not condition:
        raise ValueError(message)


def checked_plan(output):
    plan = json.loads((output / "plan.json").read_text())
    rom = output / "Killer-Instinct.z64"
    check(explorer.sha(rom) == plan["sha256"], f"ROM does not match {output / 'plan.json'}")
    return plan, rom


def capture(args):
    output = args.output.resolve()
    plan, rom = checked_plan(output)
    log = output / "scanout.log"
    check(not log.exists(), f"Capture already exists: {log}")
    # Each replay starts from a fresh save and has its own QA process logs.
    with tempfile.TemporaryDirectory(prefix="no-mercy-saves-", dir=output) as saves:
        ares = Ares(
            rom,
            f"no-mercy-{plan['sha256'][:8]}-{Path(saves).name.rsplit('-', 1)[-1]}",
            extra_args=("--setting", f"Paths/Saves={saves}/"),
            executable=args.ares,
        )
        try:
            ares.wait("EXPLORE_DONE ", timeout=args.timeout)
        finally:
            ares.close()
            shutil.copyfile(ares.log_path, log)
    checked_plan(output)


def summary_row(index, scene, capture, end, frog):
    window = capture["FINISHER_WINDOW"]
    case = capture["EXPLORE_CASE"]
    events = capture["EXPLORE_SCENE"]
    name = scene["name"]
    check(
        all(item["case"] == index for item in (window, case, events, end)),
        f"Out-of-order capture for {name}",
    )
    check(
        all(case[key] == scene[key] for key in ("p1", "p2", "stage")),
        f"Unexpected fighters or arena for {name}",
    )
    check(
        not case["failed"]
        and window["type"]
        and events["finisher"]
        and events["result"]
        and 0 < window["entry"] < window["result"] <= case["tick"],
        f"Missing finisher or result for {name}",
    )
    if scene.get("display_name") == "Humiliation":
        check(window["type"] == 5, f"Expected Humiliation for {name}")
    if "ultimate_announcement" in scene:
        check(
            window["combo"] >= 3 and window["ultimate"] in (0, scene["ultimate_announcement"]),
            f"Incorrect combo or announcement for {name}",
        )
    scanout = explorer.summarize_scanout(capture["EXPLORE_SCANOUT"])
    ticks = scanout["ticks"]
    first_tick = window["entry"]
    if name == "orchid-81":
        # The stomp shares Orchid 97's frog opener. Time it from that input.
        check(
            frog is not None
            and all(
                scene[key] == frog[key]
                for key in ("stage", "p1", "p2", "distance_q8", "danger", "depleted", "life_q8")
            )
            and scene["pads"][: len(frog["pads"])] == frog["pads"],
            "Frog Stomp and Frog transformation use different opening setups",
        )
        first_tick = sum(row[0] for row in frog["pads"])
        check(
            events["finisher"] == case["tick"] - first_tick + 1
            and events["result"] == case["tick"] - window["result"] + 1,
            f"Unexpected opening or result tick for {name}",
        )
    start, stop = bisect_left(ticks, first_tick), bisect_left(ticks, window["result"])
    check(0 < start < stop <= len(ticks) and stop - start >= 2, f"Empty VI window for {name}")
    displayed = ticks[start:stop]
    changes = sum(a != b for a, b in itertools.pairwise(displayed))
    period = scanout["elapsed_us"] / (len(ticks) - 1)
    seconds = (len(displayed) - 1) * period / 1e6
    row = dict(
        move=name,
        fighter=explorer.FIGHTERS[scene["p1"]],
        opponent=explorer.FIGHTERS[scene["p2"]],
        action=scene["action"],
        window=window,
        window_start_tick=first_tick,
        first_display_tick=displayed[0],
        last_display_tick=displayed[-1],
        vi_samples=len(displayed),
        vi_period_us=round(period, 2),
        displayed_tick_changes=changes,
        seconds=round(seconds, 4),
        fps=round(changes / seconds, 3),
        longest_hold_fields=max(sum(1 for _ in group) for _, group in itertools.groupby(displayed)),
    )
    if "COST" in capture:
        row["cost"] = capture["COST"]
    return row


def read_scanout(plan, log):
    scenes = plan["scenes"]["scenes"]
    frog = next((scene for scene in scenes if scene["name"] == "orchid-97"), None)
    rows = []
    capture = {}
    complete = False
    for line in log.read_text().splitlines():
        check(not any(marker in line for marker in FATAL_MARKERS), line)
        tag, _, payload = line.partition(" ")
        if tag == "EXPLORE_FIELDS":
            ticks = payload.removeprefix("ticks=")
            capture["EXPLORE_SCANOUT"]["ticks"].extend(map(int, ticks.split(",")))
        elif tag in (
            "COST",
            "FINISHER_WINDOW",
            "EXPLORE_CASE",
            "EXPLORE_SCENE",
            "EXPLORE_SCANOUT",
            "EXPLORE_END",
            "EXPLORE_DONE",
        ):
            fields = dict(part.split("=", 1) for part in payload.split())
            numeric = {key: int(value) for key, value in fields.items() if value.isdecimal()}
            check(not complete and tag not in capture, f"Duplicate {tag} in {log}")
            if tag == "EXPLORE_END":
                check(len(rows) < len(scenes), f"Too many cases in {log}")
                rows.append(summary_row(len(rows), scenes[len(rows)], capture, numeric, frog))
                capture = {}
            elif tag == "EXPLORE_DONE":
                check(
                    not capture
                    and numeric["cases"] == len(rows) == len(plan["cases"]) == len(scenes),
                    f"Incomplete run in {log}",
                )
                complete = True
            else:
                capture[tag] = numeric
                if tag == "EXPLORE_SCANOUT":
                    capture[tag]["ticks"] = []
    check(complete, f"Missing EXPLORE_DONE in {log}")
    return rows


def summarize(args):
    output = args.output.resolve()
    plan, _ = checked_plan(output)
    log = output / "scanout.log"
    report = dict(
        playable_sha256=plan["playable_sha256"],
        diagnostic_sha256=plan["sha256"],
        replay_sha256=plan["scenes"]["sha256"],
        scanout_log_sha256=explorer.sha(log),
        cases=read_scanout(plan, log),
    )
    print(json.dumps(report, indent=2))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(required=True)
    builder = commands.add_parser("build", help="Relink the game with the No Mercy session hooks")
    builder.add_argument("--scenes", type=Path, default=SCENES)
    builder.add_argument("--parent", type=Path, default=explorer.ROOT / "build/n64-game")
    builder.add_argument(
        "--timings", action="store_true", help="Also collect actor and world costs"
    )
    builder.set_defaults(run=build)
    runner = commands.add_parser("capture", help="Capture a built replay in Ares QA")
    runner.add_argument("--ares", type=Path, help="Path to the Ares QA executable")
    runner.add_argument("--timeout", type=float, default=540)
    runner.set_defaults(run=capture)
    summary = commands.add_parser("summarize", help="Print the capture's JSON report")
    summary.set_defaults(run=summarize)
    for command in (builder, runner, summary):
        command.add_argument("output", type=Path, help="Replay build directory")
    args = parser.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
