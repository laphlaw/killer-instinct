#!/usr/bin/env python3
"""Check how tools/assets/setup.py recognizes the user's arcade files.

The real ROMs are not available here, so the tests swap in small stand-in files
and their hashes.
"""

import hashlib
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest import mock
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/assets"))

import setup  # noqa: E402

BOOT = b"boot rom v1.5d"
SOUND = b"sound rom u10"
OLDER = b"boot rom v1.4"
DISK = b"disk image" * 4


def sha1(data):
    return hashlib.sha1(data).hexdigest()


def chd_header(data_sha1, chd_sha1):
    header = bytearray(124)
    header[:8] = b"MComprHD"
    struct.pack_into(">II", header, 8, 124, 5)
    header[64:84] = bytes.fromhex(data_sha1)
    header[84:104] = bytes.fromhex(chd_sha1)
    return bytes(header)


class N64MovieTest(unittest.TestCase):
    def test_partial_or_mismatched_streams_need_encoding(self):
        def record(data):
            return {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}

        catalog = {
            "ending_metadata": record(b"meta"),
            "budget_modes": {"6.25": {"clips": {"selection-04": 32}}},
            "clips": [
                {"id": "selection-04", "encodes": {"32": record(b"movie")}},
                {"id": "ending-00", "mpeg1": record(b"end")},
            ],
        }
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            self.assertFalse(setup.n64_streams_ready(directory, catalog))
            (directory / "ending-metadata.bin").write_bytes(b"meta")
            clip = directory / "selection-04.h264"
            clip.write_bytes(b"movie")
            self.assertFalse(setup.n64_streams_ready(directory, catalog))
            (directory / "ending-00.m1v").write_bytes(b"end")
            self.assertTrue(setup.n64_streams_ready(directory, catalog))
            clip.write_bytes(b"stale")
            self.assertFalse(setup.n64_streams_ready(directory, catalog))


class IdentifyTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        roms = {setup.BOOT_ROM: sha1(BOOT), "u10-l1": sha1(SOUND)}
        descriptions = {setup.BOOT_ROM: "the v1.5d boot ROM", "u10-l1": "a sound ROM"}
        others = {sha1(OLDER): "Killer Instinct v1.4 (ki-l14.u98)"}
        for patch in (
            mock.patch.object(setup, "ROMS", roms),
            mock.patch.object(setup, "DESCRIPTIONS", descriptions),
            mock.patch.object(setup.build_program_image, "OTHER_ROMS", others),
            mock.patch.object(setup, "DISK_BYTES", len(DISK)),
            mock.patch.object(setup, "DISK_SHA1", sha1(DISK)),
        ):
            patch.start()
            self.addCleanup(patch.stop)

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, name, data):
        (self.dir / name).write_bytes(data)

    def test_files_are_found_by_contents_under_any_name(self):
        self.write("boot.bin", BOOT)
        with zipfile.ZipFile(self.dir / "kinst.zip", "w") as archive:
            archive.writestr("sound/whatever", SOUND)
        self.write("disk.img", DISK)
        found, disk = setup.identify(self.dir)
        self.assertEqual(found[setup.BOOT_ROM].read(), BOOT)
        self.assertEqual(found["u10-l1"].read(), SOUND)
        self.assertEqual(disk[0], "raw")

    def test_a_chd_is_recognized_by_its_header(self):
        self.write("boot.bin", BOOT)
        self.write("u10-l1", SOUND)
        self.write("kinst.chd", chd_header(sha1(DISK), "11" * 20))
        _, disk = setup.identify(self.dir)
        self.assertEqual(disk, ("chd", self.dir / "kinst.chd"))

    def test_problems_name_the_file_and_the_version(self):
        self.write("ki-l14.u98", OLDER)
        self.write("u10-l1", b"damaged")
        self.write("kinst.chd", chd_header("22" * 20, "33" * 20))
        with self.assertRaises(setup.SetupError) as raised:
            setup.identify(self.dir)
        message = str(raised.exception)
        self.assertIn(f"Missing {setup.BOOT_ROM}", message)
        self.assertIn("ki-l14.u98 is Killer Instinct v1.4", message)
        self.assertIn("needs v1.5d", message)
        self.assertIn(f"u10-l1 has that name but SHA-1 {sha1(b'damaged')}", message)
        self.assertIn("kinst.chd holds a different disk (CHD SHA-1 " + "33" * 20, message)

    def test_v4_chd_headers_give_the_data_hash(self):
        header = bytearray(108)
        header[:8] = b"MComprHD"
        struct.pack_into(">II", header, 8, 108, 4)
        header[48:68] = bytes.fromhex("44" * 20)
        header[88:108] = bytes.fromhex("55" * 20)
        self.assertEqual(setup.chd_hashes(bytes(header)), ("55" * 20, "44" * 20))
        self.assertIsNone(setup.chd_hashes(b"not a chd" * 20))


KI2_BOOT = b"ki2 boot rom v1.4"
KI2_SOUND = b"ki2 sound rom u10"
KI2_DISK = b"ki2 disk image" * 4


class IdentifyKi2Test(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        ki2 = setup.build_ki2_stage_pack
        roms = {ki2.BOOT_ROM: sha1(KI2_BOOT), "ki2_l1.u10": sha1(KI2_SOUND)}
        for patch in (
            mock.patch.object(ki2, "ROMS", roms),
            mock.patch.object(ki2, "DISK_BYTES", len(KI2_DISK)),
            mock.patch.object(ki2, "DISK_SHA1", sha1(KI2_DISK)),
        ):
            patch.start()
            self.addCleanup(patch.stop)

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, name, data):
        (self.dir / name).write_bytes(data)

    def test_ki2_files_are_found_by_contents(self):
        self.write("boot", KI2_BOOT)
        self.write("sound", KI2_SOUND)
        self.write("kinst2.chd", chd_header(sha1(KI2_DISK), "44" * 20))
        found, disk = setup.identify_ki2(self.dir)
        self.assertEqual(found[setup.build_ki2_stage_pack.BOOT_ROM].read(), KI2_BOOT)
        self.assertEqual(disk, ("chd", self.dir / "kinst2.chd"))

    def test_ki2_problems_name_the_option_and_the_missing_files(self):
        self.write("ki2_l1.u10", b"damaged")
        with self.assertRaises(setup.SetupError) as raised:
            setup.identify_ki2(self.dir)
        message = str(raised.exception)
        self.assertIn("--ki2-rom-dir", message)
        self.assertIn(f"Missing {setup.build_ki2_stage_pack.BOOT_ROM}", message)
        self.assertIn(f"ki2_l1.u10 has that name but SHA-1 {sha1(b'damaged')}", message)
        self.assertIn("Killer Instinct 2 hard disk", message)


if __name__ == "__main__":
    unittest.main()
