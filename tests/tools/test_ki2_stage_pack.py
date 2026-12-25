#!/usr/bin/env python3
"""Check the KI2 stage pack builder's input checks and the private-output rule.

With KI2_ROM_DIR naming a kinst2 folder and build/arcade/kinst2.raw present
(setup.py --ki2-rom-dir makes it), also rebuild the RAM and check its hash.
"""

import os
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/assets"))
sys.path.insert(0, str(ROOT / "tools"))

import build_ki2_stage_pack as ki2  # noqa: E402
from private_output import is_private, require_private  # noqa: E402


class PrivateOutputTests(unittest.TestCase):
    def test_ignored_folders_and_outside_paths_are_private(self):
        for path in (
            ROOT / "build/arcade/ki2/ram.bin",
            ROOT / "assets/generated/x.bin",
            ROOT / "content/packs/stages/ki2/assets",
            ROOT / "content/packs/music/ki2/assets/a.wav",
            Path(tempfile.gettempdir()) / "x.bin",
        ):
            self.assertTrue(is_private(path), path)

    def test_tracked_folders_are_refused(self):
        for path in (
            ROOT / "content/packs/stages/ki2/pack.json",
            ROOT / "content/packs/stages/ki2",
            ROOT / "tools/assets/x.bin",
            ROOT / "x.bin",
        ):
            self.assertFalse(is_private(path), path)
        with self.assertRaisesRegex(ValueError, "must stay out of Git"):
            require_private(ROOT / "tools/x.bin", "The test output")


class InputTests(unittest.TestCase):
    def test_another_boot_rom_is_refused(self):
        with self.assertRaisesRegex(ki2.InputError, "not the Killer Instinct 2 v1.4 boot ROM"):
            ki2.build_ram(b"not a boot rom", Path(os.devnull))

    def test_every_pack_file_is_checked(self):
        files = ki2.expected_files()
        self.assertEqual(len(files), 20)
        self.assertTrue(all(path.is_relative_to(ki2.ASSETS) for path in files))


ROM_DIR = os.environ.get("KI2_ROM_DIR")
DISK = ROOT / "build/arcade/kinst2.raw"


@unittest.skipUnless(ROM_DIR and DISK.is_file(), "needs KI2_ROM_DIR and build/arcade/kinst2.raw")
class RealRamTest(unittest.TestCase):
    def test_rebuilt_ram_has_the_expected_hash(self):
        # build_ram raises InputError unless the result has RAM_SHA256.
        ram = ki2.build_ram((Path(ROM_DIR) / ki2.BOOT_ROM).read_bytes(), DISK)
        self.assertEqual(len(ram), ki2.RAM_SIZE)


if __name__ == "__main__":
    unittest.main()
