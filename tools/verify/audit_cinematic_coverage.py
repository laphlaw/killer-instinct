#!/usr/bin/env python3
"""Inventory KI1 combat-script cinematic dependencies and check packaged banks."""

import argparse
from collections import Counter
import json
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[2]
FIGHTERS = (
    "Combo",
    "Fulgore",
    "Sabrewulf",
    "Jago",
    "Orchid",
    "Thunder",
    "Glacius",
    "Cinder",
    "Riptor",
    "Spinal",
    "Eyedol",
)
TERMINALS = {0, 3, 20}
JUMPS = {7, 12}
BRANCHES = {24, 25, 42, 49, 50, 59, 76, 83}
WIDE_BRANCHES = {5, 10, 58}
WIDTHS = {
    2: {15, 19, 22, 23, 34, 52, 55, 66, 69, 70, 74},
    4: {
        1,
        2,
        6,
        8,
        14,
        16,
        17,
        18,
        33,
        35,
        37,
        38,
        39,
        40,
        41,
        43,
        44,
        45,
        47,
        48,
        51,
        56,
        57,
        60,
        61,
        62,
        63,
        67,
        68,
        73,
        75,
        77,
        78,
        79,
        80,
        81,
        82,
        84,
    },
    6: {64, 71},
    8: {21, 72},
    12: {4},
}
OPCODE_WIDTH = {opcode: width for width, ops in WIDTHS.items() for opcode in ops}
# Positive coverage contracts from existing successful finisher fixtures.
REQUIRED_ROUTES = {
    ("Orchid", 97, "Sabrewulf"): {("Orchid", 1), ("Orchid", 8), ("Sabrewulf", 6), ("Sabrewulf", 7)},
    ("Thunder", 99, "Sabrewulf"): {("Thunder", 0), ("Thunder", 11), ("Sabrewulf", 18)},
}
# Review a change here when adding supported assets. The independent baseline
# detects accidental removal from both the generator and the packaged tables.
REQUIRED_BODY = {
    "Combo": (0, 1, 2, 8, 13, 15, 16, 17),
    "Fulgore": (0, 13),
    "Sabrewulf": (0, 1, 6, 7, 10, 11, 13, 16, 17),
    "Jago": (0, 13),
    "Orchid": (0, 1, 8, 13),
    "Thunder": (0, 13),
    "Glacius": (0, 13),
    "Cinder": (0, 4, 13),
    "Riptor": (0, 13),
    "Spinal": (0, 1, 13),
    "Eyedol": (0,),
}
REQUIRED_GLOW = {"Sabrewulf": (6,), "Orchid": (1, 8), "Riptor": (0,)}


