"""Check the native handoff without an SDK, emulator or private inputs."""

import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock
import wave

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
    @unittest.skipUnless(shutil.which("ffmpeg"), "requires FFmpeg")
    def test_portable_voice_bytes(self):
        tools = Path(__file__).resolve().parents[2] / "platform/n64/tools"
        with mock.patch.object(sys, "path", [str(tools), str(tools / "packaging"), *sys.path]):
            import cart64_fmv

        # Synthetic 24-bit stereo input exercises both resampling passes.
        with (
            tempfile.TemporaryDirectory() as directory,
            mock.patch.dict(os.environ, KI_NATIVE_HELPERS="test"),
        ):
            root = Path(directory)
            source = root / "input.wav"
            with wave.open(str(source), "wb") as audio:
                audio.setparams((2, 3, 44100, 0, "NONE", "not compressed"))
                audio.writeframes(hashlib.shake_256(b"voice resampling test").digest(6 * 4410))
            native.announcer.convert("combo-breaker", source, root, portable=True)
            output = root / "combo-breaker.adpcm"
            cart64_fmv.pack_combo_voice(root / "combo-breaker.wav", output, -9.25)
            self.assertEqual(
                hashlib.sha256(output.read_bytes()).hexdigest(),
                "95ed916d4e33bc21047f9e3290fbb71e7349f3e90d64011dd6dfc513e55f328e",
            )

    def test_build_time_includes_setup_and_publication(self):
        with (
            tempfile.TemporaryDirectory() as folder,
            mock.patch.object(sys, "argv", ["ki-build", "--assets", "."]),
            mock.patch.object(sys, "stdout", new_callable=io.StringIO) as output,
            mock.patch.dict(os.environ, KI_LINUX_SANDBOX="0"),
            mock.patch.object(native.time, "monotonic", return_value=10.0) as clock,
            mock.patch.object(native, "build") as build,
        ):
            rom = Path(folder) / "result.z64"

            def publish_rom(args, bundle):
                clock.return_value = 3733.9
                rom.write_bytes(b"complete rom")
                return rom

            build.side_effect = publish_rom
            native.main()
            self.assertEqual(
                output.getvalue(),
                f"Ready: {rom}\nSHA-256: {hashlib.sha256(b'complete rom').hexdigest()}\n"
                "Build time: 01:02:03 (hh:mm:ss)\n",
            )
            output.seek(0)
            output.truncate()
            os.environ["KI_LINUX_SANDBOX"] = "1"
            native.main()
            self.assertEqual(output.getvalue(), "")

    def test_windows_source_export_copies_symlink_targets(self):
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            archive = work / "source.tar"
            with tarfile.open(archive, "w") as source:
                link = tarfile.TarInfo("tools/alias.py")
                link.type = tarfile.SYMTYPE
                link.linkname = "sub/tool.py"
                source.addfile(link)
                target = tarfile.TarInfo("tools/sub/tool.py")
                target.size = 4
                source.addfile(target, io.BytesIO(b"test"))
            with (
                mock.patch.object(helpers, "os", SimpleNamespace(name="nt")),
                mock.patch.object(helpers.subprocess, "run"),
            ):
                helpers.export_source(work, "test")
            alias = work / "tools/alias.py"
            self.assertFalse(alias.is_symlink())
            self.assertEqual(alias.read_bytes(), b"test")
            self.assertFalse(archive.exists())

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
                include_menu=False,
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
