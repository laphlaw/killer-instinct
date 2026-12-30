"""Check the native handoff without an SDK, emulator or private inputs."""

import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/ki-builder"))
import native_build as native  # noqa: E402
import native_setup  # noqa: E402


helpers = native.native_helpers


def make_helpers(folder, sdk):
    folder.mkdir(parents=True)
    for name in (*helpers.PROGRAMS, helpers.LIBRARY):
        path = folder / name
        path.write_bytes(name.encode())
        path.chmod(0o755)
    for name in helpers.SDK_FILES:
        path = sdk / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(name.encode())
    manifest = helpers.identities(folder, "revision")
    manifest["compiler"] = "test"
    (folder / "manifest.json").write_text(json.dumps(manifest))


class NativeBuildTest(unittest.TestCase):
    def test_reject_mismatched_helpers(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory) / "helpers"
            sdk = Path(directory) / "sdk"
            with mock.patch.object(helpers, "sdk_common", return_value=sdk):
                make_helpers(folder, sdk)
                helpers.verify(folder, "revision")
                with self.assertRaisesRegex(ValueError, "revision"):
                    helpers.verify(folder, "other")
                (folder / "decode-ending").write_bytes(b"stale")
                with self.assertRaisesRegex(ValueError, "checksum"):
                    helpers.verify(folder, "revision")
                (folder / "decode-ending").unlink()
                with self.assertRaisesRegex(ValueError, "Prepare helpers"):
                    helpers.verify(folder, "revision")

    def test_timeline_validation(self):
        with mock.patch.object(sys, "path", sys.path.copy()):
            sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "platform/n64/tools"))
            import build_movie_cache as movies

        fields = "id asset segments frames cadence hold x y x1 y1 clear".split()
        scenes = [dict.fromkeys(fields, 1) for _ in range(38)]
        inventory = {"scenes": scenes, "lists": [[1]] * 11}
        movie = "00" * 32
        with self.assertRaisesRegex(ValueError, "unrecognized"):
            movies.frame_metadata("ending", inventory, movie)
        inventory["lists"][0] = [1] * 7
        with self.assertRaisesRegex(ValueError, "invalid ending route"):
            movies.frame_metadata("ending", inventory, movie)
        with self.assertRaisesRegex(ValueError, "scene count"):
            movies.frame_metadata("attract", inventory, movie)

    def test_voice_selection(self):
        voices = {"ultra-combo": "first", "combo-breaker": "second"}
        for slot in voices:
            one = {slot: voices[slot]}
            self.assertEqual(native.choose_voices(voices, slot), one)
            self.assertEqual(native.choose_voices(one, "auto"), one)
            with self.assertRaisesRegex(ValueError, "Missing recognized"):
                native.choose_voices(one, "both")
        self.assertEqual(native.choose_voices(voices, "none"), {})
        self.assertEqual(native.choose_voices(voices, "both"), voices)
        self.assertEqual(native.choose_voices({}, "auto"), {})

    def test_machine_settings_are_isolated(self):
        inherited = dict.fromkeys(
            ["ASSET_DIR", "ARCADE_ROM_DIR", "KI_LOCAL_CONFIG", "MAKEFLAGS", "N64_GAME_OUT"],
            "stale",
        )
        with mock.patch.dict(os.environ, inherited, N64_ANNOUNCER_DIR="stale"):
            env = native.environment(Path("work"), "original")
        self.assertTrue(inherited.keys().isdisjoint(env))
        self.assertEqual(env["N64_ANNOUNCER_DIR"], "")
        self.assertEqual(env["XDG_CONFIG_HOME"], "work/config")
        self.assertEqual(env["KI_BUILDER_YEAR"], "original")
        self.assertEqual(env["KI_BUILDER_VOICES"], "1")
        self.assertEqual(env["PIP_NO_INDEX"], "1")

    def test_check_before_replacing_previous_rom(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            wheels = root / "build/native-wheels"
            wheels.mkdir(parents=True)
            install = native_setup.Installation(
                root / "sdk", root / "gcc", root / "build/native-helpers", wheels
            )
            common = install.sdk / "src/libdragon/tools/common"
            disk = root / "kinst.zip"  # content detection permits arbitrary disk names
            disk.write_bytes(b"disk")
            chips = root / "chips"
            chips.write_bytes(b"chips")
            args = SimpleNamespace(
                assets=root,
                output=root,
                voices="none",
                year="2025",
                target="everdrive",
                ares=root / "ares",
            )
            destination = root / "Killer-Instinct-ED-v2.5.z64"
            destination.write_bytes(b"previous")
            checked = []

            def command(cmd, *, cwd, check, env=None):
                self.assertTrue(check)
                if cmd[0] == "git":
                    cmd[cmd.index("-o") + 1].touch()
                elif "tools/assets/setup.py" in cmd:
                    self.assertEqual((cwd / "inputs/disk").read_bytes(), b"disk")
                    self.assertEqual((cwd / "inputs/kinst.zip").read_bytes(), b"chips")
                    self.assertEqual(env["KI_BUILDER_YEAR"], "2025")
                    self.assertEqual(Path(env["KI_NATIVE_HELPERS"]), cwd / "helpers")
                    self.assertEqual(env["PIP_FIND_LINKS"], wheels.as_uri())
                    self.assertEqual(env["N64_SDK_ROOT"], install.sdk.as_posix())
                    self.assertEqual(env["N64_GCCPREFIX"], install.compiler.as_posix())
                    helpers.verify(cwd / "helpers", "revision")
                elif cmd[0] == "gmake":
                    self.assertIn("N64_EVERDRIVE_V25=1", cmd)
                    game = cwd / "build/n64-game"
                    game.mkdir(parents=True)
                    (game / destination.name).write_bytes(b"new")
                elif "platform/n64/tools/report_size.py" in cmd:
                    self.assertEqual(destination.read_bytes(), b"previous")
                    self.assertEqual(cmd[cmd.index("--elf") + 1].name, "Killer-Instinct.elf")
                    checked.append(cwd)
                    if len(checked) == 1:
                        logs = cwd / "build/n64"
                        logs.mkdir()
                        (logs / "size-42-ares-stderr.log").write_text("boot failed")
                        raise subprocess.CalledProcessError(1, cmd)

            with (
                mock.patch.object(native, "ROOT", root),
                mock.patch.object(helpers, "revision", return_value="revision"),
                mock.patch.object(helpers, "sdk_common", return_value=common),
                mock.patch.object(native_setup, "prepare", return_value=install),
                mock.patch.dict(os.environ, N64_SDK_ROOT="old", N64_GCCPREFIX="old"),
                mock.patch.object(native.shutil, "which", return_value="gmake"),
                mock.patch.object(native.asset_folder, "Selection") as selection,
                mock.patch.object(subprocess, "run", side_effect=command),
            ):
                make_helpers(install.helpers, common)
                selection.return_value.arcade = [chips, disk]
                with mock.patch("sys.stderr", new_callable=io.StringIO) as errors:
                    with self.assertRaises(subprocess.CalledProcessError):
                        native.build(args)
                    self.assertIn("boot failed", errors.getvalue())
                self.assertEqual(destination.read_bytes(), b"previous")
                self.assertEqual(native.build(args), destination)
                self.assertEqual(destination.read_bytes(), b"new")
                self.assertEqual(len(set(checked)), 2)
                self.assertFalse(any(path.exists() for path in checked))


if __name__ == "__main__":
    unittest.main()