def numbers(text):
    return [int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\d+", text)]


def initializer(header, name):
    match = re.search(rf"\b{name}(?:\[[^\]]*\])+\s*=\s*\{{(.*?)\n?\}};", header, re.DOTALL)
    if match is None:
        raise ValueError(f"Missing initializer {name}")
    return match[1]


def rows(header, name):
    return [numbers(row) for row in re.findall(r"\{([^{}]*)\}", initializer(header, name))]


def combat_tables(header):
    bases = numbers(initializer(header, "script_base"))
    counts = numbers(initializer(header, "action_counts"))
    actions = rows(header, "action_defs")
    reactions = rows(header, "reaction_defs")
    guards = rows(header, "guard_defs")
    if not (
        len(bases) == len(counts) == len(FIGHTERS)
        and len(actions) == sum(counts)
        and len(reactions) == 64 * len(FIGHTERS)
        and len(guards) == 10 * len(FIGHTERS)
    ):
        raise ValueError("Unexpected combat table dimensions")
    banks = [
        (base, bytes(numbers(initializer(header, f"scripts{i}")))) for i, base in enumerate(bases)
    ]
    shared = re.search(r"\bscript_shared_base\s*=\s*(0x[0-9a-fA-F]+)", header)
    if shared:
        banks.append((int(shared[1], 16), bytes(numbers(initializer(header, "script_shared")))))
    roots = []
    start = 0
    for i, count in enumerate(counts):
        roots.append(
            [("action", n, row[0]) for n, row in enumerate(actions[start : start + count])]
            + [
                ("reaction", n, int.from_bytes(bytes(row[:4]), "little"))
                for n, row in enumerate(reactions[i * 64 : (i + 1) * 64])
            ]
            + [
                ("guard", n, int.from_bytes(bytes(row[:4]), "little"))
                for n, row in enumerate(guards[i * 10 : (i + 1) * 10])
            ]
        )
        start += count
    return banks, roots


def command_inventory(header):
    data = numbers(initializer(header, "cmd_bytes"))
    programs = rows(header, "cmd_programs")
    candidates = numbers(initializer(header, "cmd_candidates"))
    groups = rows(header, "cmd_groups")
    tables = rows(header, "cmd_tables")
    if len(tables) != len(FIGHTERS) * 3:
        raise ValueError("Unexpected command table dimensions")
    result = {}
    for i, (first, count) in enumerate(tables):
        fighter = FIGHTERS[i // 3]
        stance = ("standing", "crouching", "airborne")[i % 3]
        for mask, release, hold, start, size in groups[first : first + count]:
            for program_index in candidates[start : start + size]:
                address, offset, length = programs[program_index]
                if not address:
                    continue
                if length < 3 or offset + length > len(data):
                    raise ValueError(f"Invalid command program {address:#x}")
                action, metadata = data[offset + length - 2 : offset + length]
                predicates = range(offset, offset + length - 3, 3)
                combo_minimum = max(
                    (data[at + 1] for at in predicates if data[at] == 0xE2), default=0
                )
                result.setdefault((fighter, action), []).append(
                    {
                        "program": hex(address),
                        "stance": stance,
                        "button_mask": mask,
                        "release": bool(release),
                        "hold": hold,
                        "metadata": metadata,
                        "combo_minimum": combo_minimum,
                    }
                )
    return result


def read(banks, address, width):
    # The runtime resolves each address through the first matching bank.
    for base, bank in banks:
        offset = address - base
        if 0 <= offset < len(bank):
            return bank[offset : offset + width]
    return b""


def walk(banks, root):
    pending = [root]
    visited = set()
    requests = set()
    finishers = set()
    gaps = set()
    while pending:
        address = pending.pop()
        if address in visited:
            continue
        visited.add(address)
        prefix = read(banks, address, 2)
        if len(prefix) != 2:
            gaps.add((address, "outside script bank"))
            continue
        frame, opcode = prefix
        if frame:
            pending.append(address + 2)
            continue
        if opcode in TERMINALS:
            continue
        if opcode in (53, 54):
            gaps.add((address, f"character handoff opcode {opcode}"))
            continue
        if opcode in JUMPS | BRANCHES | WIDE_BRANCHES:
            next_pc = (address + (10 if opcode in WIDE_BRANCHES else 8)) & ~3
            data = read(banks, next_pc - 4, 4)
            if len(data) != 4:
                gaps.add((address, "truncated branch target"))
                continue
            pending.append(int.from_bytes(data, "little"))
            if opcode not in JUMPS:
                pending.append(next_pc)
            continue
        if opcode == 9:
            pending.extend((address - 2, address + 2))
            continue
        if opcode == 11:
            operands = read(banks, address, 4)
            if len(operands) != 4:
                gaps.add((address, "truncated airborne branch"))
                continue
            pending.extend((address - operands[2], address + 4))
            continue
        width = OPCODE_WIDTH.get(opcode)
        if width is None:
            gaps.add((address, f"unsupported opcode {opcode}"))
            continue
        instruction = read(banks, address, width)
        if len(instruction) != width:
            gaps.add((address, f"truncated opcode {opcode}"))
            continue
        if opcode in (67, 68):
            requests.add((address, opcode, "self" if opcode == 67 else "opponent", instruction[2]))
        if opcode in (22, 75, 80):
            requests.add(
                (address, opcode, "self" if opcode == 75 else "opponent", 13 if opcode == 80 else 0)
            )
        if opcode == 73:
            finishers.add((address, opcode, instruction[2]))
        elif opcode in (74, 75, 80):
            finishers.add((address, opcode, 0))
        pending.append(address + width)
    return sorted(requests), sorted(gaps), sorted(finishers)


def bank_bytes(path, magic):
    data = path.read_bytes()
    if len(data) < 16 or struct.unpack_from(">4sIII", data) != (magic, 3, len(FIGHTERS), len(data)):
        raise ValueError(f"Wrong fighter bank header: {path}")
    return data


def group_error(bank, descriptor):
    offset, length, frames, group, _, _ = descriptor
    if offset < 16 or not frames or length < 8 + 4 * frames or offset + length > len(bank):
        return "group bounds or frame count"
    if (bank[offset], bank[offset + 2], struct.unpack_from("<I", bank, offset + 4)[0]) != (
        group,
        frames,
        length,
    ):
        return "group header differs from table"
    for (frame_offset,) in struct.iter_unpack(
        "<I", memoryview(bank)[offset + 8 : offset + 8 + 4 * frames]
    ):
        if frame_offset != length and not 8 + 4 * frames <= frame_offset <= length - 8:
            return "frame offset outside group"
    return None


def asset_inventory(header, body, glow):
    flat = numbers(initializer(header, "ki_cinematics"))
    if len(flat) != len(FIGHTERS) * 25 * 15:
        raise ValueError("Unexpected cinematic table dimensions")
    result = {}
    for entry in range(len(FIGHTERS) * 25):
        sector, sectors, group, *desc = flat[entry * 15 : (entry + 1) * 15]
        who, index = divmod(entry, 25)
        key = FIGHTERS[who], index
        if not desc[4]:
            result[key] = {"status": "missing"}
            continue
        body_error = group_error(body, desc[:6])
        glow_error = group_error(glow, desc[6:]) if any(desc[6:]) else None
        error = body_error or glow_error
        result[key] = {
            "status": "invalid" if error else "packaged",
            "group": group,
            "frames": desc[2],
            "glow": bool(desc[11]),
            "sector": sector,
            "sectors": sectors,
        }
        if error:
            result[key]["error"] = error
    return result


def replay_asset_inventory(replay, assets):
    cases = []
    failures = []
    witnesses = replay["generated_controller_replays"]
    if not witnesses:
        raise ValueError("Replay report contains no controller finisher cases")
    witness_glow = {(row["fighter"], row["index"]) for row in replay["assets"] if row.get("glow")}
    for witness in witnesses:
        fighter, action, opponent = (witness[field] for field in ("fighter", "action", "opponent"))
        required = sorted({(row["fighter"], row["index"]) for row in witness["observed_streams"]})
        missing = [key for key in required if assets.get(key, {}).get("status") != "packaged"]
        missing_glow = [
            key
            for key in required
            if key in witness_glow and key not in missing and not assets[key].get("glow")
        ]
        label = f"{fighter} action {action} versus {opponent}"
        if witness["status"] != "passed":
            failures.append(f"{label} has no passing replay witness")
        if missing:
            names = ", ".join(f"{name} cinematic {index}" for name, index in missing)
            failures.append(f"{label} is missing observed cinematic assets: {names}")
        if missing_glow:
            names = ", ".join(f"{name} cinematic {index}" for name, index in missing_glow)
            failures.append(f"{label} is missing cinematic glow layers: {names}")
        cases.append(
            {
                "fighter": fighter,
                "action": action,
                "opponent": opponent,
                "witness_status": witness["status"],
                "required": required,
                "missing": missing,
                "missing_glow": missing_glow,
            }
        )
    return cases, failures


def audit(args):
    banks, roots = combat_tables(args.combat.read_text())
    commands = command_inventory(args.commands.read_text())
    table = args.table.read_text()
    body = bank_bytes(args.body, b"KIFB")
    effects = bank_bytes(args.effects, b"KIFE")
    assets = asset_inventory(table, body, effects)
    routes = []
    failures = [
        f"{who} cinematic {index}: {row['error']}"
        for (who, index), row in assets.items()
        if row["status"] == "invalid"
    ]
    for macro, bank in (("KI_BODY_STREAM_BYTES", body), ("KI_EFFECT_STREAM_BYTES", effects)):
        declared = re.search(rf"^#define {macro} (\d+)$", table, re.MULTILINE)
        if declared is None or int(declared[1]) != len(bank):
            failures.append(f"{macro} differs from packaged length")
    for who, indices in REQUIRED_BODY.items():
        for index in indices:
            if assets[who, index]["status"] != "packaged":
                failures.append(f"{who} cinematic {index} lost its required body")
    for who, indices in REQUIRED_GLOW.items():
        for index in indices:
            if not assets[who, index].get("glow"):
                failures.append(f"{who} cinematic {index} lost its required glow")
    for character, entries in zip(FIGHTERS, roots, strict=True):
        for kind, index, root in entries:
            requests, gaps, finishers = walk(banks, root)
            routes.append(
                {
                    "fighter": character,
                    "kind": kind,
                    "id": index,
                    "root": hex(root),
                    "status": "unsupported" if gaps else "untested",
                    "commands": commands.pop((character, index), []) if kind == "action" else [],
                    "finisher_markers": [
                        {"address": hex(pc), "opcode": op, "type": type_id}
                        for pc, op, type_id in finishers
                    ],
                    "gaps": [{"address": hex(pc), "reason": reason} for pc, reason in gaps],
                    "requests": [
                        {"address": hex(pc), "opcode": op, "owner": owner, "index": cinematic}
                        for pc, op, owner, cinematic in requests
                    ],
                }
            )
            if not requests:
                continue
            for opponent in FIGHTERS:
                dependencies = {
                    (character if owner == "self" else opponent, cinematic)
                    for _, _, owner, cinematic in requests
                }
                missing = sorted(
                    key for key in dependencies if assets.get(key, {}).get("status") != "packaged"
                )
                contract = (
                    REQUIRED_ROUTES.get((character, index, opponent)) if kind == "action" else None
                )
                if contract and (
                    not contract <= dependencies
                    or any(assets[key]["status"] != "packaged" for key in contract)
                ):
                    failures.append(
                        f"{character} action {index} versus {opponent} lost required coverage"
                    )
                routes[-1].setdefault("matchups", []).append(
                    {
                        "opponent": opponent,
                        "status": "missing" if missing else "unsupported" if gaps else "untested",
                        "missing": [list(key) for key in missing],
                    }
                )
    for fighter, action, opponent in REQUIRED_ROUTES:
        if not any(
            r["fighter"] == fighter
            and r["kind"] == "action"
            and r["id"] == action
            and r.get("matchups")
            for r in routes
        ):
            failures.append(f"{fighter} action {action} versus {opponent} was not discovered")
    if args.baseline:
        previous = json.loads(args.baseline.read_text())
        for row in previous["assets"]:
            key = row["fighter"], row["index"]
            asset = assets.get(key, {})
            if row["status"] == "packaged" and (
                asset.get("status") != "packaged" or row["glow"] and not asset.get("glow")
            ):
                failures.append(f"{key[0]} cinematic {key[1]} lost a packaged layer")
    report = {
        "scope": "Conservative static script paths. Opponent rows are candidates, and "
        "missing rows do not prove the move is reachable with that opponent.",
        "fighters": list(FIGHTERS),
        "route_counts": dict(Counter(r["kind"] for r in routes)),
        "assets": [{"fighter": f, "index": i, **row} for (f, i), row in assets.items()],
        "unmapped_command_actions": [
            {"fighter": f, "id": i, "commands": refs} for (f, i), refs in sorted(commands.items())
        ],
        "routes": routes,
        "failures": failures,
    }
    if args.replay_report:
        replay = json.loads(args.replay_report.read_text())
        report["replay_assets"], replay_failures = replay_asset_inventory(replay, assets)
        failures.extend(replay_failures)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--combat", type=Path, default=ROOT / "build/generated/combat_data.h")
    parser.add_argument("--commands", type=Path, default=ROOT / "build/generated/command_data.h")
    parser.add_argument(
        "--table", type=Path, default=ROOT / "core/generated/fighter_stream_native_cinematics.h"
    )
    parser.add_argument(
        "--body", type=Path, default=ROOT / "build/fighter-stream-evidence/fighter-stream.bin"
    )
    parser.add_argument(
        "--effects", type=Path, default=ROOT / "build/fighter-stream-evidence/fighter-effects.bin"
    )
    parser.add_argument(
        "--baseline", type=Path, help="Fail if a formerly packaged layer disappears"
    )
    parser.add_argument(
        "--replay-report",
        type=Path,
        help="Require cinematic streams observed in passing native controller replays",
    )
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = audit(args)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(
        f"{len(report['fighters'])} fighters, {sum(report['route_counts'].values())} script roots"
    )
    for failure in report["failures"]:
        print(failure)
    return bool(report["failures"])


if __name__ == "__main__":
    raise SystemExit(main())
