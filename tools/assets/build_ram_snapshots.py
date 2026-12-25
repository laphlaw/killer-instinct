#!/usr/bin/env python3
"""Build the 8 MiB RAM snapshots the asset tools read, from the ROM and disk image.

Each snapshot is the program image (build_program_image.py), plus the disk
loads the game makes before that moment, plus the few values its loaders
compute while loading. The program's own load tables give the sector, length
and address of every load. The fixed addresses its loaders use are checked
against the instructions that hold them, so a different program fails here
instead of producing wrong snapshots.

The snapshots replace RAM dumps that were captured by hand in MAME. They do not
hold what the game writes while it runs, such as animated palettes or the
state of a fight. The asset tools do not need that state: where a captured
snapshot holds some inside the data they read, they zero it.

Snapshots, all 0x88000000 to 0x887FFFFF:

  main           a fight, TJ Combo against Fulgore on Glacius
  selection      the character selection screen
  canyon         Canyon (stage 5) loaded for a fight
  reactor        Reactor (stage 20) loaded for a fight
  stage6..9      a fight starting on projected stages 6 to 9
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import tempfile

from build_program_image import PROGRAM_END, PROGRAM_SHA256, PROGRAM_START

ROOT = Path(__file__).resolve().parents[2]
BASE = PROGRAM_START
RAM_SIZE = 0x800000
SECTOR = 512
DISK_SIZE = 131076608

# Load tables in the program.
FIGHTER_TABLE = 0x8800D86C  # per character: sector, sectors, offset of the effects
STAGE_TABLE = 0x8800E22C  # per stage: address, sector, sectors, flags
MOVIE_TABLE = 0x8803D540  # entry 0 is the selection screen's file

# Fixed addresses the loaders use, each with the instructions that hold it
# (lui, then addiu or ori; None when the low half is zero).
LOADER_ADDRESSES = {
    "shared_bank": (0x88090100, 0x88000280, 0x88000290),
    "fighter_bank_1": (0x880B1400, 0x8800D7DC, 0x8800D7F0),
    "fighter_bank_2": (0x88331000, 0x8800D80C, 0x8800D814),
    "fighter_lookup_1": (0x88088DC8, 0x880106D8, 0x880106E4),
    "fighter_lookup_2": (0x88089408, 0x880106EC, 0x880106F4),
    "fighter_bank_pointers": (0x88090100, 0x8800D830, 0x8800D83C),
    "fighter_lookup_pointers": (0x88088D88, 0x880106FC, 0x88010704),
    "selection_file": (0x885A0000, 0x8802BEB8, None),
}
# The shared bank's sector and length are immediates of the call that loads
# it at power-on.
SHARED_BANK_SECTOR = (0xAAA, 0x88000288)
SHARED_BANK_SECTORS = (0x10A, 0x88000284)
# 0x8800D82C keeps each loaded fighter's effects address 0x44 bytes after its
# bank address, in the table at fighter_bank_pointers.
FIGHTER_EFFECT_POINTERS = 0x44
LOOKUP_ENTRIES = 200

# The selection screen decodes its backdrop (routine 0x8800C598) from the
# picture whose address follows the file's pointer table.
SELECTION_BACKDROP = 0x883A0000
SELECTION_BACKDROP_POINTER = 0x885A00EC
BACKDROP_BYTES = 320 * 240 * 2

TJ_COMBO, FULGORE = 2, 6
GLACIUS, CANYON, REACTOR = 3, 5, 20


def fighters(*characters):
    return [("fighter", character, slot) for slot, character in enumerate(characters, 1)]


SNAPSHOTS = {
    "main": [("shared_bank",), *fighters(TJ_COMBO, FULGORE), ("stage", GLACIUS)],
    "selection": [("shared_bank",), ("selection_file",), ("selection_backdrop",)],
    "canyon": [("shared_bank",), ("stage", CANYON)],
    "reactor": [("shared_bank",), ("stage", REACTOR)],
    # Stages 6 to 9 load over the selection screen's file, which still holds
    # the fall guard of stages 6 to 8.
    **{
        f"stage{stage}": [("shared_bank",), ("selection_file",), ("stage", stage)]
        for stage in range(6, 10)
    },
}


class Snapshot:
    def __init__(self, program, disk):
        self.ram = bytearray(RAM_SIZE)
        self.ram[: len(program)] = program
        self.disk = disk
        self.loads = []

    def word(self, address):
        return struct.unpack_from("<I", self.ram, address - BASE)[0]

    def set_word(self, address, value):
        struct.pack_into("<I", self.ram, address - BASE, value)

    def load(self, what, address, sector, sectors):
        """Copy whole sectors from the disk, as the game's disk reads do."""
        start, size = sector * SECTOR, sectors * SECTOR
        if start + size > len(self.disk) or address - BASE + size > RAM_SIZE:
            raise ValueError(f"{what}: {sectors} sectors at {sector:#x} do not fit")
        self.ram[address - BASE : address - BASE + size] = self.disk[start : start + size]
        self.loads.append(dict(what=what, address=address, sector=sector, sectors=sectors))
        return self.ram[address - BASE : address - BASE + size]


