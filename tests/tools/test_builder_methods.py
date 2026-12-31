"""Check both Builder entry points without real arcade data, SDK or Docker."""

import io
import sys
import tempfile
import unittest
import zipfile
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from threading import Event
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/ki-builder"))
import builder
import builder_cli
import builder_source
import native_build
import native_helpers
import native_menu
import native_source
import builder_version


class Methods(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.enterContext(mock.patch.object(builder, "ROOT", self.root))
        self.events = []
        self.inputs = [self.root / name for name in ("boot.zip", "disk.chd")]
        for path in self.inputs:
            path.write_bytes(b"fixture")
        self.target = next(iter(builder.TARGETS))

    def send(self, *event):
        self.events.append(event)

    def test_builder_tag_matches_downloads(self):
        downloads = (
            Path(builder_version.__file__).with_name("README.md").read_text(encoding="utf-8")
        )
        self.assertIn(f"/releases/download/{builder_version.TAG}/", downloads)
        self.assertIn(f"KI Builder {builder_version.LABEL}", downloads)

    def test_cli_help_uses_the_packaged_or_checkout_name(self):
        for launcher, managed, expected in (
            ("KI-Builder-CLI.exe", True, "KI-Builder-CLI.exe"),
            ("KI-Builder-CLI", True, "KI-Builder-CLI"),
            ("mac_tools.py", False, "ki-build"),
        ):
            with (
                self.subTest(launcher=launcher),
                mock.patch.object(sys, "argv", [str(self.root / launcher), "--help"]),
                redirect_stdout(io.StringIO()) as output,
                self.assertRaises(SystemExit) as exit_code,
            ):
                native_build.main(managed=managed)
            self.assertEqual(exit_code.exception.code, 0)
            self.assertIn(f"usage: {expected} ", output.getvalue())

    def test_checkout_menu_download_uses_system_trust_without_certifi(self):
        with (
            mock.patch.object(builder_source, "FROZEN", False),
            mock.patch.dict(sys.modules, certifi=None),
            mock.patch.object(builder_source.ssl, "create_default_context") as context,
            mock.patch.object(builder_source.urllib.request, "urlopen") as open_url,
        ):
            builder_source.open_download(builder_source.MENU_URL)
        context.assert_called_once_with()
        open_url.assert_called_once_with(
            builder_source.MENU_URL, timeout=45, context=context.return_value
        )

    def test_missing_download_dependency_reports_error_to_window(self):
        job = builder.Build(self.target, self.inputs, self.send, include_menu=True)
        with (
            mock.patch.object(job, "check"),
            mock.patch.object(
                builder_source, "open_download", side_effect=ImportError("missing dependency")
            ),
        ):
            job.run()
        self.assertEqual(self.events[-1], ("error", "missing dependency"))

    def test_shared_native_cache_is_independent_of_game_source(self):
        home = self.root / "home"
        checkout = self.root / "checkout"
        packaged = home / "KI-Builder"
        shared = packaged / "build/ki-build-cache"
        with (
            mock.patch.object(Path, "home", return_value=home),
            mock.patch.object(native_build, "ROOT", checkout),
            mock.patch.object(builder_source, "ROOT", packaged),
            mock.patch("native_setup.check") as check,
            mock.patch.object(builder_cli, "run", return_value=None) as dispatch,
            redirect_stdout(io.StringIO()),
        ):
            for root in (checkout, packaged):
                with mock.patch.object(builder, "ROOT", root):
                    job = builder.Build(self.target, (), self.send, method="native")
                    self.assertEqual(job.cache, shared)
                    self.assertEqual(job.output.parent, root / "output")

            for flags, expected in [([], shared), (["--cache", "separate"], Path("separate"))]:
                with mock.patch.object(sys, "argv", ["ki-build", "--check", *flags]):
                    native_build.main()
                    self.assertEqual(check.call_args.args[0].cache, expected)
                    self.assertEqual(check.call_args.args[0].output, checkout / "build/native")
                    native_build.main(managed=True)
                    self.assertEqual(dispatch.call_args.args[0].cache, expected)
                    self.assertEqual(dispatch.call_args.args[0].output, packaged / "output")
        self.assertFalse(home.exists())

    def test_native_stages_only_the_choice_and_publishes(self):
        clip = self.root / "voice.wav"
        clip.write_bytes(b"test")
        selection = {"combo-breaker": (clip, builder.announcer.digest(clip))}
        self.enterContext(mock.patch.object(builder, "docker_path", side_effect=AssertionError))
        for target, (service, name) in builder.TARGETS.items():
            job = builder.Build(
                target,
                self.inputs,
                self.send,
                method="native",
                voices=selection,
                narration_2025=False,
                output=self.root / "custom folder",
                offline=True,
            )

            def run(command, source, env, observe, *, native, service=service, name=name):
                self.assertTrue(native)
                self.assertEqual(source, self.root)
                self.assertNotIn("KI_MAC_BUNDLE", env)
                self.assertEqual(command[command.index("--target") + 1], service)
                self.assertEqual(command[command.index("--voices") + 1], "combo-breaker")
                self.assertEqual(command[command.index("--year") + 1], "original")
                self.assertIn("--offline", command)
                inputs = Path(command[command.index("--assets") + 1])
                self.assertEqual(
                    {p.name for p in inputs.rglob("*") if p.is_file()},
                    {"boot.zip", "disk.chd", "combo-breaker"},
                )
                output = Path(command[command.index("--output") + 1])
                output.mkdir()
                (output / name).write_bytes(b"new")
                observe("Ready: temporary path\n")
                return 0

            with mock.patch.object(job, "run_process", run):
                job.run()
            self.assertEqual(self.events[-1], ("ready", str(job.output)))
            self.assertEqual(job.output.read_bytes(), b"new")
            self.assertFalse(any("temporary path" in str(e) for e in self.events))
            self.assertEqual(list((self.root / "build").iterdir()), [])

    def test_native_menu_requires_both_outputs_without_docker(self):
        summer, everdrive = builder.TARGETS
        with self.assertRaisesRegex(ValueError, "SummerCart64"):
            builder.Build(everdrive, self.inputs, self.send, method="native", include_menu=True)
        for complete in (False, True):
            job = builder.Build(summer, self.inputs, self.send, method="native", include_menu=True)
            job.output.parent.mkdir(exist_ok=True)
            job.output.write_bytes(b"old rom")
            job.menu_output.write_bytes(b"old menu")

            def run(command, source, env, observe, *, native):
                self.assertTrue(native)
                self.assertIn("--include-menu", command)
                output = Path(command[command.index("--output") + 1])
                output.mkdir()
                (output / job.output.name).write_bytes(b"new rom")
                if complete:
                    (output / builder.MENU_NAME).write_bytes(b"new menu")
                return 0

            with (
                mock.patch.object(job, "run_process", run),
                mock.patch.object(job, "build_menu", side_effect=AssertionError),
            ):
                job.run()
            self.assertEqual(self.events[-1][0], "ready" if complete else "error")
            self.assertEqual(job.output.read_bytes(), b"new rom" if complete else b"old rom")
            self.assertEqual(job.menu_output.read_bytes(), b"new menu" if complete else b"old menu")

    def test_menu_source_must_match_before_any_makefile_is_written(self):
        import tarfile

        archive = self.root / "code.tar"
        with tarfile.open(archive, "w") as tar:
            tar.add(self.inputs[0], arcname="Makefile")
        with self.assertRaisesRegex(ValueError, "verification"):
            native_menu.unpack_code(archive, self.root)
        self.assertFalse((self.root / "Makefile").exists())

    def test_menu_pins_match_docker(self):
        dockerfile = native_menu.HERE.parents[1] / "docker/SummerCart.Dockerfile"
        self.assertIn(native_menu.REVISION, dockerfile.read_text())
        self.assertIn(native_menu.REVISION, (native_menu.HERE / "fetch.sh").read_text())
        self.assertEqual(
            (native_menu.HERE / "downloads.lock").read_text().splitlines()[0].split(),
            [builder_source.MENU_SHA256, builder_source.MENU_URL],
        )

    def test_native_failure_or_cancel_keeps_old_rom(self):
        for state in ("error", "cancelled", "missing"):
            job = builder.Build(self.target, self.inputs, self.send, method="native")
            job.output.parent.mkdir(exist_ok=True)
            job.output.write_bytes(b"old")

            def fail(command, source, env, observe, *, native, job=job, state=state):
                if state == "cancelled":
                    job.cancel.set()
                if state == "error":
                    observe("ki-build: Missing SDK\n")
                    return 1
                return 0

            with mock.patch.object(job, "run_process", fail):
                job.run()
            self.assertEqual(self.events[-1][0], "cancelled" if state == "cancelled" else "error")
            self.assertEqual(job.output.read_bytes(), b"old")

    def test_windows_native_uses_the_private_launcher(self):
        job = builder.Build(self.target, (), self.send, method="native", action="--check")
        with (
            mock.patch.object(sys, "platform", "win32"),
            mock.patch.object(builder, "external_env", return_value={"SYSTEMROOT": "Windows"}),
            mock.patch.object(job, "run_process", return_value=0) as run,
        ):
            job.run()
        command = run.call_args.args[0]
        self.assertTrue(command[0].endswith("powershell.exe"))
        self.assertTrue(command[command.index("-File") + 1].endswith("bootstrap.ps1"))
        self.assertIn("--check", command)
        self.assertNotIn("--assets", command)

    def test_managed_defaults_native_and_forwards_menu_on_both_methods(self):
        selection = SimpleNamespace(arcade=self.inputs, voices={}, close=mock.Mock())

        def build(target, files, send, **kwargs):
            rom = self.root / builder.TARGETS[target][1]
            rom.write_bytes(b"game")
            return SimpleNamespace(run=lambda: send("ready", str(rom)))

        for extra, method in [
            ([], "native"),
            (["--include-menu"], "native"),
            (["--method", "docker", "--include-menu"], "docker"),
        ]:
            with (
                mock.patch.object(sys, "argv", ["ki-build", "--assets", str(self.root), *extra]),
                mock.patch.object(builder_cli, "docker_path", return_value="docker") as find,
                mock.patch.object(builder_cli.asset_folder, "Selection", return_value=selection),
                mock.patch.object(builder_cli, "Build", side_effect=build) as factory,
                mock.patch("mac_tools.interactive_setup"),
                redirect_stdout(io.StringIO()) as output,
            ):
                native_build.main(managed=True)
            self.assertEqual(factory.call_args.kwargs["method"], method)
            self.assertEqual(factory.call_args.kwargs["include_menu"], "--include-menu" in extra)
            self.assertEqual(find.called, method == "docker")
            self.assertIn("SHA-256:", output.getvalue())
            self.assertIn("Build time:", output.getvalue())

    def test_checkout_docker_check_skips_native_setup_and_engine(self):
        with (
            mock.patch.object(sys, "argv", ["ki-build", "--method=docker", "--check"]),
            mock.patch.object(builder_cli, "docker_path", return_value="docker"),
            mock.patch.object(builder_cli.subprocess, "run") as run,
            redirect_stdout(io.StringIO()),
        ):
            native_build.main(prepare_host=mock.Mock(side_effect=AssertionError))
        self.assertEqual(run.call_args.args[0], ["docker", "compose", "version"])

    def test_invalid_menu_and_conflicting_choices_fail_before_setup(self):
        for flags in [
            ["--include-menu", "--target", "everdrive"],
            ["--method", "docker", "--include-menu", "--target", "everdrive"],
            ["--method=docker", "--method", "native"],
        ]:
            with (
                mock.patch.object(sys, "argv", ["ki-build", "--assets", str(self.root), *flags]),
                redirect_stderr(io.StringIO()),
                self.assertRaises(SystemExit) as error,
            ):
                native_build.main()
            self.assertEqual(error.exception.code, 2)

    def test_native_progress_tracks_unix_and_windows_paths(self):
        progress = builder.BuildProgress(self.send)
        progress.observe("Compiling N64 GCC 16.2.0")
        self.assertEqual(self.events[-1][0], "status")
        progress.observe("Compiling patched SummerCart64 menu")
        self.assertIn("SummerCart64", self.events[-1][1])
        progress.observe('  "output": "/tmp/work/assets/generated/selection/attract-frames.bin"')
        progress.observe(r'  "output": "C:\\KI\\assets\\generated\\selection\\ending-frames.bin"')
        self.assertEqual(progress.movies, {"attract", "ending"})

    def test_offline_never_fetches_unavailable_or_corrupt_source(self):
        release = {"commit": "a" * 40}
        cache = self.root / "cache"
        with mock.patch.object(builder_source, "download", side_effect=AssertionError):
            for message in ("Missing verified", "failed verification"):
                with self.assertRaisesRegex(ValueError, message):
                    builder_source.checkout(
                        self.root, self.root, release, self.send, Event(), offline=True
                    )
                (cache / (release["commit"] + ".zip")).write_bytes(b"corrupt")

    def test_verified_export_excludes_later_inputs_and_detects_changes(self):
        release = {"commit": "b" * 40, "version": "1.0.2"}
        helper = self.root / "tools/ki-builder/native_helpers.py"
        helper.parent.mkdir(parents=True)
        helper.write_bytes(b"future")
        native_source.prepare(self.root, release)
        (self.root / "inputs").write_bytes(b"private")
        with mock.patch.object(native_helpers, "ROOT", self.root):
            digest = native_helpers.revision()
            work = self.root / "export"
            native_helpers.export_source(work, digest)
            self.assertEqual((work / helper.relative_to(self.root)).read_bytes(), b"future")
            self.assertFalse((work / "inputs").exists())
            (self.root / ".ki-native.zip").write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "changed"):
                native_helpers.export_source(work, digest)

    def test_only_exact_legacy_commit_gets_compatibility_files(self):
        with mock.patch.object(sys, "_MEIPASS", str(self.root), create=True):
            with zipfile.ZipFile(self.root / native_source.COMPAT, "w") as archive:
                for name in native_source.PORT + native_source.LAUNCHER:
                    archive.writestr(name, b"compat")
                archive.writestr("ignored", b"extra")
            source = self.root / "src"
            source.mkdir()
            with self.assertRaisesRegex(ValueError, "needs Docker"):
                native_source.prepare(source, {"commit": "c" * 40, "version": "1.0.1"})
            native_source.prepare(source, {"commit": native_source.LEGACY, "version": "1.0.1"})
            self.assertFalse((source / "ignored").exists())
            self.assertEqual((source / "ki-build").read_bytes(), b"compat")
            current = self.root / "current"
            release = {"commit": native_source.GAME_102, "version": "1.0.2"}
            for enabled in (False, True):
                source = current / str(enabled)
                helper = source / "tools/ki-builder/native_helpers.py"
                helper.parent.mkdir(parents=True)
                helper.write_bytes(b"original")
                native_source.prepare(source, release, include_menu=enabled)
                self.assertEqual((source / "tools/ki-builder/native_menu.py").is_file(), enabled)
                self.assertEqual(helper.read_bytes(), b"original")
                self.assertFalse(any((source / path).exists() for path in native_source.PORT))


if __name__ == "__main__":
    unittest.main()
