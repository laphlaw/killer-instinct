"""Test Mac tool isolation without downloads or game data."""

import os
import platform
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
BUILDER = ROOT / "tools/ki-builder"
sys.path[:0] = [str(BUILDER), str(ROOT)]
import mac_tools
import native_setup


class MacToolsTest(unittest.TestCase):
    @unittest.skipUnless(sys.platform == "darwin", "requires Mac launcher")
    def test_empty_cache_preflight_rejects_missing_toolchain(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            result = subprocess.run(
                [
                    "/bin/sh",
                    ROOT / "ki-build",
                    "--check",
                    "--offline",
                    "--cache",
                    root,
                    "--toolchain",
                    root / "missing",
                ],
                capture_output=True,
                text=True,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Missing N64 compiler", result.stderr)
            self.assertEqual(list(root.iterdir()), [])

    def test_homebrew_does_not_supply_python_or_ffmpeg(self):
        with (
            tempfile.TemporaryDirectory() as directory,
            mock.patch.object(mac_tools, "prefix", return_value=Path(directory)),
            mock.patch.object(mac_tools.shutil, "which", return_value="/bin/brew"),
        ):
            command = mac_tools.install_command()
            self.assertIn("pkgconf", command)
            self.assertFalse(any(arg.startswith(("python", "ffmpeg")) for arg in command))

    def test_private_encoder_cache(self):
        def create(directory):
            directory.mkdir()
            binary = directory / "ffmpeg"
            binary.write_bytes(b"encoder")
            binary.chmod(0o755)

        with (
            tempfile.TemporaryDirectory() as directory,
            mock.patch.object(native_setup, "build_mac_media", side_effect=create) as build,
        ):
            cache = Path(directory)
            recipe = cache / "recipe"
            recipe.write_text("first")
            with mock.patch.object(native_setup, "MAC_MEDIA", recipe):
                with self.assertRaisesRegex(ValueError, "Missing cached FFmpeg"):
                    native_setup.mac_media(cache, offline=True)
                path = native_setup.mac_media(cache, offline=False)
                self.assertEqual(native_setup.mac_media(cache, offline=True), path)
                (path / "ffmpeg").write_bytes(b"changed")
                with self.assertRaisesRegex(ValueError, "Damaged FFmpeg"):
                    native_setup.mac_media(cache, offline=True)
                recipe.write_text("second")
                with self.assertRaisesRegex(ValueError, "Missing cached FFmpeg"):
                    native_setup.mac_media(cache, offline=True)
                build.assert_called_once()

    @unittest.skipUnless(sys.platform == "darwin", "requires Mac launcher")
    def test_missing_or_corrupt_python_never_uses_host(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            python = root / "python3"
            python.write_text("#!/bin/sh\nexit 42\n")
            python.chmod(0o755)
            machine = platform.machine()
            script = (BUILDER / "macos/bootstrap.sh").read_text()
            digest = re.search(rf"machine={machine}\s+arch=\S+\s+hash=([a-f0-9]+)", script)[1]
            archive = root / f"darwin-{machine}/downloads/{digest}.tar.gz"
            for error in ("Missing cached Mac Python", "Mac Python SHA-256 mismatch"):
                result = subprocess.run(
                    ["/bin/sh", ROOT / "ki-build", "--setup", "--cache", root, "--offline"],
                    env=dict(os.environ, PATH=str(root), PYTHONHOME="/invalid"),
                    check=False,
                    text=True,
                    capture_output=True,
                )
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertIn(error, result.stderr)
                if not archive.exists():
                    archive.parent.mkdir(parents=True, exist_ok=True)
                    archive.write_bytes(b"wrong")