def immediate(program, high, low):
    """The 32-bit value a lui and an addiu or ori put together."""

    def instruction(address):
        return struct.unpack_from("<I", program, address - BASE)[0]

    upper = instruction(high)
    if upper >> 26 != 0x0F:
        raise ValueError(f"no lui at {high:#x}")
    value = (upper & 0xFFFF) << 16
    if low is not None:
        lower = instruction(low)
        if lower >> 26 == 0x09:  # addiu adds a signed half
            value += (lower & 0xFFFF) - ((lower & 0x8000) << 1)
        elif lower >> 26 == 0x0D:  # ori
            value |= lower & 0xFFFF
        else:
            raise ValueError(f"no addiu or ori at {low:#x}")
    return value & 0xFFFFFFFF


def check_loaders(program):
    """Check the fixed addresses and shared bank load against the program's code."""
    for name, (expected, high, low) in LOADER_ADDRESSES.items():
        found = immediate(program, high, low)
        if found != expected:
            raise ValueError(f"{name}: the code at {high:#x} holds {found:#x}, not {expected:#x}")
    for expected, address in (SHARED_BANK_SECTOR, SHARED_BANK_SECTORS):
        instruction = struct.unpack_from("<I", program, address - BASE)[0]
        if instruction >> 16 not in (0x2405, 0x2406) or instruction & 0xFFFF != expected:
            raise ValueError(f"the shared bank load at {address:#x} has changed")


def sprite_groups(snapshot, address, lookup):
    """Fill a 200-entry group lookup table as routine 0x880106D4 does.

    Every entry starts at the bank's first group; then each group in the
    chain claims the entry of its group number.
    """
    entries = [address] * LOOKUP_ENTRIES
    group = address
    while snapshot.word(group):
        entries[snapshot.ram[group - BASE]] = group
        group += snapshot.word(group + 4)
    struct.pack_into(f"<{LOOKUP_ENTRIES}I", snapshot.ram, lookup - BASE, *entries)


def load_fighter(snapshot, character, slot):
    """Load a character into a player slot and build its group lookups (0x8800D82C)."""
    bank = LOADER_ADDRESSES[f"fighter_bank_{slot}"][0]
    lookup = LOADER_ADDRESSES[f"fighter_lookup_{slot}"][0]
    index = character - 1
    sector, sectors, effects = struct.unpack_from(
        "<3I", snapshot.ram, FIGHTER_TABLE - BASE + 12 * index
    )
    snapshot.load(f"fighter {character}", bank, sector, sectors)
    pointers = LOADER_ADDRESSES["fighter_bank_pointers"][0] + 4 * index
    snapshot.set_word(pointers, bank)
    snapshot.set_word(pointers + FIGHTER_EFFECT_POINTERS, bank + effects)
    snapshot.set_word(LOADER_ADDRESSES["fighter_lookup_pointers"][0] + 4 * index, lookup)
    sprite_groups(snapshot, bank, lookup)
    sprite_groups(snapshot, bank + effects, lookup + 4 * LOOKUP_ENTRIES)


