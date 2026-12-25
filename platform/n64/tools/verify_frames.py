#!/usr/bin/env python3
"""Hash every frame of fixed fights in Ares and compare them with the recorded baseline.

The fights come from the fight explorer. Each simulation tick is drawn exactly once, so
the frames do not depend on timing.
"""

import argparse
from itertools import groupby
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import zlib

from ares import DEFAULT_ARES, Ares
import explore_fight_performance as explorer

TESTS = Path(__file__).resolve().parents[1] / "tests"
BASELINE = TESTS / "frames/ares-baseline.json"
SUITES = {
    "sweep": ["--seed", "1", "--ticks", "300", "--duel", "--calibrate", "0"],
    "scenes": ["--scenes", TESTS / "performance/scenes.json"],
}
MAX_DUMPS = 12
WIDTH, HEIGHT = 320, 240


def label(suite, plan, case):
    stage, p1, p2 = plan["cases"][case][:3]
    name = plan["scenes"]["scenes"][case]["name"] if plan.get("scenes") else "fight"
    return (
        f"{explorer.STAGES[stage]}: {name}, {explorer.FIGHTERS[p1]} against {explorer.FIGHTERS[p2]}"
    )


def read_frames(suite, plan, report, lines):
    """Pair each case in an explorer log with the hash of every tick."""
    cases, ticks, hashes = {}, [], []
    for line in lines:
        if line.startswith("KI_FRAME_CHECK "):
            fields = dict(re.findall(r"(\w+)=(\S+)", line))
            ticks.append(int(fields["tick"]))
            hashes.append(fields["fnv"])
        elif line.startswith("EXPLORE_CASE "):
            number = len(cases)
            meta = report["cases"][number]["meta"]
            name = label(suite, plan, number)
            expected = (
                plan["scenes"]["scenes"][number]["ticks"] if plan.get("scenes") else plan["ticks"]
            )
            if int(meta["failed"]) or ticks != list(range(1, expected + 1)):
                raise ValueError(f"{name} did not draw every tick from 1 to {expected}")
            cases[name] = dict(stage=int(meta["stage"]), state=meta["state"], hashes=hashes)
            ticks, hashes = [], []
    if len(cases) != len(plan["cases"]):
        raise ValueError(f"{suite}: cases are missing or share a name")
    return cases


def spans(ticks):
    """Write 3, 4, 5, 9 as 3-5, 9."""
    result = []
    for _, group in groupby(enumerate(ticks), lambda pair: pair[1] - pair[0]):
        run = [tick for _, tick in group]
        result.append(str(run[0]) if len(run) == 1 else f"{run[0]}-{run[-1]}")
    return ", ".join(result)


def compare(before, after):
    """Return a message and the differing ticks for every case that changed."""
    result = []
    for name in [*before, *(name for name in after if name not in before)]:
        if name not in after or name not in before:
            result.append(
                dict(
                    case=name,
                    ticks=[],
                    message=f"{name}: only in the "
                    + ("baseline" if name in before else "current run"),
                )
            )
            continue
        old, new = before[name], after[name]
        ticks = [
            tick
            for tick, pair in enumerate(zip(old["hashes"], new["hashes"]), 1)
            if pair[0] != pair[1]
        ]
        short, long = sorted((len(old["hashes"]), len(new["hashes"])))
        ticks += range(short + 1, long + 1)
        gameplay = old["state"] != new["state"]
        if ticks or gameplay:
            result.append(
                dict(
                    case=name,
                    ticks=ticks,
                    message=f"{name}: "
                    + (
                        f"{len(ticks)} of {long} frames differ, at ticks {spans(ticks)}"
                        if ticks
                        else "the frames match"
                    )
                    + (". The gameplay differs too" if gameplay else ""),
                )
            )
    return result


def arenas_missing(cases):
    return [
        name
        for stage, name in explorer.STAGES.items()
        if stage not in {c["stage"] for c in cases.values()}
    ]


def choose_dumps(differences):
    """Take the first differing frame of each case, then the middle and last ones."""
    picks = [
        (d["case"], tick)
        for pick in (0, 0.5, 1)
        for d in differences
        if d["ticks"]
        for tick in [d["ticks"][int(pick * (len(d["ticks"]) - 1))]]
    ]
    return list(dict.fromkeys(picks))[:MAX_DUMPS]


def pack(cases):
    return {name: dict(case, hashes=" ".join(case["hashes"])) for name, case in cases.items()}


def unpack(cases):
    return {name: dict(case, hashes=case["hashes"].split()) for name, case in cases.items()}


def summary(cases):
    frames = sum(len(case["hashes"]) for case in cases.values())
    return [
        f"{frames:,} frames, {len(cases)} fights, {len({c['stage'] for c in cases.values()})} arenas",
        *(
            f"{name}: {len(case['hashes'])} frames, {len(set(case['hashes']))} distinct"
            for name, case in cases.items()
        ),
    ]


def png(rows):
    """Encode rows of 16-bit framebuffer pixels written as hexadecimal."""

    def chunk(kind, data):
        return (
            struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
        )

    raw = bytearray()
    for row in rows:
        raw.append(0)
        for pixel in struct.unpack(f">{len(row) // 4}H", bytes.fromhex(row)):
            for shift in (11, 6, 1):
                value = pixel >> shift & 31
                raw.append(value << 3 | value >> 2)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", len(rows[0]) // 4, len(rows), 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(bytes(raw)))
        + chunk(b"IEND", b"")
    )


