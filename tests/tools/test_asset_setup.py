#!/usr/bin/env python3
"""Check how tools/assets/setup.py recognizes the user's arcade files.

The real ROMs are not available here, so the tests swap in small stand-in files
and their hashes.
"""

from contextlib import redirect_stdout
import hashlib
import io
from pathlib import Path, PureWindowsPath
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


class AssetDirectoryTest(unittest.TestCase):
    def test_msys_make_paths(self):
        root = PureWindowsPath("C:/ki")
        with (
            mock.patch.object(setup, "ROOT", root),
            mock.patch.object(setup, "STAGED", root / "build/arcade/kinst"),
            mock.patch.object(setup.os, "name", "nt"),
            mock.patch.object(setup.shutil, "which", return_value=None),
            mock.patch.object(setup.subprocess, "check_output", return_value="/c/ki\n"),
            mock.patch.object(setup.subprocess, "run") as run,
            redirect_stdout(io.StringIO()),
        ):
            setup.run_make([str(root / "assets/test"), f"ARCADE_DISK={root / 'disk'}"], {})
            self.assertEqual(
                run.call_args.args[0], ["make", "/c/ki/assets/test", "ARCADE_DISK=/c/ki/disk"]
            )
            self.assertEqual(
                run.call_args.kwargs["env"]["ARCADE_ROM_DIR"], "/c/ki/build/arcade/kinst"
            )

    def test_one_folder_for_arcade_and_optional_packs(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve() / "KI Assets"
            (root / "ki2").mkdir(parents=True)
            with (
                mock.patch.dict(setup.os.environ, {"ASSET_DIR": str(root)}),
                mock.patch.object(sys, "argv", ["setup.py", "--check"]),
                mock.patch.object(setup, "identify", return_value=({}, ("chd", None))) as arcade,
                mock.patch.object(setup, "identify_ki2", return_value=({}, ("chd", None))) as ki2,
                mock.patch.object(setup, "check_tools", return_value=[]),
                mock.patch.object(setup, "gaps", return_value=[]),
                mock.patch.object(setup, "make_packs") as packs,
                redirect_stdout(io.StringIO()),
            ):
                setup.main()
                arcade.assert_called_once_with(root, inventory=({}, {}, []))
                packs.assert_called_once_with([root], check=True, n64_only=False)
                ki2.assert_not_called()
                (root / "ki2/kinst2.zip").touch()
                setup.main()
                ki2.assert_called_once_with(root / "ki2", inventory=None)
                sys.argv.extend(["--target", "n64", "--rom-dir", tmp, "--ki2013-dir", tmp])
                setup.main()
                arcade.assert_called_with(Path(tmp).resolve(), inventory=mock.ANY)
                packs.assert_called_with([Path(tmp).resolve()], check=True, n64_only=True)
                self.assertEqual(ki2.call_count, 1)


class AudioSummaryTest(unittest.TestCase):
    def summary(self, results, targets):
        output = io.StringIO()
        with redirect_stdout(output):
            setup.audio_summary(results, targets)
        return output.getvalue()

    def test_n64_calls_are_independent_of_desktop_pack(self):
        voices = mock.Mock(pack="voices/ki-enhanced", status="missing", total=51, missing=[1])
        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.object(setup, "ROOT", Path(tmp)),
            mock.patch.dict(setup.os.environ, {"N64_ANNOUNCER_DIR": ""}),
        ):
            audio = Path(tmp) / "assets/generated/audio"
            audio.mkdir(parents=True)
            (audio / "ultra-combo.wav").touch()
            log = self.summary([voices], ("n64",))
            self.assertNotIn("Desktop", log)
            self.assertIn("Ultra: found", log)
            self.assertIn("Combo Breaker: not found (using arcade audio)", log)

    def test_required_override_does_not_promise_fallback(self):
        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.dict(setup.os.environ, {"N64_ANNOUNCER_DIR": tmp}),
        ):
            (Path(tmp) / "combo-breaker.wav").touch()
            log = self.summary([], ("n64",))
            self.assertIn("Ultra: not found (required in", log)
            self.assertIn("Combo Breaker: found", log)

    def test_n64_only_skips_soundtrack(self):
        with tempfile.TemporaryDirectory() as tmp:
            argv = [
                "setup.py",
                "--target",
                "n64",
                "--check",
                "--rom-dir",
                tmp,
                "--ki2013-dir",
                tmp,
                "--soundtrack-dir",
                str(Path(tmp) / "unused"),
            ]
            output = io.StringIO()
            with (
                mock.patch.object(sys, "argv", argv),
                mock.patch.object(setup, "identify", return_value=({}, ("chd", None))),
                mock.patch.object(setup, "check_tools", return_value=[]),
                mock.patch.object(setup, "gaps", return_value=[]),
                mock.patch.object(setup.build_packs, "find_by_sound") as music,
                redirect_stdout(output),
            ):
                setup.main()
            music.assert_not_called()
            self.assertNotIn("music/ki-enhanced", output.getvalue())
            self.assertIn("voices/ki-enhanced", output.getvalue())
            manifests = setup.build_packs.load_manifests(setup.build_packs.CONTENT, n64_only=True)
            self.assertEqual([m["pack"] for _, m in manifests], ["voices/ki-enhanced"])
            self.assertEqual(
                {e["source"]["name"] for e in manifests[0][1]["files"]},
                {"ANN_ComboUltra_1.wav", "ANN_ComboBreaker.wav"},
            )

    def test_music_and_desktop_pack_status(self):
        music = mock.Mock(pack="music/ki-enhanced", status="partial", total=3, missing=[1])
        voices = mock.Mock(pack="voices/ki-enhanced", status="missing", total=3, missing=[1])
        log = self.summary([music, voices], ("desktop",))
        self.assertIn("Enhanced music: found 2 of 3 recordings", log)
        self.assertIn("Desktop announcer: complete pack not found", log)
        self.assertNotIn("N64", log)
        music.status, music.missing = "missing", [1, 2, 3]
        voices.status, voices.missing = "present", []
        log = self.summary([music, voices], ("desktop",))
        self.assertIn("Enhanced music: not found (using arcade audio)", log)
        self.assertIn("Desktop announcer: found", log)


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

    def test_unreadable_required_member_is_still_reported_missing(self):
        path = self.dir / "kinst.zip"
        with zipfile.ZipFile(path, "w") as archive:
            archive.writestr("u10-l1", SOUND)
            archive.writestr(setup.BOOT_ROM, BOOT)
        path.write_bytes(path.read_bytes().replace(SOUND, b"x" * len(SOUND)))
        self.write("disk.img", DISK)
        with (
            mock.patch.object(sys, "stderr", new_callable=io.StringIO) as warnings,
            self.assertRaisesRegex(setup.SetupError, "Missing u10-l1"),
        ):
            setup.identify(self.dir)
        self.assertIn("kinst.zip:u10-l1", warnings.getvalue())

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

    def test_shared_folder_finds_nested_ki2_set_without_folder_names(self):
        (self.dir / "other").mkdir()
        with zipfile.ZipFile(self.dir / "other/set.zip", "w") as archive:
            archive.writestr("boot", KI2_BOOT)
            archive.writestr("sound", KI2_SOUND)
        self.write("disk", chd_header(sha1(KI2_DISK), "44" * 20))
        with (
            mock.patch.dict(setup.os.environ, {"ASSET_DIR": str(self.dir)}),
            mock.patch.object(sys, "argv", ["setup.py", "--check", "--target", "desktop"]),
            mock.patch.object(setup, "identify", return_value=({}, ("chd", None))),
            mock.patch.object(setup, "scan", wraps=setup.scan) as scan,
            mock.patch.object(setup, "check_tools", return_value=[]),
            mock.patch.object(setup, "gaps", return_value=[]),
            mock.patch.object(setup, "make_packs"),
            redirect_stdout(io.StringIO()) as output,
        ):
            setup.main()
        scan.assert_called_once_with(self.dir.resolve())
        self.assertIn("found all 2 KI2 ROMs and the disk (chd)", output.getvalue())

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
