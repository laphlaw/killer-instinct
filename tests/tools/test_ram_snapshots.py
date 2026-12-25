#!/usr/bin/env python3
"""Check the RAM snapshot builder's load steps on made-up program and disk bytes.

With the program image in build/arcade and kinst.raw in ARCADE_REFERENCE_DIR,
also build the real snapshots and check their hashes.
"""

import hashlib
import os
from pathlib import Path
import struct
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/assets"))
sys.path.insert(0, str(ROOT / "tools"))

import arcade_ram
import build_ram_snapshots as snapshots

BASE = snapshots.BASE
# Built from the v1.5d program image and kinst.raw.
SNAPSHOT_SHA256 = {
    "main": "a5c7a77198214f02e4944a03624d63a8cf86adcf7b889d8ffdb2a511bb068b2e",
    "selection": "18aa0dedb5b7fe9cbada5e632ac4fb3dbbb64057001c1531e5cb32ba6376f234",
    "canyon": "b0847913f2c1a5ab6e31992c0eca5ecec8bcf99863a38ea6c159b37e010ee7de",
    "reactor": "50a8b24e96d183c300dd93dfc5145315a5d4254772d0a4f279a80f1a5239fec2",
    "stage6": "c5274a81e5561ee388b7d486306b5cc2965a2ded583d0d7e20cc0eb6f358297c",
    "stage7": "baeb44d94dd1c474d4b54d3d64e907a38fee50cc0ad1f3cce9326f54841c463c",
    "stage8": "938b791de9af2b497dba20ab3e906936db3b4e078d272bba33de21f814318e84",
    "stage9": "175a179d3cdee83d3e6b8f4d65cbb4f00516cff92f9a5b43c719d540d30fe6b8",
}


def snapshot(disk=b""):
    return snapshots.Snapshot(bytes(0x849F4), disk)


class LoadStepTests(unittest.TestCase):
    def test_immediates_join_lui_with_signed_addiu_or_ori(self):
        program = bytearray(0x100)
        struct.pack_into(
            "<4I",
            program,
            0,
            0x3C068809,  # lui a2, 0x8809
            0x24C68DC8,  # addiu a2, a2, -0x7238
            0x3C08880B,  # lui t0, 0x880b
            0x35081400,  # ori t0, t0, 0x1400
        )
        self.assertEqual(snapshots.immediate(program, BASE, BASE + 4), 0x88088DC8)
        self.assertEqual(snapshots.immediate(program, BASE + 8, BASE + 12), 0x880B1400)
        self.assertEqual(snapshots.immediate(program, BASE + 8, None), 0x880B0000)
        with self.assertRaisesRegex(ValueError, "no lui"):
            snapshots.immediate(program, BASE + 4, None)

    def test_group_lookup_defaults_to_the_first_group(self):
        ram = snapshot()
        bank, lookup = 0x88100000, 0x88200000
        offset = bank - BASE
        for group, size in ((0, 16), (7, 24), (3, 8)):
            struct.pack_into("<BBBBI", ram.ram, offset, group, 0, 1, 0, size)
            offset += size
        snapshots.sprite_groups(ram, bank, lookup)
        entries = struct.unpack_from("<200I", ram.ram, lookup - BASE)
        self.assertEqual(entries[7], bank + 16)
        self.assertEqual(entries[3], bank + 40)
        self.assertEqual({entries[i] for i in range(200) if i not in (3, 7)}, {bank})

    def test_selection_file_pointers_are_relocated_up_to_the_end_marker(self):
        file = struct.pack("<4I", 0x10, 0x20, 0xFFFFFFFF, 0x30)
        disk = bytes(512 * 3) + file + bytes(512 - len(file))
        ram = snapshot(disk)
        struct.pack_into("<2I", ram.ram, snapshots.MOVIE_TABLE - BASE, 3, 1)
        snapshots.load_selection_file(ram)
        address = snapshots.LOADER_ADDRESSES["selection_file"][0]
        self.assertEqual(
            struct.unpack_from("<4I", ram.ram, address - BASE),
            (address + 0x10, address + 0x20, 0xFFFFFFFF, 0x30),
        )
        self.assertEqual(ram.loads[0]["sector"], 3)

    def test_backdrop_runs_hold_a_count_and_a_big_endian_colour(self):
        ram = snapshot()
        picture = 0x88500000
        ram.set_word(snapshots.SELECTION_BACKDROP_POINTER, picture)
        runs = bytes((255, 0x12, 0x34)) * 300 + bytes((0, 0x56, 0x78))
        ram.ram[picture - BASE + 4 : picture - BASE + 4 + len(runs)] = runs
        snapshots.decode_selection_backdrop(ram)
        start = snapshots.SELECTION_BACKDROP - BASE
        backdrop = ram.ram[start : start + snapshots.BACKDROP_BYTES]
        self.assertEqual(backdrop, b"\x34\x12" * (snapshots.BACKDROP_BYTES // 2))

    def test_a_load_past_the_end_of_the_disk_fails(self):
        with self.assertRaisesRegex(ValueError, "do not fit"):
            snapshot(bytes(512)).load("test", 0x88100000, 0, 2)


def private_inputs():
    program = arcade_ram.ROOT / "build/arcade/program.bin"
    reference = os.environ.get("ARCADE_REFERENCE_DIR")
    disk = Path(reference).expanduser() / "kinst.raw" if reference else None
    if program.is_file() and disk and disk.is_file():
        return program, disk
    return None


@unittest.skipIf(
    private_inputs() is None, "needs build/arcade/program.bin and kinst.raw in ARCADE_REFERENCE_DIR"
)
class SnapshotTests(unittest.TestCase):
    def test_snapshots_match_v15d(self):
        program, disk = snapshots.read_inputs(*private_inputs())
        for name, expected in SNAPSHOT_SHA256.items():
            with self.subTest(name):
                ram = snapshots.build(name, program, disk).ram
                self.assertEqual(hashlib.sha256(ram).hexdigest(), expected)
        self.assertIn(SNAPSHOT_SHA256["main"], arcade_ram.MAIN_SHA256)
        self.assertIn(SNAPSHOT_SHA256["selection"], arcade_ram.SELECTION_SHA256)


if __name__ == "__main__":
    unittest.main()