def read_dumps(lines):
    frames = {}
    for line in lines:
        match = re.match(r"KI_FRAME_ROW case=(\d+) tick=(\d+) y=(\d+) pixels=([0-9a-f]+)", line)
        if match:
            case, tick, y = map(int, match.groups()[:3])
            frames.setdefault((case, tick), {})[y] = match[4]
    for (case, tick), rows in frames.items():
        if sorted(rows) != list(range(HEIGHT)) or any(
            len(row) != WIDTH * 4 for row in rows.values()
        ):
            raise ValueError(f"Frame {tick} of case {case} is incomplete")
    return {key: [rows[y] for y in range(HEIGHT)] for key, rows in frames.items()}


def build(game, folder, suite, dumps=(), pad=None):
    options = [word for dump in dumps for word in ("--dump-frame", *dump)]
    if pad:
        options += ["--layout-pad", pad]
    subprocess.run(
        [
            sys.executable,
            explorer.__file__,
            "build",
            "--parent",
            game,
            "--output",
            folder,
            "--frames",
            *map(str, [*SUITES[suite], *options]),
        ],
        check=True,
        stdout=subprocess.DEVNULL,
    )
    return folder / f"layout-{pad}" if pad else folder


def capture(folder, suite, ares):
    plan = json.loads((folder / "plan.json").read_text())
    rom = folder / explorer.ROM_NAME
    if explorer.sha(rom) != plan["sha256"]:
        raise ValueError(f"The ROM differs from {folder}/plan.json")
    # Saved options can change what the game draws, so each run starts without any.
    saves = folder / "saves"
    saves.mkdir()
    os.environ["ARES_SAVE_DIR"] = str(saves)
    emulator = Ares(str(rom), f"frames-{suite}-{os.getpid()}", executable=ares, run_for_ms=1200000)
    try:
        emulator.wait("EXPLORE_DONE ", timeout=1200)
    finally:
        emulator.close()
    log = folder / "ares.log"
    log.write_bytes(emulator.log_path.read_bytes())
    lines = log.read_text(errors="replace").splitlines()
    return plan, read_frames(suite, plan, explorer.analyze(plan, log), lines), lines


def save_pngs(game, out, plans, picks, cases, ares):
    """Draw the chosen frames again and save their pixels."""
    folder = out / "frames"
    folder.mkdir()
    for suite, plan in plans.items():
        numbers = {label(suite, plan, number): number for number in range(len(plan["cases"]))}
        wanted = [(numbers[name], tick) for name, tick in picks if name in numbers]
        if not wanted:
            continue
        _, again, lines = capture(build(game, out / f"{suite}-pixels", suite, wanted), suite, ares)
        names = {number: name for name, number in numbers.items()}
        for (number, tick), rows in read_dumps(lines).items():
            name = names[number]
            path = folder / (re.sub(r"[^a-z0-9]+", "-", name.lower()) + f"-tick-{tick:03}.png")
            path.write_bytes(png(rows))
            same = again[name]["hashes"][tick - 1] == cases[name]["hashes"][tick - 1]
            print(path if same else f"{path} (drawn differently the second time)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, required=True, help="Game build directory")
    parser.add_argument("--output", type=Path, required=True, help="Fresh output directory")
    parser.add_argument("--baseline", type=Path, default=BASELINE)
    parser.add_argument(
        "--layout-pad", type=int, metavar="BYTES", help="Move the code by this much first"
    )
    parser.add_argument(
        "--dump",
        nargs=2,
        action="append",
        default=[],
        metavar=("CASE", "TICK"),
        help="Also save this frame as a PNG. CASE is the start of a fight's name",
    )
    parser.add_argument(
        "--record", metavar="REASON", help="Write the baseline and record why it changed"
    )
    args = parser.parse_args()
    if args.record is not None and not args.record.strip():
        parser.error("Give a written reason")
    if not args.record and not args.baseline.is_file():
        parser.error(f"No frame baseline in {args.baseline}")
    out, game = args.output.resolve(), args.game.resolve()
    out.mkdir(parents=True)
    ares = DEFAULT_ARES
    cases, plans = {}, {}
    for suite in SUITES:
        folder = build(game, out / suite, suite, pad=args.layout_pad)
        plans[suite], frames, _ = capture(folder, suite, ares)
        cases.update(frames)
    missing = arenas_missing(cases)
    if missing:
        raise ValueError(f"No fight in {', '.join(missing)}")
    results = dict(
        rom_sha256=explorer.sha(game / explorer.ROM_NAME),
        emulator_sha256=explorer.sha(Path(ares)),
        summary=summary(cases),
        cases=pack(cases),
    )
    (out / "results.json").write_text(json.dumps(results, indent=1) + "\n")
    print("\n".join(results["summary"]))
    print(out / "results.json")

    differences = []
    if args.baseline.is_file():
        before = json.loads(args.baseline.read_text())
        if before["emulator_sha256"] != results["emulator_sha256"]:
            print(
                "A different Ares build recorded the baseline. Frames may not be comparable.",
                file=sys.stderr,
            )
        differences = compare(unpack(before["cases"]), cases)
    picks = [
        (name, int(tick)) for start, tick in args.dump for name in cases if name.startswith(start)
    ]
    picks += choose_dumps(differences)
    if picks:
        save_pngs(game, out, plans, picks, cases, ares)
    for difference in differences:
        print(difference["message"], file=sys.stderr)
    if args.record:
        args.baseline.parent.mkdir(parents=True, exist_ok=True)
        args.baseline.write_text(json.dumps(dict(reason=args.record, **results), indent=1) + "\n")
        print(f"Recorded {args.baseline}")
        return 0
    if differences:
        print(
            "Frames changed. If that is intended, set N64_FRAMES_RECORD to a written reason.",
            file=sys.stderr,
        )
        return 1
    print("Every frame matches the baseline")
    return 0


if __name__ == "__main__":
    sys.exit(main())
