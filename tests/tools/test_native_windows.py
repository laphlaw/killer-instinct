"""Check Windows bootstrap pins, isolation and failure paths without private assets."""

import hashlib
import os
import sys
import tempfile
import unittest
from contextlib import ExitStack, redirect_stdout
from io import StringIO
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools/ki-builder"), str(ROOT)]
import native_build
import native_setup
from windows import bootstrap


class WindowsBootstrapTest(unittest.TestCase):
    @unittest.skipUnless(os.name == "nt", "requires Windows directory junctions")
    def test_spaced_profile_uses_temporary_make_paths_and_persistent_cache(self):
        with tempfile.TemporaryDirectory() as directory:
            cache = Path(directory).resolve() / "Test User" / "cache"
            cache.mkdir(parents=True)
            args = SimpleNamespace(cache=cache)
            with ExitStack() as stack:
                bootstrap.build_paths(args, stack, Path(os.environ["ProgramData"]))
                work = args.work_parent
                self.assertEqual(args.cache.resolve(), cache)
                self.assertEqual(native_setup.build_path(args.cache, args), work / "cache")
                (args.cache / "tool").write_bytes(b"cached")
            self.assertFalse(work.exists())
            self.assertEqual((cache / "tool").read_bytes(), b"cached")

    def test_lock_covers_sdk_and_python_packages(self):
        pins = {}
        for line in bootstrap.LOCK.read_text().splitlines():
            digest, url = line.split()
            name = url.rsplit("/", 1)[1]
            self.assertTrue(url.startswith("https://"))
            self.assertRegex(digest, "^[a-f0-9]{64}$")
            self.assertNotIn(name, pins)
            pins[name] = digest
        self.assertEqual(next(iter(pins)), "python.3.14.4.nupkg")
        self.assertIn("gcc-toolchain-mips64-win64.zip", pins)
        for repo, digest in native_setup.native_sdk.ARCHIVES.items():
            self.assertEqual(pins[native_setup.setup_n64.SOURCES[repo]], digest)
        requirements = (ROOT / "tools/assets/requirements.txt").read_text().splitlines()
        self.assertEqual(
            {
                line.lower().replace("==", "-") + "-cp314-cp314-win_amd64.whl"
                for line in requirements
                if "==" in line
            },
            {name for name in pins if name.endswith(".whl")},
        )

    def test_offline_requires_verified_download(self):
        with (
            tempfile.TemporaryDirectory() as folder,
            mock.patch.object(bootstrap.subprocess, "run") as run,
        ):
            downloads = Path(folder)
            digest = hashlib.sha256(b"good").hexdigest()
            url = "https://example.org/host.zip"
            with self.assertRaisesRegex(ValueError, "Missing host.zip"):
                bootstrap.fetch(downloads, digest, url, True)
            (downloads / digest).write_bytes(b"bad")
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
                bootstrap.fetch(downloads, digest, url, True)
            (downloads / digest).write_bytes(b"good")
            self.assertEqual(
                bootstrap.fetch(downloads, digest, url, True), ("host.zip", downloads / digest)
            )
            run.assert_not_called()

    def test_bad_download_never_published(self):
        def download(command, **kwargs):
            command[-2].write_bytes(b"bad")

        with (
            tempfile.TemporaryDirectory() as folder,
            mock.patch.dict(os.environ, SystemRoot="system"),
            mock.patch.object(bootstrap.subprocess, "run", side_effect=download),
            redirect_stdout(StringIO()),
        ):
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
                bootstrap.fetch(Path(folder), "0" * 64, "https://example.org/host.zip", False)
            self.assertEqual(list(Path(folder).iterdir()), [])

    def test_host_overrides_do_not_reach_build(self):
        with mock.patch.dict(
            os.environ,
            SystemRoot="system",
            PATH="stale",
            PROCESSOR_ARCHITECTURE="AMD64",
            CC="stale",
            PYTHONHOME="stale",
            N64_SDK_ROOT="stale",
        ):
            env = bootstrap.environment(Path("run"), Path("host"))
        self.assertNotIn("stale", env["PATH"])
        self.assertTrue({"CC", "PYTHONHOME", "N64_SDK_ROOT"}.isdisjoint(env))
        self.assertEqual(env["MSYSTEM"], "UCRT64")
        with mock.patch.dict(os.environ, env, clear=True):
            self.assertEqual(
                native_setup.native_helpers.host_environment()["PROCESSOR_ARCHITECTURE"], "AMD64"
            )
        self.assertEqual(
            env["PATH"].split(os.pathsep)[:2], [str(Path("run/tools")), str(Path("host/tools"))]
        )

    def test_locked_windows_setup_uses_private_sources_and_wheels(self):
        args = SimpleNamespace(
            cache=Path("cache"), toolchain=Path("host"), dist=Path("host/dist"), offline=False
        )
        with (
            mock.patch.object(native_setup, "check", return_value=("Windows", "x86_64")),
            mock.patch.object(native_setup, "uses_gcc16", return_value=True),
            mock.patch.object(native_setup.native_helpers, "revision", return_value="abc"),
            mock.patch.object(native_setup.native_helpers, "verify"),
            mock.patch.object(
                native_setup, "cached", side_effect=lambda path, *rest: path
            ) as cached,
            mock.patch.object(native_setup, "build_sdk") as sdk,
        ):
            installation = native_setup.prepare(args)
            self.assertEqual(installation.wheels, args.dist)
            self.assertEqual(
                [call.args[1] for call in cached.call_args_list], ["N64 SDK", "KI helpers"]
            )
            cached.call_args_list[0].args[3](Path("stage"))
            self.assertEqual(sdk.call_args.kwargs["dist"], args.dist)

    def test_msys_checksum_script_does_not_need_windows_executable_extension(self):
        with (
            tempfile.TemporaryDirectory() as directory,
            mock.patch.object(native_setup, "host", return_value=("Windows", "x86_64")),
            mock.patch.dict(os.environ, MSYSTEM="UCRT64"),
            mock.patch.object(
                native_setup.asset_setup, "check_tools", side_effect=lambda targets: []
            ),
            mock.patch.object(native_setup.native_helpers, "revision", return_value="abc"),
            mock.patch.object(native_setup.setup_n64, "check_toolchain"),
            mock.patch.object(
                native_setup.subprocess, "run", return_value=SimpleNamespace(returncode=0)
            ),
            mock.patch.object(
                native_setup.shutil,
                "which",
                side_effect=lambda name: None if name == "shasum" else name,
            ),
            redirect_stdout(StringIO()),
        ):
            base = Path(directory)
            args = SimpleNamespace(cache=base, toolchain=base, dist=base / "dist", work_parent=base)
            with self.assertRaisesRegex(ValueError, "Missing MSYS shasum"):
                native_setup.check(args)
            (base / "tools").mkdir()
            (base / "tools/shasum").touch()
            self.assertEqual(native_setup.check(args), ("Windows", "x86_64"))

    def test_bootstrap_time_included(self):
        with (
            tempfile.TemporaryDirectory() as folder,
            mock.patch.object(sys, "argv", ["ki-build", "--assets", folder]),
            mock.patch.object(native_build.time, "monotonic", side_effect=[10, 40]),
            mock.patch.object(native_build, "build", return_value=Path(__file__)),
            redirect_stdout(StringIO()) as output,
        ):
            prepare = mock.Mock()
            native_build.main(prepare_host=prepare, bootstrap_seconds=60)
            prepare.assert_called_once()
            self.assertIn("Build time: 00:01:30", output.getvalue())


if __name__ == "__main__":
    unittest.main()
