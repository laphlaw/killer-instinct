#!/usr/bin/env python3
"""Inventory private arcade character tables; does not modify native data banks.

This is static source coverage, not proof that a move executes correctly. Retail
command bytes and complete descriptor lists are written only under build/arcade,
which Git ignores.
"""

import argparse
import hashlib
import json
import re
from pathlib import Path
import struct

import arcade_ram
from extract_combat import FADE_TABLES
from extract_commands import BASE, Image, extract as existing_extract, program as existing_program

INVENTORY = arcade_ram.ROOT / "build/arcade/character-inventory.json"
NAMES = {2: "TJ Combo", 6: "Fulgore", 8: "Sabrewulf"}
STANCE_NAMES = {0: "standing", 2: "crouching", 3: "airborne"}
ROOTS = {
    "idle": 0x88033A5C,
    "walk": 0x88033A88,
    "action": 0x88033AE0,
    "reaction": 0x88033B0C,
    "hit": 0x88033BE8,
    "guard_selection": 0x88033CC0,
    "guard": 0x88033CEC,
    "hurt": 0x88033D18,
    "gate": 0x88033D44,
}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def native_summary(ram, output):
    """Audit extracted data presence without treating records as finished moves."""
    from extract_commands import CHARACTERS, header

    root = Path(__file__).resolve().parents[2]
    raw = ram.read_bytes()
    image = Image(raw)
    command_path = root / "build/generated/command_data.h"
    combat_path = root / "build/generated/combat_data.h"
    command_data = existing_extract(image)
    assert command_path.read_bytes() == header(command_data, digest(raw)), (
        "Native command bank differs"
    )
    combat = combat_path.read_text()
    counts = list(map(int, re.search(r"action_counts\[11\]=\{([^}]+)\}", combat)[1].split(",")))
    bases = [int(v, 16) for v in re.search(r"script_base\[11\]=\{([^}]+)\}", combat)[1].split(",")]
    descriptors = re.search(r"action_defs\[11\]\[117\]=\{(.*?)\n\};", combat, re.S)[1]
    banks = re.findall(r"\{\n(.*?)\n\},", descriptors, re.S)
    assert len(banks) == len(counts) == len(CHARACTERS)
    names = (
        "TJ Combo",
        "Fulgore",
        "Sabrewulf",
        "Jago",
        "Orchid",
        "Chief Thunder",
        "Glacius",
        "Cinder",
        "Riptor",
        "Spinal",
        "Eyedol",
    )
    rows = []
    for index, character in enumerate(CHARACTERS):
        action_root = image.pointer(ROOTS["action"] + character * 4)
        action_end = image.pointer(ROOTS["reaction"] + character * 4)
        movement = image.pointer(0x88033AB4 + character * 4)
        if action_root < movement < action_end:
            action_end = movement
        assert action_end - action_root == counts[index] * 8, names[index]
        native = [
            tuple(int(v, 0) for v in row.split(","))
            for row in re.findall(r"\{([^{}]+)\}", banks[index])
        ]
        expected = []
        for action in range(counts[index]):
            script, group, hint_category, flags, combo = struct.unpack(
                "<IBBBB", image.read(action_root + action * 8, 8)
            )
            expected.append((script, group, flags, combo, hint_category))
        assert native == expected, ("Action descriptors differ", names[index])
        script_text = re.search(rf"scripts{index}\[\] = \{{(.*?)\n\}};", combat, re.S)[1]
        script_bytes = bytes(map(int, script_text.replace("\n", "").strip(",").split(",")))
        source = bytearray(image.read(bases[index], len(script_bytes)))
        start, end = (min(max(a - bases[index], 0), len(source)) for a in FADE_TABLES)
        source[start:end] = bytes(end - start)  # Zeroed by extract_combat.py.
        assert script_bytes == source, names[index]
        assert all(
            bases[index] <= action[0] < bases[index] + len(script_bytes) for action in native
        ), ("Action root outside retained bank", names[index])
        commands = existing_extract(image, (character,))
        nulls = sum(not address for address, offset, length in commands["programs"])
        rows.append(
            dict(
                character=names[index],
                original_id=character,
                action_records=counts[index],
                command_programs=len(commands["programs"]) - nulls,
                rejected_nulls=nulls,
                command_groups=len(commands["groups"]),
                candidate_references=len(commands["candidates"]),
                descriptors_and_script_bank_exact=True,
            )
        )
    report = dict(
        passed=True,
        scope="Static data presence only; records include normals, follow-ups, "
        "effects and finishers. Not a special-move count or runtime/fidelity acceptance.",
        source_ram=str(ram.resolve()),
        source_ram_sha256=digest(raw),
        command_bank_exact=True,
        characters=rows,
        sources={
            str(path.relative_to(root)): digest(path.read_bytes())
            for path in (
                Path(__file__),
                root / "tools/assets/extract_commands.py",
                command_path,
                combat_path,
            )
        },
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            dict(
                passed=True,
                characters=len(rows),
                actions=sum(counts),
                real_command_programs=sum(row["command_programs"] for row in rows),
            )
        )
    )


