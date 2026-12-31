"""Check the checkout CLI without downloading or compiling anything."""

from concurrent.futures import ThreadPoolExecutor
from contextlib import redirect_stdout
import hashlib
from io import StringIO
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from threading import Event
from types import SimpleNamespace
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools/ki-builder"), str(ROOT)]
import native_build  # noqa: E402
import native_setup as setup  # noqa: E402


class NativeSetupTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.cache = Path(folder.name) / "cache"
        self.args = SimpleNamespace(cache=self.cache, toolchain=None, offline=False)

    def test_host_selection(self):
        for system, machine, expected in (
            ("Darwin", "arm64", ("Darwin", "arm64")),
            ("Linux", "aarch64", ("Linux", "arm64")),
            ("Windows", "AMD64", ("Windows", "x86_64")),
            ("MINGW64_NT", "x86_64", ("Windows", "x86_64")),
            ("Linux", "i686", None),
        ):
            with (
                self.subTest(system=system, cpu=machine),
                mock.patch.object(setup.platform, "system", return_value=system),
                mock.patch.object(setup.platform, "machine", return_value=machine),
            ):
                if expected:
                    self.assertEqual(setup.host(), expected)
                else:
                    with self.assertRaisesRegex(ValueError, "Unsupported"):
                        setup.host()

    def test_check_is_read_only(self):
        with (
            mock.patch.object(sys, "argv", ["ki-build", "--cache", str(self.cache), "--check"]),
            mock.patch.object(setup, "check") as check,
            mock.patch.object(setup, "prepare") as prepare,
            mock.patch.object(native_build.asset_folder, "Selection") as select,
            redirect_stdout(StringIO()),
        ):
            native_build.main()
            check.assert_called_once()
            prepare.assert_not_called()
            select.assert_not_called()
            self.assertFalse(self.cache.exists())

    def test_windows_preflight(self):
        with (
            mock.patch.object(setup, "host", return_value=("Windows", "x86_64")),
            mock.patch.dict(os.environ, MSYSTEM=""),
            mock.patch.object(setup.asset_setup, "check_tools", return_value=[]),
            mock.patch.object(setup.shutil, "which", return_value="/bin/test"),
            redirect_stdout(StringIO()),
        ):
            with self.assertRaisesRegex(ValueError, r"(?s)UCRT64.*--toolchain"):
                setup.check(self.args)
            self.assertFalse(self.cache.exists())

    def test_reuse_and_damage(self):
        def create(dest):
            dest.mkdir()
            (dest / "tool").write_bytes(b"local")

        install = mock.Mock(side_effect=create)
        with self.assertRaisesRegex(ValueError, "Missing cached"):
            setup.cached(self.cache, "test", True, install)
        self.assertFalse(self.cache.exists())
        setup.cached(self.cache, "test", False, install)
        self.assertEqual(setup.cached(self.cache, "test", True, install), self.cache)
        (self.cache / "tool").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "Damaged"):
            setup.cached(self.cache, "test", False, install)
        (self.cache / "receipt.json").write_text("{")
        with self.assertRaisesRegex(ValueError, "Damaged"):
            setup.cached(self.cache, "test", True, install)
        install.assert_called_once()

    def test_explicit_compiler_checked_before_setup(self):
        self.args.toolchain = self.cache
        with (
            mock.patch.object(setup, "host", return_value=("Windows", "x86_64")),
            mock.patch.dict(os.environ, MSYSTEM="UCRT64"),
            mock.patch.object(setup.asset_setup, "check_tools", return_value=[]),
            mock.patch.object(setup.shutil, "which", return_value="/bin/test"),
            mock.patch.object(setup.subprocess, "run", return_value=SimpleNamespace(returncode=0)),
            mock.patch.object(setup.native_helpers, "revision", return_value="revision"),
            mock.patch.object(
                setup.setup_n64, "check_toolchain", side_effect=RuntimeError("bad")
            ) as check,
            mock.patch.object(setup, "cached") as cached,
            redirect_stdout(StringIO()),
        ):
            with self.assertRaisesRegex(RuntimeError, "bad"):
                setup.prepare(self.args)
            check.assert_called_once_with(self.cache.resolve())
            cached.assert_not_called()

    def test_failed_install_is_not_published(self):
        def fail(dest):
            dest.mkdir()
            (dest / "file").touch()
            raise RuntimeError("interrupted")

        with self.assertRaisesRegex(RuntimeError, "interrupted"):
            setup.cached(self.cache, "SDK", False, fail)
        self.assertEqual(list(self.cache.parent.iterdir()), [])

    def test_concurrent_launchers_share_one_install(self):
        started, waiting = Event(), Event()
        lock = setup.install_lock

        def install(dest):
            dest.mkdir()
            started.set()
            self.assertTrue(waiting.wait(5))
            (dest / "tool").write_bytes(b"complete")

        def second_lock(dest):
            waiting.set()
            return lock(dest)

        with ThreadPoolExecutor(2) as pool:
            first = pool.submit(setup.cached, self.cache, "SDK", False, install)
            self.assertTrue(started.wait(5))
            with mock.patch.object(setup, "install_lock", side_effect=second_lock):
                other = pool.submit(setup.cached, self.cache, "SDK", False, self.fail)
                self.assertEqual(first.result(timeout=10), self.cache)
                self.assertEqual(other.result(timeout=10), self.cache)
        self.assertEqual((self.cache / "tool").read_bytes(), b"complete")
        self.assertEqual(list(self.cache.parent.iterdir()), [self.cache])

    def test_compiler_route(self):
        with (
            mock.patch.object(setup, "mac_compiler") as mac,
            mock.patch.object(setup.setup_n64, "build_toolchain") as linux,
            mock.patch.object(setup.setup_n64, "check_toolchain") as check,
            mock.patch.object(setup, "cached", side_effect=lambda path, _, offline, fn: fn(path)),
        ):
            prefix = setup.compiler(self.cache, "Darwin", "arm64", self.args)
            mac.assert_called_once()
            check.assert_called_once_with(prefix, gcc_version="16.2.0", binutils_version="2.45")
            setup.compiler(self.cache, "Linux", "arm64", self.args)
            linux.assert_called_once()
            self.args.toolchain = self.cache
            self.assertEqual(
                setup.compiler(self.cache, "Windows", "x86_64", self.args), self.cache.resolve()
            )
            self.assertEqual(check.call_count, 2)
            self.assertEqual(linux.call_count, 1)
            self.assertEqual(mac.call_count, 1)

    def test_mac_compiler_reuses_formatted_recipe_but_checks_build_inputs(self):
        recipe = self.cache.parent / "recipe"
        recipe.mkdir()
        files = {
            "sources.txt": "hash  https://example.org/source.tar.gz\n",
            "build.sh": "make all\n",
            "package.py": "tools = ['gcc', 'ld']\n",
            "smoke.sh": "check gcc\n",
        }
        for name, text in files.items():
            (recipe / name).write_text(text)

        def compiler():
            return setup.compiler(self.cache, "Darwin", "arm64", self.args)

        with (
            mock.patch.object(setup, "RECIPE", recipe),
            mock.patch.object(setup, "mac_compiler", side_effect=Path.mkdir) as build,
            mock.patch.object(setup.setup_n64, "check_toolchain") as check,
        ):
            prefix = compiler()
            self.args.offline = True
            (recipe / "package.py").write_text('# tools\ntools = [\n    "gcc", "ld",\n]\n')
            (recipe / "sources.txt").write_text(files["sources.txt"].replace("  ", "\t"))
            self.assertEqual(compiler(), prefix)
            self.assertEqual(check.call_count, 2)
            for name, change in (
                ("package.py", "tools = ['gcc']"),
                ("sources.txt", "newhash https://example.org/source.tar.gz"),
                ("build.sh", "make install"),
                ("smoke.sh", "check ld"),
            ):
                with self.subTest(file=name):
                    (recipe / name).write_text(change)
                    with self.assertRaisesRegex(ValueError, "Missing cached N64 compiler"):
                        compiler()
                    (recipe / name).write_text(files[name])
            build.assert_called_once()

    def test_mac_compiler_checks_legacy_install_in_place(self):
        version = setup.mac_compiler_cache(self.cache).name.removeprefix("gcc-")
        aliases = ("before", "after")
        self.args.offline = True
        with (
            mock.patch.dict(setup.MAC_GCC_LEGACY, {version: aliases}),
            mock.patch.object(setup.setup_n64, "check_toolchain") as check,
        ):
            for alias in aliases:
                with self.subTest(alias=alias):
                    cache = self.cache / alias
                    prefix = cache / f"gcc-{alias}"
                    setup.cached(prefix, "N64 compiler", False, Path.mkdir)
                    self.assertEqual(setup.compiler(cache, "Darwin", "arm64", self.args), prefix)
                    check.assert_called_with(prefix, gcc_version="16.2.0", binutils_version="2.45")
                    (prefix / "extra").touch()
                    with self.assertRaisesRegex(ValueError, "Damaged N64 compiler"):
                        setup.compiler(cache, "Darwin", "arm64", self.args)

    def test_linux_x86_64_checks_prebuilt_compiler_without_fallback(self):
        with (
            mock.patch.object(setup.setup_n64, "build_toolchain") as build,
            mock.patch.object(setup.setup_n64, "check_toolchain") as check,
        ):
            prefix = setup.compiler(self.cache, "Linux", "x86_64", self.args)
            self.assertEqual(prefix, Path("/opt/libdragon"))
            check.assert_called_once_with(prefix, gcc_version="16.2.0", binutils_version="2.45")
            check.side_effect = RuntimeError("wrong version")
            with self.assertRaisesRegex(RuntimeError, "wrong version"):
                setup.compiler(self.cache, "Linux", "x86_64", self.args)
            build.assert_not_called()

    def test_windows_gcc16_uses_verified_sdk_and_windows_wheels(self):
        prefix = self.cache / "compiler"
        gcc = prefix / "bin/mips64-elf-gcc.exe"
        gcc.parent.mkdir(parents=True)
        gcc.touch()
        self.args.toolchain = prefix
        with (
            mock.patch.object(setup, "host", return_value=("Windows", "x86_64")),
            mock.patch.dict(os.environ, MSYSTEM="UCRT64"),
            mock.patch.object(setup.asset_setup, "check_tools", return_value=[]),
            mock.patch.object(setup.shutil, "which", return_value="/bin/test"),
            mock.patch.object(setup.subprocess, "run", return_value=SimpleNamespace(returncode=0)),
            mock.patch.object(setup.native_helpers, "revision", return_value="test"),
            mock.patch.object(setup.native_helpers, "verify"),
            mock.patch.object(setup.setup_n64, "output", return_value="16.2.0"),
            mock.patch.object(setup.setup_n64, "check_toolchain") as check,
            mock.patch.object(setup, "build_sdk") as build,
            mock.patch.object(setup, "cached", side_effect=lambda path, *args: path) as cache,
            redirect_stdout(StringIO()),
        ):
            install = setup.prepare(self.args)
            check.assert_called_once_with(
                prefix.resolve(), gcc_version="16.2.0", binutils_version="2.45"
            )
            cache.call_args_list[0].args[3](self.cache / "stage")
            self.assertEqual(build.call_args.kwargs["expected"], setup.GCC16_LIBDRAGON)
            self.assertFalse(build.call_args.kwargs["isolated"])
            self.assertEqual(
                install.make_flags,
                (
                    "--eval=movie_zstd.o: OBJECT_OPT := -Os",
                    f"N64_SDK_ROOT={install.sdk.as_posix()}",
                ),
            )
            self.assertEqual(install.wheels.parent, self.cache.resolve() / "windows-x86_64")

    def test_linux_lock_matches_sdk_and_asset_pins(self):
        lock = ROOT / "tools/ki-builder/linux/downloads.lock"
        urls = {}
        for line in lock.read_text().splitlines():
            digest, url = line.split()
            self.assertRegex(digest, "^[a-f0-9]{64}$")
            self.assertTrue(url.startswith(("https://", "pool/")))
            name = Path(url).name
            self.assertNotIn(name, urls)
            urls[name] = digest
        for repo, digest in setup.native_sdk.ARCHIVES.items():
            self.assertEqual(urls[setup.setup_n64.SOURCES[repo]], digest)
        requirements = (ROOT / "tools/assets/requirements.txt").read_text().splitlines()
        self.assertEqual(
            {s.lower().replace("==", "-") for s in requirements if "==" in s},
            {name.split("-cp314-")[0] for name in urls if name.endswith(".whl")},
        )

    @unittest.skipUnless(
        shutil.which("bash") and shutil.which("sha256sum"), "needs bash and sha256sum"
    )
    def test_linux_offline_stages_only_verified_files(self):
        dist = self.cache / "download cache"
        stage = self.cache / "selected files"
        dist.mkdir(parents=True)
        stage.mkdir()
        worker = ROOT / "tools/ki-builder/linux/fetch.sh"
        digest = hashlib.sha256(b"good").hexdigest()

        def run():
            return subprocess.run(
                ["bash", "-p", worker, dist, stage, "1", digest, "pool/test.deb"],
                capture_output=True,
                text=True,
                timeout=5,
            )

        self.assertIn("Missing test.deb", run().stderr)
        package = dist / "test.deb"
        package.write_bytes(b"bad")
        self.assertIn("SHA-256 mismatch", run().stderr)
        self.assertEqual(list(stage.iterdir()), [])
        (dist / "stale.whl").touch()
        package.write_bytes(b"good")
        result = run()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(list(stage.iterdir()), [stage / "test.deb"])
        self.assertEqual((stage / "test.deb").read_bytes(), b"good")

    def test_linux_wheels_and_make_flags(self):
        with (
            mock.patch.object(setup, "check", return_value=("Linux", "x86_64")),
            mock.patch.object(setup, "compiler", return_value=Path("/opt/libdragon")),
            mock.patch.object(setup.native_helpers, "revision", return_value="abc"),
            mock.patch.object(setup.native_helpers, "verify"),
            mock.patch.object(setup, "cached", side_effect=lambda path, *args: path) as cache,
        ):
            install = setup.prepare(self.args)
            self.assertEqual([c.args[1] for c in cache.call_args_list], ["N64 SDK", "KI helpers"])
            self.assertEqual(install.wheels, Path("/dist"))
            self.assertEqual(install.make_flags, ("--eval=movie_zstd.o: OBJECT_OPT := -Os",))


if __name__ == "__main__":
    unittest.main()
