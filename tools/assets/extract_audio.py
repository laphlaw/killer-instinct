#!/usr/bin/env python3
"""Extract owned arcade sound selectors; generated data stays private/ignored.

This proves table/ROM identity and extraction, not native playback or timing.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import arcade_ram

ROOT = Path(__file__).resolve().parents[2]
BASE = 0x88000000
# Original kinst sound ROM identities, also retained in the private MAME source
# native-macos/audio/mame-kinst.cpp. These contain copyrighted audio/code.
ROM_SHA1 = {
    "u10-l1": "810d455df8f385d76143e9d7d048f2b555ff8bf0",
    "u11-l1": "0595909cb667c38ac7c8c7bd0646b28899e27777",
    "u12-l1": "7a8ee405c118fd176b66353fa7bfab888cc63cd2",
    "u13-l1": "ea4d1f153eb284f1bcfc5295fbce316bba6083f4",
    "u33-l1": "b22e365bc8d58a80eaac226be14b4bb8d9a04844",
    "u34-l1": "ee439f5162a2b3379d3f802328017bb3c68547d2",
    "u35-l1": "48c4c954ac9db648f28ad64f9845e19ec432eec3",
    "u36-l1": "cc78070cc41701e9a91fde5cfbdc7e1e83354854",
}
# Exact extents established from the identified image, including selector0.
TABLES = (
    (2, "TJ Combo", 0x8804C88A, 0x8804C9A0),
    (6, "Fulgore", 0x880650D6, 0x88065282),
    (8, "Sabrewulf", 0x8807089A, 0x880709FA),
    (1, "Jago", 0x88047306, 0x8804743C),
    (9, "Orchid", 0x8807C220, 0x8807C3A2),
    (4, "Thunder", 0x88058580, 0x880586EC),
    (5, "Glacius", 0x8805E198, 0x8805E30C),
    (7, "Cinder", 0x8806B0DA, 0x8806B228),
    (10, "Riptor", 0x88076364, 0x880764D0),
    (3, "Spinal", 0x88052CFC, 0x88052E3E),
    (11, "Eyedol", 0x8807E5EA, 0x8807E70E),
)


def extract_tables(ram_path):
    ram = ram_path.read_bytes()
    ram_sha256 = arcade_ram.check_main(ram)

    def read(address, length):
        offset = address - BASE
        if offset < 0 or length < 0 or offset + length > len(ram):
            raise ValueError(f"Out-of-bounds audio read {address:#x}+{length}")
        return ram[offset : offset + length]

    def u32(address):
        return struct.unpack("<I", read(address, 4))[0]

    # Bind the interpretation to the independently recovered VM dispatchers.
    for opcode, handler in ((44, 0x88007658), (45, 0x880076E4), (48, 0x8800769C), (51, 0x880077FC)):
        if u32(0x88033900 + opcode * 4) != handler:
            raise ValueError(f"Unexpected opcode{opcode} dispatcher")
    commands, entries, ranges, characters = [], [], [], []
    for character, name, expected_start, end in TABLES:
        address = u32(0x88033D70 + character * 4)
        if address != expected_start:
            raise ValueError(f"Unexpected {name} sound table root")
        # Spinal has a u16 zero terminator directly before Thunder walk count39.
        if character == 3:
            assert u32(0x88033A88 + 4 * 4) == end + 2
            assert read(end, 4) == bytes((0, 0, 39, 0))
        # Eyedol's u16 terminator precedes a rooted pointer-list extent.
        if character == 11:
            assert read(end, 6) == bytes((0, 0, 0xAC, 0xE7, 7, 0x88))
        start = address
        first = len(entries)
        seen, rows = set(), []
        while address <= end:
            selector, count = struct.unpack("<HH", read(address, 4))
            if selector == 0:
                if address != end or (
                    count != 39
                    if character == 3
                    else count != 0xE7AC
                    if character == 11
                    else count != 0
                ):
                    raise ValueError(f"Unexpected {name} terminator")
                break
            if selector in seen or not 0 < count <= 256 or address + 4 + count * 2 > end:
                raise ValueError(f"Invalid {name} selector at {address:#x}")
            seen.add(selector)
            choices = list(struct.unpack("<" + str(count) + "H", read(address + 4, count * 2)))
            rows.append(dict(address=address, selector=selector, commands=choices))
            entries.append((selector, len(commands), count))
            commands.extend(choices)  # Retain duplicate choices and original order.
            address += 4 + count * 2
        else:
            raise ValueError(f"Missing {name} selector0 terminator")
        ranges.append((first, len(entries) - first))
        characters.append(
            dict(
                character=character,
                name=name,
                start=start,
                terminator=end,
                terminator_value=selector,
                entries=rows,
            )
        )
    stage = list(read(0x8800E4D4 + 3 * 4, 4))
    if stage != [1, 2, 2, 3]:
        raise ValueError("Unexpected Glacius command quartet")
    if max(len(commands), len(entries)) > 65535:
        raise ValueError("Generated u16 table offsets would overflow")
    inventory = dict(
        scope="Static original table extraction only; no ROM/device/timing/lifetime acceptance.",
        ram=str(ram_path.resolve()),
        ram_sha256=ram_sha256,
        roms=[],
        characters=characters,
        glacius=dict(stage=3, address=0x8800E4D4 + 12, commands=stage),
        entry_count=len(entries),
        command_choice_count=len(commands),
    )
    return commands, entries, ranges, stage, inventory


def extract(ram_path, rom_dir):
    commands, entries, ranges, stage, inventory = extract_tables(ram_path)
    roms = []
    for slot, (name, expected) in enumerate(ROM_SHA1.items(), 2):
        path = rom_dir / name
        data = path.read_bytes()
        actual = hashlib.sha1(data).hexdigest()
        if len(data) != 0x80000 or actual != expected:
            raise ValueError(f"Unexpected owned sound ROM identity: {path}")
        roms.append(
            dict(
                name=name,
                path=str(path.resolve()),
                decoder_slot=slot,
                bytes=len(data),
                sha1=actual,
                sha256=hashlib.sha256(data).hexdigest(),
            )
        )
    inventory["roms"] = roms
    inventory["scope"] = (
        "Static original table extraction and owned ROM identity only; no playback/timing acceptance."
    )
    return commands, entries, ranges, stage, inventory


def render_header(commands, entries, ranges, stage, inventory):
    lines = [
        "/* Generated owned arcade data. Do not publish. */",
        "#pragma once",
        '#include "audio/character_sound_data.h"',
        "static const uint16_t ki_audio_commands[] = {",
    ]
    lines += [",".join(map(str, commands[i : i + 16])) + "," for i in range(0, len(commands), 16)]
    lines += ["};", "static const KiAudioEntry ki_audio_entries[] = {"]
    lines += ["{" + ",".join(map(str, entry)) + "}," for entry in entries]
    lines += [
        "};",
        "/* Native character order: TJ Combo, Fulgore, Sabrewulf, Jago, Orchid, Thunder, Glacius, Cinder, Riptor, Spinal, Eyedol. */",
        "static const KiAudioRange ki_audio_ranges[11] = {",
    ]
    lines += ["{" + ",".join(map(str, entry)) + "}," for entry in ranges]
    lines += [
        "};",
        "static const uint8_t ki_audio_stage_mountain_temple[4] = {"
        + ",".join(map(str, stage))
        + "};",
        "",
    ]
    # Validate every emitted entry back against the independent source rows.
    for character, (first, count) in zip(inventory["characters"], ranges):
        assert count == len(character["entries"])
        for row, (selector, offset, size) in zip(
            character["entries"], entries[first : first + count]
        ):
            assert (
                selector == row["selector"] and commands[offset : offset + size] == row["commands"]
            )
    lines += ["static const KiAudioSourceTable ki_audio_source_tables[11] = {"]
    lines += [
        "{"
        + ",".join(
            (str(c["start"]), str(c["terminator"]), str(c["terminator_value"]), str(c["character"]))
        )
        + "},"
        for c in inventory["characters"]
    ]
    lines += ["};", ""]
    header = "\n".join(lines)
    return header


def header_only(ram_path, output, inventory_path):
    # Explicit private/header operation: never calls extract/ROM packaging main.
    if output is None or inventory_path is None:
        raise ValueError("Header-only mode requires explicit output and inventory")
    output, inventory_path = Path(output), Path(inventory_path)
    forbidden = (
        ROOT / "build/generated/audio_data.h",
        ROOT / "build/desktop/audio-inventory.json",
        Path(ram_path),
    )
    assets = (ROOT / "assets/generated").resolve()
    paths = (output.resolve(), inventory_path.resolve())
    if paths[0] == paths[1] or any(p == f.resolve() for p in paths for f in forbidden):
        raise ValueError("Header-only output cannot overwrite shared default paths")
    if any(p == assets or assets in p.parents for p in paths):
        raise ValueError("Header-only output cannot target generated assets")
    commands, entries, ranges, stage, inventory = extract_tables(ram_path)
    header = render_header(commands, entries, ranges, stage, inventory)
    inventory["header_sha256"] = hashlib.sha256(header.encode()).hexdigest()
    inventory["header_only"] = True
    for path in (output, inventory_path):
        path.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(header)
    inventory_path.write_text(json.dumps(inventory, separators=(",", ":")) + "\n")
    return inventory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", type=Path, default=arcade_ram.MAIN)
    parser.add_argument("--rom-dir", type=Path)
    parser.add_argument("--asset-dir", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--inventory", type=Path)
    parser.add_argument("--header-only", action="store_true")
    args = parser.parse_args()
    if args.header_only:
        if args.output is None or args.inventory is None:
            parser.error("--header-only requires explicit --output and --inventory")
        if args.rom_dir is not None or args.asset_dir is not None:
            parser.error("--header-only forbids ROM/asset options")
        inventory = header_only(args.ram, args.output, args.inventory)
        print(
            json.dumps(
                dict(
                    mode="header-only",
                    entries=inventory["entry_count"],
                    choices=inventory["command_choice_count"],
                    output=str(args.output),
                    inventory=str(args.inventory),
                )
            )
        )
        return
    # Keep table-only callers independent of the ROM source.
    from arcade_inputs import require_directory

    args.rom_dir = require_directory(parser, args.rom_dir, "--rom-dir", "ARCADE_ROM_DIR")
    args.asset_dir = args.asset_dir or ROOT / "assets/generated/audio"
    args.output = args.output or ROOT / "build/generated/audio_data.h"
    args.inventory = args.inventory or ROOT / "build/desktop/audio-inventory.json"
    commands, entries, ranges, stage, inventory = extract(args.ram, args.rom_dir)
    header = render_header(commands, entries, ranges, stage, inventory)
    inventory["header_sha256"] = hashlib.sha256(header.encode()).hexdigest()
    for path in (args.output, args.inventory):
        path.parent.mkdir(parents=True, exist_ok=True)
    args.asset_dir.mkdir(parents=True, exist_ok=True)
    for rom in inventory["roms"]:
        data = Path(rom["path"]).read_bytes()
        assert hashlib.sha256(data).hexdigest() == rom["sha256"]
        (args.asset_dir / rom["name"]).write_bytes(data)
    args.output.write_text(header)
    args.inventory.write_text(json.dumps(inventory, separators=(",", ":")) + "\n")
    print(
        json.dumps(
            dict(
                output=str(args.output),
                inventory=str(args.inventory),
                entries=len(entries),
                choices=len(commands),
                roms=len(inventory["roms"]),
                header_sha256=inventory["header_sha256"],
            )
        )
    )


if __name__ == "__main__":
    main()