DIRECTION_NAMES = (
    "Neutral",
    "Up",
    "Up-Forward",
    "Forward",
    "Down-Forward",
    "Down",
    "Down-Back",
    "Back",
    "Up-Back",
    "Neutral",
)


def named_input_tokens(program):
    result = []
    for token, first, last in program["input_tokens"]:
        if token < 20 and token != 10:
            name = DIRECTION_NAMES[token - 10 if token > 10 else token]
            mode = "contains direction bits" if token > 10 else "exact direction"
        elif token >= 64:
            name, mode = f"button mask {token & 63:#x}", "see original matching/search rules"
        else:
            name, mode = "unsupported direction token", "unclassified"
        result.append({"token": token, "name": name, "mode": mode, "first": first, "last": last})
    return result


PREDICATES = {
    0xE0: "distance minus opponent standing radius < first",
    0xE1: "search backward first samples for last input token",
    0xE2: "combo hit/link threshold and state_DC qualification",
    0xE3: "retained action_1D equals first or last (and is nonzero); contacts and scripts write it",
    0xE4: "opponent crouch flag",
    0xE5: "count_BB >= first",
    0xE6: "previous action_1E equals first or last (and is nonzero)",
    0xE7: "opponent grounded height predicate",
    0xE8: "opponent combo hit/link threshold while self is in reaction",
    0xE9: "danger/finishing/global-mode qualification",
    0xEA: "distance minus opponent standing radius > first",
    0xEB: "opponent positive height predicate",
    0xEC: "no owned projectile",
}


def read_program(image, address):
    # FF 00 00 is present in Sabrewulf's ordinary command tables. Preserve it;
    # whether a matching zero is dispatched is a separate caller question.
    for offset in range(0, 768, 3):
        triple = image.read(address + offset, 3)
        if triple[0] == 0xFF:
            raw = image.read(address, offset + 3)
            if triple[1]:
                assert raw == existing_program(image, address)
            else:
                # Validate preceding triples with the established parser too.
                patched = bytearray(image.data)
                patched[address - BASE + offset + 1] = 1
                assert existing_program(Image(patched), address)[:-3] == raw[:-3]
            return raw
    raise ValueError(f"Unterminated command at {address:#x}")