def load_stage(snapshot, stage):
    address, sector, sectors, _ = struct.unpack_from(
        "<4I", snapshot.ram, STAGE_TABLE - BASE + 16 * stage
    )
    snapshot.load(f"stage {stage}", address, sector, sectors)


def load_selection_file(snapshot):
    """Load the selection screen's file and relocate its pointer table.

    The file starts with file-relative words ended by 0xFFFFFFFF; the loader
    adds the load address to each.
    """
    address = LOADER_ADDRESSES["selection_file"][0]
    sector, sectors = struct.unpack_from("<2I", snapshot.ram, MOVIE_TABLE - BASE)
    data = snapshot.load("selection file", address, sector, sectors)
    for offset in range(0, len(data), 4):
        value = snapshot.word(address + offset)
        if value == 0xFFFFFFFF:
            return
        snapshot.set_word(address + offset, value + address)
    raise ValueError("the selection file's pointer table has no end")


def decode_selection_backdrop(snapshot):
    """Decode the run-length coded backdrop: count, then a big-endian colour."""
    source = snapshot.word(SELECTION_BACKDROP_POINTER) - BASE + 4
    pixels = bytearray()
    while len(pixels) < BACKDROP_BYTES:
        count, high, low = snapshot.ram[source : source + 3]
        source += 3
        pixels += bytes((low, high)) * (count + 1)
    del pixels[BACKDROP_BYTES:]
    snapshot.ram[SELECTION_BACKDROP - BASE : SELECTION_BACKDROP - BASE + len(pixels)] = pixels


def shared_bank(snapshot):
    snapshot.load(
        "shared bank",
        LOADER_ADDRESSES["shared_bank"][0],
        SHARED_BANK_SECTOR[0],
        SHARED_BANK_SECTORS[0],
    )


STEPS = {
    "shared_bank": shared_bank,
    "fighter": load_fighter,
    "stage": load_stage,
    "selection_file": load_selection_file,
    "selection_backdrop": decode_selection_backdrop,
}


def build(name, program, disk):
    snapshot = Snapshot(program, disk)
    for step, *arguments in SNAPSHOTS[name]:
        STEPS[step](snapshot, *arguments)
    return snapshot


def read_inputs(program_path, disk_path):
    program = program_path.read_bytes()
    if hashlib.sha256(program).hexdigest() != PROGRAM_SHA256:
        raise ValueError(f"{program_path} is not the v1.5d program image; rebuild it")
    assert len(program) == PROGRAM_END - PROGRAM_START
    disk = disk_path.read_bytes()
    if len(disk) != DISK_SIZE:
        raise ValueError(f"{disk_path} is {len(disk)} bytes, not the {DISK_SIZE} of kinst.raw")
    check_loaders(program)
    return program, disk


def write_atomically(path, data):
    with tempfile.NamedTemporaryFile(dir=path.parent, prefix=f".{path.name}.", delete=False) as f:
        f.write(data)
    os.replace(f.name, path)


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--program", type=Path, default=ROOT / "build/arcade/program.bin")
    parser.add_argument("--disk", type=Path, required=True, help="kinst.raw, from the CHD")
    parser.add_argument("--output", type=Path, default=ROOT / "build/arcade/ram")
    parser.add_argument("--only", nargs="+", choices=SNAPSHOTS, help="Build only these")
    args = parser.parse_args()
    try:
        program, disk = read_inputs(args.program, args.disk)
    except (OSError, ValueError) as error:
        parser.exit(2, f"{parser.prog}: error: {error}\n")
    args.output.mkdir(parents=True, exist_ok=True)
    report = {}
    for name in args.only or SNAPSHOTS:
        snapshot = build(name, program, disk)
        write_atomically(args.output / f"{name}.bin", snapshot.ram)
        report[name] = dict(sha256=hashlib.sha256(snapshot.ram).hexdigest(), loads=snapshot.loads)
    print(json.dumps(report))


if __name__ == "__main__":
    main()