def commands(image, character, *, unresolved=None):
    programs, tables = {}, []
    for stance in (0, 2, 3):
        address = image.pointer(0x88033B2C + character * 16 + stance * 4)
        table = {"stance": stance, "address": address, "groups": []}
        for _ in range(64):
            mask, count, release, hold = image.read(address, 4)
            if count == 0:
                assert (mask, release, hold) == (0, 0, 0)
                table["sentinel"] = address
                break
            assert 0 < mask <= 63 and release in (0, 1)
            candidates = []
            for index in range(count):
                slot = address + 4 + index * 4
                if unresolved is not None and image.u32(slot) == 0:
                    # Explicit partial source inventory only. Preserve the null
                    # slot and declared count; never treat it as a valid program
                    # or silently shorten a group. Default/native extraction
                    # remains strict. Eyedol's standing group8807e2f4 has one.
                    unresolved.append(
                        {
                            "character": character,
                            "stance": stance,
                            "group": address,
                            "slot": slot,
                            "index": index,
                            "target": 0,
                            "reason": "null command candidate; caller semantics unresolved",
                        }
                    )
                    candidates.append(0)
                    continue
                target = image.pointer(slot)
                raw = read_program(image, target)
                programs[target] = {
                    "address": target,
                    "bytes_hex": raw.hex(),
                    "triples": [list(raw[i : i + 3]) for i in range(0, len(raw), 3)],
                    "action": raw[-2],
                    "metadata": raw[-1],
                    "predicates": [
                        {"opcode": op, "first": first, "last": last, "meaning": PREDICATES[op]}
                        for op, first, last in zip(raw[::3], raw[1::3], raw[2::3])
                        if 0xE0 <= op <= 0xEC
                    ],
                }
                programs[target]["input_tokens"] = [
                    list(raw[i : i + 3]) for i in range(0, len(raw) - 3, 3) if raw[i] < 0xE0
                ]
                candidates.append(target)
            table["groups"].append(
                {
                    "address": address,
                    "mask": mask,
                    "release": release,
                    "hold": hold,
                    "candidates": candidates,
                }
            )
            address += 4 + count * 4
        else:
            raise ValueError(f"Unterminated table for character {character}, stance {stance}")
        tables.append(table)
    return tables, programs


def sprite_groups(bundle, start):
    groups, cursor = [], start
    for _ in range(201):
        if struct.unpack_from("<I", bundle, cursor)[0] == 0:
            return groups, cursor
        group, reserved, count, reserved2, size = struct.unpack_from("<BBBBI", bundle, cursor)
        if not count or not 8 + count * 4 <= size <= len(bundle) - cursor:
            raise ValueError(f"Invalid sprite group at bundle offset {cursor:#x}")
        offsets = struct.unpack_from("<" + str(count) + "I", bundle, cursor + 8)
        assert all(8 + count * 4 <= offset <= size for offset in offsets)
        groups.append(
            {
                "group": group,
                "offset": cursor,
                "bytes": size,
                "frames": count,
                "sha256": digest(bundle[cursor : cursor + size]),
            }
        )
        cursor += size
    raise ValueError("Unterminated sprite bank")


def character_inventory(image, disk, character, *, unresolved=None):
    roots = {key: image.pointer(base + character * 4) for key, base in ROOTS.items()}
    # Bound descriptors by the next independently rooted table. Cinder puts
    # movement parameters between actions and reactions; they are not actions.
    # Fulgore has108 source records; current native extractor retains107.
    end = roots["reaction"]
    movement = image.pointer(0x88033AB4 + character * 4)
    if roots["action"] < movement < end:
        end = movement
    extent = end - roots["action"]
    assert extent > 0 and extent % 8 == 0 and extent // 8 <= 256
    actions = []
    for action in range(extent // 8):
        address = roots["action"] + action * 8
        script, group, layer, flags, combo = struct.unpack("<IBBBB", image.read(address, 8))
        image.read(script, 1)
        actions.append(
            {
                "action": action,
                "address": address,
                "script": script,
                "group": group,
                "byte5": layer,
                "flags": flags,
                "combo": combo,
            }
        )
    tables, programs = commands(image, character, unresolved=unresolved)
    assert all(program["action"] < len(actions) for program in programs.values())
    gate_root = roots["gate"]
    assert image.pointer(gate_root) == gate_root
    extent = image.pointer(gate_root + 4) - gate_root
    assert extent > 0 and extent % 4 == 0 and extent // 4 <= 64
    gates = []
    for index in range(extent // 4):
        address = image.pointer(gate_root + index * 4)
        for length in range(256):
            if image.read(address + length, 1) == b"\0":
                break
        else:
            raise ValueError("Unterminated gate")
        gates.append(
            {"index": index, "address": address, "values": list(image.read(address, length))}
        )
    sector, sectors, effect_offset = struct.unpack(
        "<III", image.read(0x8800D86C + (character - 1) * 12, 12)
    )
    disk.seek(sector * 512)
    bundle = disk.read(sectors * 512)
    assert len(bundle) == sectors * 512
    body, body_end = sprite_groups(bundle, 0)
    effects, effects_end = sprite_groups(bundle, effect_offset) if effect_offset else ([], None)
    loaded_root = image.u32(0x880900FC + character * 4)
    loaded_lookup = image.u32(0x88088D84 + character * 4)
    ram_match = None
    if loaded_lookup:
        ram_match = image.read(loaded_root, len(bundle)) == bundle
        assert ram_match, f"Disk bundle differs from loaded character {character}"
    hud_root = image.pointer(0x8809017C)
    for _ in range(2):
        hud_root += image.u32(hud_root + 4)
    hud_index = image.read(0x8800E15F + character, 1)[0]
    return {
        "character": character,
        "name": NAMES[character],
        "roots": roots,
        "action_records": actions,
        "command_tables": tables,
        "programs": list(sorted(programs.values(), key=lambda p: p["address"])),
        "gates": gates,
        "command_action_relationships": [
            {
                "candidate": p["address"],
                "required_field": "action_1D" if pred["opcode"] == 0xE3 else "action_1E",
                "source_actions": sorted(set((pred["first"], pred["last"]))),
                "target_action": p["action"],
                "metadata": p["metadata"],
                "other_predicates": [item for item in p["predicates"] if item != pred],
            }
            for p in programs.values()
            for pred in p["predicates"]
            if pred["opcode"] in (0xE3, 0xE6)
        ],
        "zero_action_programs": [p["address"] for p in programs.values() if p["action"] == 0],
        "hud_identity": {
            "selector_address": 0x8800E15F + character,
            "name_group": hud_root,
            "frame_index": hud_index,
            "sprite_address": hud_root + image.u32(hud_root + 8 + hud_index * 4),
            "validation": "Name artwork visually decoded using existing decode_fighters.decode; no gameplay execution.",
        },
        "assets": {
            "table_row": 0x8800D86C + (character - 1) * 12,
            "disk_sector": sector,
            "disk_sectors": sectors,
            "disk_offset": sector * 512,
            "bytes": len(bundle),
            "sha256": digest(bundle),
            "body_groups": body,
            "body_terminator": body_end,
            "effect_offset": effect_offset,
            "effect_groups": effects,
            "effect_terminator": effects_end,
            "loaded_root": loaded_root,
            "loaded_lookup": loaded_lookup,
            "entire_bundle_matches_loaded_ram": ram_match,
        },
        "counts": {
            "action_records": len(actions),
            "programs": len(programs),
            "program_bytes": sum(len(p["bytes_hex"]) // 2 for p in programs.values()),
            "groups": sum(len(t["groups"]) for t in tables),
            "candidate_references": sum(len(g["candidates"]) for t in tables for g in t["groups"]),
            "gates": len(gates),
            "body_groups": len(body),
            "effect_groups": len(effects),
        },
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--program-context",
        action="append",
        type=lambda value: int(value, 16),
        help="Read named stance/press-release contexts for a hex program address from existing inventory; no extraction",
    )
    parser.add_argument(
        "--native-summary",
        action="store_true",
        help="Audit all native command/descriptor/script banks against source RAM; static presence, not move acceptance. Pass a private --output.",
    )
    parser.add_argument("--ram", type=Path, default=arcade_ram.MAIN)
    parser.add_argument("--disk", type=Path, default=arcade_ram.DISK)
    parser.add_argument("--output", type=Path, default=INVENTORY)
    args = parser.parse_args()
    if args.native_summary:
        if args.program_context:
            parser.error("--native-summary is separate from program inspection")
        if args.output == INVENTORY or args.output.exists():
            parser.error(
                "--native-summary requires a fresh private --output; preserve existing inventories"
            )
        native_summary(args.ram, args.output)
        return
    if args.program_context:
        inventory = json.loads(args.output.read_text())
        contexts = []
        for address in args.program_context:
            found = False
            for character in inventory["characters"]:
                program = next((p for p in character["programs"] if p["address"] == address), None)
                if program is None:
                    continue
                found = True
                rows = [
                    {
                        "source_stance": table["stance"],
                        "stance": STANCE_NAMES[table["stance"]],
                        "mask": row["mask"],
                        "release": row["release"],
                        "hold": row["hold"],
                        "candidate_position": row["candidates"].index(address) + 1,
                    }
                    for table in character["command_tables"]
                    for row in table["groups"]
                    if address in row["candidates"]
                ]
                descriptor = next(
                    a for a in character["action_records"] if a["action"] == program["action"]
                )
                contexts.append(
                    {
                        "character": character["name"],
                        "program": hex(address),
                        "descriptor": {
                            **descriptor,
                            "address": hex(descriptor["address"]),
                            "script": hex(descriptor["script"]),
                        },
                        "action": program["action"],
                        "metadata": program["metadata"],
                        "contexts": rows,
                        "predicates": program["predicates"],
                        "named_input_tokens": named_input_tokens(program),
                    }
                )
            if not found:
                parser.error(f"Program {address:#x} is absent from {args.output}")
        print(
            json.dumps(
                {
                    "scope": "Static command-row context, not runtime acceptance",
                    "inventory": str(args.output.resolve()),
                    "programs": contexts,
                },
                indent=2,
            )
        )
        return
    raw = args.ram.read_bytes()
    image = Image(raw)
    existing = existing_extract(image, characters=(2, 6))
    with args.disk.open("rb") as disk:
        characters = [character_inventory(image, disk, character) for character in NAMES]
    old_programs = {
        address: existing["bytes"][offset : offset + length].hex()
        for address, offset, length in existing["programs"]
    }
    new_programs = {p["address"]: p["bytes_hex"] for c in characters[:2] for p in c["programs"]}
    assert new_programs == old_programs
    assert [c["counts"]["gates"] for c in characters[:2]] == [20, 23]
    assert sum(c["counts"]["groups"] for c in characters[:2]) == len(existing["groups"]) == 53
    assert (
        sum(c["counts"]["candidate_references"] for c in characters[:2])
        == len(existing["candidates"])
        == 254
    )
    assert characters[0]["counts"]["action_records"] == 83
    # Exact original descriptor prefix already used by extract_combat.py.
    assert characters[1]["counts"]["action_records"] == 108
    assert characters[2]["counts"]["action_records"] == 87
    report = {
        "scope": "Static original source inventory; no new gameplay verification or native integration.",
        "source_ram": str(args.ram.resolve()),
        "source_ram_sha256": digest(raw),
        "source_disk": str(args.disk.resolve()),
        "source_disk_sha256": digest(args.disk.read_bytes()),
        "existing_extractor_comparison": {
            "programs_byte_identical": 202,
            "program_bytes": len(existing["bytes"]),
            "groups": 53,
            "candidate_references": 254,
            "native_action_records": {"2": 83, "6": 107},
            "unextracted_fulgore_record": characters[1]["action_records"][107],
        },
        "characters": characters,
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            {
                "output": str(args.output.resolve()),
                "counts": {c["name"]: c["counts"] for c in characters},
                "existing_programs_byte_identical": 202,
                "loaded_bundles_byte_identical": [
                    c["name"] for c in characters if c["assets"]["entire_bundle_matches_loaded_ram"]
                ],
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
