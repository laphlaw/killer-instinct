"""Exercise the desktop build handoff without Docker or arcade data."""

import hashlib
import json
from http.client import IncompleteRead
import subprocess
import io
from itertools import product
import wave
from threading import Event
import zipfile
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/ki-builder"))
import announcer  # noqa: E402
import asset_folder  # noqa: E402
import builder  # noqa: E402
import builder_source  # noqa: E402
import check_release_rom as release_check  # noqa: E402
import game_releases  # noqa: E402
import verify_release as gate  # noqa: E402


import docker_session  # noqa: E402
import docker_setup  # noqa: E402


class AssetFolderTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.folder = self.root / "KI Assets"
        nested = self.folder / "roms" / "arcade"
        nested.mkdir(parents=True)
        self.disk = nested / "disk.bin"
        self.disk.write_bytes(b"raw-disk")
        (nested / "boot").write_bytes(b"boot")
        with zipfile.ZipFile(nested / "bundle.zip", "w") as archive:
            archive.writestr("loose/other", b"chip")
            archive.writestr("unrelated", b"omit")
        setup = asset_folder.setup
        for patch in (
            mock.patch.object(setup.build_program_image, "ROM_SIZE", 4),
            mock.patch.object(setup, "DISK_BYTES", 8),
            mock.patch.object(setup, "DISK_SHA1", hashlib.sha1(b"raw-disk").hexdigest()),
            mock.patch.object(
                setup,
                "ROMS",
                {
                    "boot": hashlib.sha1(b"boot").hexdigest(),
                    "sound": hashlib.sha1(b"chip").hexdigest(),
                },
            ),
        ):
            patch.start()
            self.addCleanup(patch.stop)
        for slot in announcer.SLOTS:
            data = slot.encode()
            patch = mock.patch.dict(
                announcer.REFERENCES[slot]["source"],
                sha256=hashlib.sha256(data).hexdigest(),
                bytes=len(data),
            )
            patch.start()
            self.addCleanup(patch.stop)

    def test_nested_mixed_folder_stages_only_matched_inputs(self):
        (self.folder / "renamed").write_bytes(b"ultra-combo")
        with zipfile.ZipFile(self.folder / "voices.zip", "w") as archive:
            archive.writestr("clips/renamed", b"combo-breaker")
        selection = asset_folder.Selection(self.folder)
        self.addCleanup(selection.close)
        self.assertEqual(selection.arcade[1], self.disk)
        with zipfile.ZipFile(selection.arcade[0]) as archive:
            self.assertCountEqual(archive.namelist(), ["boot", "sound"])
            self.assertEqual(archive.read("sound"), b"chip")
        staged = self.root / "inputs"
        builder.prepare(staged, selection.arcade)
        announcer.stage(staged / "sources/selected-voices", selection.voices)
        for slot in announcer.SLOTS:
            self.assertEqual(
                (staged / "sources/selected-voices" / slot).read_bytes(), slot.encode()
            )
        self.assertEqual(len([p for p in staged.rglob("*") if p.is_file()]), 4)

    def test_unknown_clips_are_never_auto_approved(self):
        (self.folder / "ANN_ComboBreaker.wav").write_bytes(b"other-breaker")
        selection = asset_folder.Selection(self.folder)
        self.addCleanup(selection.close)
        self.assertEqual(selection.voices, {})

    def test_release_requires_both_recognized_calls(self):
        for slot in announcer.SLOTS:
            self.disk.with_name(slot).write_bytes(slot.encode())
        for slot, reference in announcer.REFERENCES.items():
            with self.subTest(slot=slot):
                valid = self.disk.with_name(slot)
                valid.unlink()
                path = self.folder / reference["source"]["name"]
                path.write_bytes(b"x" * len(slot))
                with self.assertRaisesRegex(ValueError, path.name):
                    with release_check.release_inputs(self.folder):
                        self.fail("Release accepted an unrecognized recording")
                valid.write_bytes(slot.encode())
        with release_check.release_inputs(self.folder) as selection:
            self.assertCountEqual(selection.voices, announcer.SLOTS)
            self.assertTrue(selection.arcade[0].is_file())
        self.assertFalse(selection.arcade[0].exists())

    def test_damaged_zip_and_bad_member_do_not_hide_other_inputs(self):
        broken = self.folder / "broken.zip"
        with zipfile.ZipFile(broken, "w") as archive:
            archive.writestr("notes", b"omit")
            archive.writestr("other", b"more")
        # Retain the first signature so is_zipfile still recognizes the ZIP.
        data = bytearray(broken.read_bytes())
        data[data.rindex(b"PK\x01\x02")] = 0
        broken.write_bytes(data)
        bundle = self.disk.with_name("bundle.zip")
        with zipfile.ZipFile(bundle, "w") as archive:
            archive.writestr("bad-crc", b"junk")
            archive.writestr("sound", b"chip")
            archive.writestr("voice", b"ultra-combo")
        bundle.write_bytes(bundle.read_bytes().replace(b"junk", b"oops"))
        with mock.patch.object(sys, "stderr", new_callable=io.StringIO) as warnings:
            selection = asset_folder.Selection(self.folder)
        self.addCleanup(selection.close)
        self.assertIn("broken.zip", warnings.getvalue())
        self.assertIn("bad-crc", warnings.getvalue())
        self.assertIn("ultra-combo", selection.voices)
        with zipfile.ZipFile(selection.arcade[0]) as archive:
            self.assertEqual(archive.read("sound"), b"chip")

    def test_missing_disk_stops_selection(self):
        self.disk.unlink()
        with self.assertRaisesRegex(ValueError, "hard disk"):
            asset_folder.Selection(self.folder)


class ReleaseGateTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.out = Path(temp.name)
        self.patch(gate, "RECEIPT", self.out / "release.json")
        self.patch(sys, "platform", "darwin")
        self.patch(release_check, "RECEIPT", self.out / "rom-check.json")
        self.head = self.patch(gate, "clean_head", mock.Mock(return_value="abc"))
        self.make = self.patch(subprocess, "run", mock.Mock())
        self.docker = self.patch(release_check, "check", mock.Mock())
        env = mock.patch.dict(
            "os.environ", RELEASE_MAKE="make", RELEASE_INPUTS=temp.name, N64_SIZE_ACCEPT="skip"
        )
        env.start()
        self.addCleanup(env.stop)

    def patch(self, obj, name, value):
        patch = mock.patch.object(obj, name, value)
        self.addCleanup(patch.stop)
        return patch.start()

    def write_rom_results(self):
        carts = {name: {"passed": True} for name in ("summercart", "everdrive")}
        release_check.RECEIPT.write_text(json.dumps(dict(commit="abc", cartridges=carts)))

    def test_required_suites_and_failed_rerun(self):
        self.write_rom_results()
        gate.run()
        gate.require_release("abc")
        self.assertEqual(
            [c.args[0][1] for c in self.make.call_args_list],
            ["verify-common", "verify-macos", "verify-n64", "verify-n64-size", "verify-n64-perf"],
        )
        self.assertNotIn("N64_SIZE_ACCEPT", self.make.call_args.kwargs["env"])
        self.docker.assert_called_once()
        with self.assertRaisesRegex(RuntimeError, "verify-release"):
            gate.require_release("next")
        self.make.side_effect = [None, subprocess.CalledProcessError(1, "make")]
        with self.assertRaises(subprocess.CalledProcessError):
            gate.run()
        self.docker.assert_called_once()
        with self.assertRaisesRegex(RuntimeError, "verify-release"):
            gate.require_release("abc")

    def test_missing_rom_results_or_changed_commit(self):
        with self.assertRaisesRegex(RuntimeError, "check_release_rom"):
            gate.run()
        self.assertFalse(gate.RECEIPT.exists())
        self.write_rom_results()
        self.head.side_effect = ["abc", "next"]
        with self.assertRaisesRegex(RuntimeError, "changed"):
            gate.run()
        self.assertFalse(gate.RECEIPT.exists())


class ReleaseCheckTest(unittest.TestCase):
    def test_require_both_cartridges_at_packaged_commit(self):
        with tempfile.TemporaryDirectory() as tmp:
            receipt = Path(tmp) / "rom-check.json"
            with mock.patch.object(release_check, "RECEIPT", receipt):
                with self.assertRaises(RuntimeError):
                    release_check.require_receipt("new")
                carts = {"summercart": {"passed": True}}
                for status in (None, False, True):
                    if status is not None:
                        carts["everdrive"] = {"passed": status}
                    receipt.write_text(json.dumps(dict(commit="new", cartridges=carts)))
                    with self.assertRaises(RuntimeError):
                        release_check.require_receipt("old")
                    if status:
                        release_check.require_receipt("new")
                    else:
                        with self.assertRaises(RuntimeError):
                            release_check.require_receipt("new")

    def test_fight_alone_cannot_override_low_boot_heap(self):
        def play(qa, report, only_specials, *, versus_only):
            self.assertTrue(versus_only)
            report["ready"] = {"heap_free": 26872}

        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.object(release_check, "Ares") as ares,
            mock.patch.object(release_check, "play", play),
        ):
            rom = Path(tmp) / "test.z64"
            rom.write_bytes(b"mock")
            with self.assertRaisesRegex(RuntimeError, "below"):
                release_check.verify(rom, "ares")
            ares.return_value.close.assert_called_once()


class AnnouncerTest(unittest.TestCase):
    def test_duration_and_staging(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "renamed.wav"
            for slot, frames in [("ultra-combo", 123492), ("combo-breaker", 88073)]:
                with self.subTest(slot=slot):

                    def write(count):
                        with wave.open(str(source), "wb") as audio:
                            audio.setparams((1, 2, 31250, 0, "NONE", "not compressed"))
                            audio.writeframes(bytes(count * 2))

                    write(frames)
                    approved = announcer.inspect_clip(slot, source)
                    self.assertNotEqual(approved, announcer.REFERENCES[slot]["source"]["sha256"])
                    clips = {slot: (source, approved)}
                    announcer.stage(root / "voices", clips)
                    self.assertEqual((root / "voices" / slot).read_bytes(), source.read_bytes())
                    write(frames + 1)
                    with self.assertRaisesRegex(ValueError, "too long"):
                        announcer.inspect_clip(slot, source)
                    with self.assertRaisesRegex(ValueError, "changed after selection"):
                        announcer.stage(root / "voices", clips)

    def test_no_year_picker(self):
        self.assertEqual(set(announcer.SLOTS), {"ultra-combo", "combo-breaker"})

    def test_decoded_limits(self):
        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.object(announcer.subprocess, "run") as ffmpeg,
        ):
            source = Path(tmp) / "custom.flac"
            source.touch()
            result = ffmpeg.return_value
            result.returncode = 0
            result.stdout = bytes(2 * 88074)
            with self.assertRaisesRegex(ValueError, "too long"):
                announcer.convert("combo-breaker", source, Path(tmp))
            result.stdout = b""
            with self.assertRaisesRegex(ValueError, "no audio"):
                announcer.convert("combo-breaker", source, Path(tmp))
            result.returncode = 1
            with self.assertRaisesRegex(ValueError, "Cannot decode"):
                announcer.convert("combo-breaker", source, Path(tmp))
            self.assertFalse((Path(tmp) / "combo-breaker.wav").exists())


class ProgressTest(unittest.TestCase):
    def test_prebuilt_tools(self):
        events = []
        progress = builder.BuildProgress(lambda kind, value: events.append(value))
        progress.observe(
            "#3 [internal] load metadata for ghcr.io/laphlaw/ki-builder-tools@sha256:abcd"
        )
        progress.observe("#5 [1/2] FROM ghcr.io/laphlaw/ki-builder-tools@sha256:abcd")
        progress.observe("Checking /roms")
        self.assertEqual(
            events,
            [(5, "Checking the Docker image for N64 tools…"), (6, "Checking the arcade files…")],
        )

    def test_image_download_reports_layer_sizes_only_for_the_tools_image(self):
        send = mock.Mock()
        progress = builder.BuildProgress(send)
        progress.observe("#5 [1/2] FROM ghcr.io/laphlaw/ki-builder-tools@sha256:abcd")
        progress.observe("#4 sha256:abcd 9MB / 20MB")
        progress.observe("#5 sha256:abcd 59.77MB / 335.53MB 39.2s")
        self.assertEqual(send.call_count, 2)
        send.assert_called_with(
            "status", "Downloading Docker image… Current layer 59.77MB of 335.53MB"
        )
        progress.observe("#5 extracting sha256:abcd")
        send.assert_called_with("status", "Unpacking the Docker image…")
        progress.observe("#5 DONE 42.0s")
        progress.observe("Checking /roms")
        send.assert_called_with("progress", (6, "Checking the arcade files…"))

    def test_program_image_step(self):
        events = []
        progress = builder.BuildProgress(lambda kind, value: events.append(value))
        progress.observe("$ gmake -j4 arcade-program arcade-ram")
        progress.observe('python3 "/ki/tools/assets/build_program_image.py" --output program.bin')
        self.assertEqual(events[-1], (10, "Decompressing the arcade program…"))

    def test_cached_and_first_build(self):
        for cold in (False, True):
            events = []
            progress = builder.BuildProgress(lambda kind, value: events.append(value))
            if cold:
                progress.observe("#7 1.2 Building the N64 cross-compiler. This can take a while.")
                for i in range(80):
                    progress.observe(f"#7 45 gcc_compile_target -o compiler{i}.o")
                self.assertGreater(progress.percent, 22)
                progress.observe("#7 555 N64 SDK ready in /opt/libdragon")
            else:
                progress.observe("#7 [sdk 6/6] RUN python3 -u tools/setup_n64.py -j4")
                progress.observe("#7 CACHED")
            progress.observe("Checking /roms")
            self.assertEqual(progress.percent, 69 if cold else 6)
            before = len(events)
            progress.observe(
                "$ gmake -f platform/n64/Makefile /ki/assets/generated/selection/selection-frames.bin"
            )
            for movie in ("ending", "ending", "attract", "selection", "victory"):
                progress.observe(
                    f'  "output": "/ki/assets/generated/selection/{movie}-frames.bin",'
                )
            self.assertEqual([message for _, message in events[before:]], ["Preparing FMVs…"] * 5)
            self.assertEqual(progress.percent, 85 if cold else 55)
            progress.observe("All assets are ready.")
            progress.observe("Optional packs, from sources/ki2013/")
            self.assertIn("Compiling", events[-1][1])
            progress.observe("    [MSYM] Killer-Instinct.msym")
            progress.observe("Ready: output/Killer-Instinct.z64")
            numbers = [percent for percent, message in events]
            self.assertEqual(numbers, sorted(set(numbers)))
            self.assertEqual(numbers[-1], 99)


class SetupTest(unittest.TestCase):
    def test_platform_packages(self):
        for system, distro, suffix in [
            ("darwin", "", ".dmg"),
            ("win32", "", ".exe"),
            ("linux", "ubuntu", None),
            ("linux", "fedora", None),
            ("linux", "steamos", None),
        ]:
            with (
                mock.patch.object(sys, "platform", system),
                mock.patch.object(docker_setup.platform, "machine", return_value="x86_64"),
                mock.patch.object(
                    docker_setup.platform,
                    "freedesktop_os_release",
                    return_value={"ID": distro},
                    create=True,
                ),
            ):
                package = docker_setup.installer()
                if suffix:
                    self.assertTrue(package[1].endswith(suffix))
                else:
                    self.assertIsNone(package)

    def test_mac_install_cleanup(self):
        for failure in (None, "codesign", "osascript"):
            with self.subTest(failure=failure), tempfile.TemporaryDirectory() as tmp:
                image = Path(tmp) / "Docker.dmg"
                image.touch()
                calls = []

                def run(tool, *args):
                    calls.append((Path(tool).name, *args))
                    if calls[-1][0] == failure:
                        raise RuntimeError("Rejected")

                with mock.patch.object(docker_setup, "mac_command", run):
                    if failure:
                        with self.assertRaisesRegex(RuntimeError, "Rejected"):
                            docker_setup.install_mac(image)
                    else:
                        docker_setup.install_mac(image)
                self.assertIn("-nobrowse", calls[0])
                self.assertIn("-readonly", calls[0])
                mount = calls[0][-2]
                self.assertEqual(calls[-1], ("hdiutil", "detach", mount))
                self.assertFalse(Path(mount).exists())
                self.assertFalse(image.exists())
                self.assertEqual(any(c[0] == "osascript" for c in calls), failure != "codesign")
                if failure != "codesign":
                    script = next(c for c in calls if c[0] == "osascript")
                    self.assertIn(
                        'with prompt "KI Builder wants to install Docker Desktop." with administrator privileges',
                        script[4],
                    )
                self.assertNotIn("--accept-license", str(calls))

    def test_verified_installer_only(self):
        digest = hashlib.sha256(b"installer").hexdigest()

        def fetch(url, **kwargs):
            if url.endswith("checksums.txt"):
                return io.BytesIO(f"{digest} *Docker.dmg\n".encode())
            response = io.BytesIO(data)
            response.headers = headers
            return response

        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.object(docker_setup, "urlopen", fetch),
        ):
            args = (("mac/main/arm64", "Docker.dmg"), Path(tmp), Event(), mock.Mock())
            headers = {}
            data = b"corrupt"
            with self.assertRaisesRegex(RuntimeError, "verification failed"):
                docker_setup.download(*args)
            self.assertFalse(list(Path(tmp).iterdir()))
            data = b"installer"
            for headers, total in [
                ({}, None),
                ({"Content-Length": "bad"}, None),
                ({"Content-Length": "9"}, 9),
            ]:
                with self.subTest(headers=headers):
                    args[-1].reset_mock()
                    self.assertEqual(docker_setup.download(*args).read_bytes(), data)
                    self.assertEqual(
                        args[-1].call_args_list,
                        [mock.call((0, total)), mock.call((len(data), total))],
                    )


class SessionTest(unittest.TestCase):
    def setUp(self):
        self.session = docker_session.DockerSession("docker", mock.Mock())
        self.session.env = {}
        self.session.command = mock.Mock(side_effect=self.command)
        self.running = False
        self.busy = False
        self.containers = ""
        self.token = "first"
        self.host = "unix:///var/run/docker.sock"
        for patch in (
            mock.patch.object(sys, "platform", "win32"),
            mock.patch.object(docker_session.time, "sleep"),
            mock.patch.object(
                docker_session,
                "processes",
                side_effect=lambda: ({self.token} if self.running else set(), self.busy),
            ),
        ):
            patch.start()
            self.addCleanup(patch.stop)

    def command(self, *args, **kwargs):
        if args[0] == "/usr/bin/osascript":
            return "com.apple.finder"
        if args[0] == "open":
            self.running = True
            return ""
        if args[1] == "info":
            return "engine" if self.running else None
        if args[1] == "context":
            return "desktop-linux" if args[2] == "show" else self.host
        if args[1] == "ps":
            return self.containers
        if args[2] == "status":
            return '{"Status":"stopped"}'
        if args[2] in ("start", "stop"):
            self.running = args[2] == "start"
            return ""
        self.fail(args)

    def test_start_and_close_only_on_demand(self):
        for system in ("darwin", "win32"):
            with mock.patch.object(sys, "platform", system):
                self.session.start()
                self.assertTrue(self.running)
                self.session.start()
                self.session.finish()
                self.assertFalse(self.running)
        self.session.command.assert_any_call("docker", "desktop", "start", "--detach")
        self.session.command.assert_any_call(
            "docker", "desktop", "stop", "--timeout", "25", timeout=30
        )

    def test_linux_host_services_are_untouched(self):
        with mock.patch.object(sys, "platform", "linux"):
            self.session.start()
            self.session.finish(requested=True)
        self.session.command.assert_not_called()

    def test_mac_first_launch_uses_bundled_plugin(self):
        with (
            mock.patch.object(sys, "platform", "darwin"),
            mock.patch.object(docker_session, "MAC_APP") as app,
            mock.patch.object(docker_session, "MAC_DESKTOP_PLUGIN") as plugin,
        ):
            app.is_dir.return_value = False
            plugin.is_file.return_value = True
            self.session.start()
            self.assertTrue(self.running)
            self.session.finish()
            self.assertFalse(self.running)
            self.session.command.assert_any_call(str(plugin), "desktop", "start", "--detach")
            self.session.command.assert_any_call(
                str(plugin), "desktop", "stop", "--timeout", "25", timeout=30
            )

    def test_mac_returns_focus_only_after_launch_when_docker_is_frontmost(self):
        for bundle in ("com.docker.docker", "com.electron.dockerdesktop", "com.apple.finder", None):
            with (
                self.subTest(bundle=bundle),
                mock.patch.object(sys, "platform", "darwin"),
                mock.patch.object(docker_session, "MAC_APP"),
            ):
                self.running = False
                self.session.send.reset_mock()

                def command(*args, **kwargs):
                    if args[0] == "/usr/bin/osascript":
                        return bundle
                    return self.command(*args, **kwargs)

                self.session.command.side_effect = command
                self.session.start()
                self.session.start()
                expected = int(bundle in ("com.docker.docker", "com.electron.dockerdesktop"))
                self.assertEqual(
                    self.session.send.call_args_list.count(mock.call("docker-focus", None)),
                    expected,
                )

    def test_mac_waits_for_engine_without_desktop_status(self):
        for starting in (False, True):
            with (
                self.subTest(starting=starting),
                mock.patch.object(sys, "platform", "darwin"),
                mock.patch.object(docker_session, "MAC_APP") as app,
                mock.patch.object(
                    docker_session,
                    "processes",
                    return_value=({"pid"} if starting else set(), False),
                ),
                mock.patch.object(self.session, "desktop_state") as status,
                mock.patch.object(
                    self.session,
                    "engine",
                    side_effect=[
                        None,
                        subprocess.TimeoutExpired("info", 10),
                        None,
                        "engine",
                        "engine",
                    ],
                ) as engine,
            ):
                self.session.command.reset_mock()
                self.session.start()
                status.assert_not_called()
                self.assertGreaterEqual(engine.call_count, 4)
                self.assertEqual(
                    mock.call("open", "-gj", str(app)) in self.session.command.call_args_list,
                    not starting,
                )

    def test_windows_waits_for_existing_startup_without_taking_ownership(self):
        for pids, state in [({"pid"}, "stopped"), (set(), "starting"), (None, "running")]:
            with (
                self.subTest(pids=pids, state=state),
                mock.patch.object(sys, "platform", "win32"),
                mock.patch.object(docker_session, "processes", return_value=(pids, False)),
                mock.patch.object(self.session, "desktop_state", return_value=state),
                mock.patch.object(self.session, "desktop") as desktop,
                mock.patch.object(
                    self.session, "engine", side_effect=[None, None, "engine"]
                ) as engine,
            ):
                self.session.start()
                self.assertEqual(engine.call_count, 3)
                self.assertIsNone(self.session.owner)
                self.session.finish()
                desktop.assert_not_called()

    def test_windows_start_race_waits_for_engine(self):
        with (
            mock.patch.object(sys, "platform", "win32"),
            mock.patch.object(self.session, "desktop_state", return_value="stopped"),
            mock.patch.object(self.session, "desktop", return_value="Already starting") as desktop,
            mock.patch.object(self.session, "engine", side_effect=[None, None, "engine"]) as engine,
        ):
            self.session.start()
            self.assertEqual(engine.call_count, 3)
            self.assertIsNone(self.session.owner)
            self.session.finish()
            desktop.assert_called_once_with("start", "--detach")

    def test_windows_first_launch_without_plugin(self):
        with tempfile.TemporaryDirectory() as tmp:
            app = Path(tmp) / "Docker Desktop.exe"
            app.touch()
            with (
                mock.patch.object(self.session, "desktop_state", return_value=""),
                mock.patch.object(self.session, "engine", side_effect=[None, "engine"]),
                mock.patch.object(docker_session, "windows_folders", return_value=[app.parent]),
                mock.patch.object(subprocess, "Popen") as launch,
            ):
                self.session.start()
                launch.assert_called_once_with(
                    [str(app)], env=self.session.env, **docker_setup.FLAGS
                )
                self.assertIsNone(self.session.owner)

    def test_leave_active_or_uncertain_sessions_alone(self):
        for case in ("existing", "client", "container", "unknown", "restarted"):
            with self.subTest(case=case):
                self.running = case == "existing"
                self.busy = False
                self.session.start()
                self.busy = case == "client"
                self.containers = {"container": "abc", "unknown": None}.get(case, "")
                if case == "restarted":
                    self.token = "second"
                self.session.finish()
                self.assertTrue(self.running)

    def test_explicit_quit_can_close_existing_idle_desktop(self):
        self.running = True
        self.session.start()
        with mock.patch.object(self.session, "desktop_state", return_value="running"):
            self.containers = "busy"
            self.session.finish(requested=True)
            self.assertTrue(self.running)
            self.containers = ""
            self.session.finish(requested=True)
            self.assertFalse(self.running)

    def test_remote_context(self):
        self.host = "ssh://remote"
        self.session.start()
        self.assertFalse(self.running)


class DownloadTest(unittest.TestCase):
    def test_download_exact_commit_and_verify_cache(self):
        data = io.BytesIO()
        with zipfile.ZipFile(data, "w") as archive:
            archive.writestr("killer-instinct-abc/version.mk", "KI_VERSION := 1.0.1")
            archive.writestr("killer-instinct-abc/compose.yaml", "test")
        with zipfile.ZipFile(data) as archive:
            release = dict(
                commit="abc",
                version="1.0.1",
                digest=builder_source.digest(archive, "killer-instinct-abc/"),
            )

        def download(commit, stream, cancel):
            self.assertEqual(commit, "abc")
            stream.write(data.getvalue())

        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.object(builder_source, "download", side_effect=download) as fetch,
        ):
            root = Path(tmp)
            for i in range(3):
                if i == 2:
                    (root / "cache/abc.zip").write_bytes(b"damaged")
                source = builder_source.checkout(
                    root, root / str(i), release, lambda *_: None, Event()
                )
                self.assertEqual((source / "compose.yaml").read_text(), "test")
            self.assertEqual(fetch.call_count, 2)
            with self.assertRaisesRegex(ValueError, "do not match"):
                builder_source.extract(
                    root / "cache/abc.zip", dict(release, digest="bad"), root / "bad"
                )
            self.assertFalse((root / "bad").exists())


class GameReleaseTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.preview = {"version": "1.0.1", "commit": "a" * 40}
        self.commit = "b" * 40
        self.files = {
            "version.mk": b"KI_VERSION := 1.10.0",
            "compose.yaml": b"test",
            "Dockerfile": b"test",
        }

    def release(self):
        tree = [
            dict(
                path=name,
                type="blob",
                sha=hashlib.sha1(
                    b"blob %d\0" % len(data) + data, usedforsecurity=False
                ).hexdigest(),
            )
            for name, data in self.files.items()
        ]
        with mock.patch.object(
            game_releases,
            "fetch",
            side_effect=[self.commit.encode(), json.dumps(dict(tree=tree, truncated=False))],
        ):
            return game_releases.resolve("v1.10.0")

    def archive(self):
        cache = self.root / "cache"
        cache.mkdir(exist_ok=True)
        path = cache / (self.commit + ".zip")
        with zipfile.ZipFile(path, "w") as archive:
            for name, data in self.files.items():
                archive.writestr(f"killer-instinct-{self.commit}/{name}", data)
        return path

    def test_latest_stable_game_across_pages(self):
        def entry(tag, draft=False, prerelease=False):
            return dict(tag_name=tag, draft=draft, prerelease=prerelease)

        page = [entry("ki-builder-v9.0.0")] * 95 + [
            entry("v1.9.0"),
            entry("v3.0.0", draft=True),
            entry("v2.0.0", prerelease=True),
            entry("v4.0.0-beta.1"),
            entry("v5.0.0/../main"),
        ]
        with mock.patch.object(
            game_releases, "fetch", side_effect=[json.dumps(page), json.dumps([entry("v1.10.0")])]
        ):
            self.assertEqual(game_releases.latest_tag(), "v1.10.0")

    def test_preview_and_pin(self):
        with mock.patch.object(game_releases, "fetch", return_value=b"[]") as fetch:
            self.assertEqual(
                game_releases.select(self.root, self.preview, pinned=True)[0], self.preview
            )
            fetch.assert_not_called()
            selected, note = game_releases.select(self.root, self.preview)
            self.assertEqual(selected, self.preview)
            self.assertIn("Preview", note)

    def test_offline_cache_is_verified_before_extraction(self):
        release = self.release()
        path = self.archive()
        game_releases.remember(path.parent, release)
        with (
            mock.patch.object(game_releases, "fetch", side_effect=OSError),
            mock.patch.object(
                builder_source, "download", side_effect=AssertionError("Unexpected network request")
            ),
        ):
            choice, note = game_releases.select(self.root, self.preview)
            self.assertEqual(choice, release)
            self.assertIn("cached", note)
            source = builder_source.checkout(
                self.root, self.root / "good", choice, lambda *_: None, Event()
            )
            self.assertTrue((source / "compose.yaml").is_file())
            self.files["Dockerfile"] = b"changed"
            with self.assertRaisesRegex(ValueError, "do not match"):
                builder_source.extract(self.archive(), choice, self.root / "bad")
            self.assertFalse((self.root / "bad").exists())
            path.unlink()
            self.assertEqual(game_releases.select(self.root, self.preview)[0], self.preview)

    def test_wrong_game_version_and_future_builder(self):
        with self.assertRaisesRegex(ValueError, "Unexpected source version"):
            builder_source.extract(
                self.archive(), dict(self.release(), version="1.0.0"), self.root / "bad"
            )
        self.files["tools/ki-builder/minimum-build.txt"] = b"99999"
        with self.assertRaisesRegex(RuntimeError, "newer KI Builder"):
            builder_source.extract(self.archive(), self.release(), self.root / "bad")
        self.assertFalse((self.root / "bad").exists())

    def test_build_uses_displayed_release(self):
        release = self.release()
        self.archive()
        with (
            mock.patch.object(builder, "ROOT", self.root),
            mock.patch.object(builder_source, "FROZEN", True),
        ):
            job = builder.Build(
                next(iter(builder.TARGETS)), [], mock.Mock(), session=mock.Mock(), release=release
            )
            with (
                mock.patch.object(job, "check"),
                mock.patch.object(
                    builder, "prepare", side_effect=RuntimeError("stop after checkout")
                ) as prepare,
            ):
                job.run()
                prepare.assert_called_once()
            self.assertEqual(game_releases.cached(self.root / "cache"), release)


class BuilderTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        for patch in (
            mock.patch.object(builder, "ROOT", self.root),
            mock.patch.object(builder, "docker_path", return_value="docker"),
        ):
            patch.start()
            self.addCleanup(patch.stop)
        self.events = []
        self.files = [self.root / "a game.zip", self.root / "disk.raw"]
        for path in self.files:
            path.write_text(path.name)

    def job(self, target, **kwargs):
        return builder.Build(target, self.files, lambda *event: self.events.append(event), **kwargs)

    def test_interrupted_source_download_finishes_job(self):
        session = mock.Mock()
        job = self.job(next(iter(builder.TARGETS)), session=session)
        with (
            mock.patch.object(job, "check"),
            mock.patch.object(builder_source, "FROZEN", True),
            mock.patch.object(
                builder_source, "RELEASE", dict(commit="abc", version="1.0"), create=True
            ),
            mock.patch.object(builder_source, "download", side_effect=IncompleteRead(b"partial")),
            mock.patch.object(job, "compose") as compose,
        ):
            job.run()
        compose.assert_not_called()
        session.finish.assert_not_called()
        terminal = [kind for kind, _ in self.events if kind in {"ready", "error", "cancelled"}]
        self.assertEqual(terminal, ["error"])
        self.assertIn("download", self.events[-1][1].lower())
        self.assertFalse(list((self.root / "build").iterdir()))
        self.assertFalse(list((self.root / "cache").iterdir()))

    def test_announcer_folder(self):
        folder = self.root / "Announcer"
        nested = folder / "subfolder"
        nested.mkdir(parents=True)
        for path in (
            folder / "clip.wav",
            nested / "clip.wav",
            nested / "pack.ZIP",
            nested / "notes.txt",
            nested / "album.mp3",
        ):
            path.write_text(path.name)
        stage = self.root / "staged"
        with self.assertRaises(ValueError):
            builder.prepare(stage, [*self.files, folder])
        self.assertFalse(stage.exists())
        builder.prepare(stage, self.files)
        announcer.stage(
            stage / "sources/selected-voices",
            {
                "ultra-combo": (folder / "clip.wav", announcer.digest(folder / "clip.wav")),
                "combo-breaker": (nested / "clip.wav", announcer.digest(nested / "clip.wav")),
            },
        )
        self.assertCountEqual(
            [p.name for p in (stage / "sources").rglob("*") if p.is_file()],
            ["ultra-combo", "combo-breaker"],
        )

    def test_reject_custom_year(self):
        year = self.root / "spoken.wav"
        year.write_bytes(b"selected")
        for enabled in (True, False):
            with self.assertRaisesRegex(ValueError, "Custom release year"):
                self.job(
                    next(iter(builder.TARGETS)),
                    narration_2025=enabled,
                    voices={"year": (year, announcer.digest(year))},
                )

    def test_menu_requires_summercart_and_verified_download(self):
        summer, everdrive = builder.TARGETS
        with self.assertRaisesRegex(ValueError, "SummerCart64"):
            self.job(everdrive, include_menu=True)
        job = self.job(summer, include_menu=True)
        with (
            mock.patch.object(job, "check"),
            mock.patch.object(
                builder_source, "open_download", return_value=io.BytesIO(b"bad")
            ) as download,
            mock.patch.object(job, "run_docker") as docker,
        ):
            job.run()
        download.assert_called_once_with(builder_source.MENU_URL)
        docker.assert_not_called()
        self.assertEqual(self.events[-1][0], "error")
        self.assertIn("v0.4.0", self.events[-1][1])
        self.assertFalse(job.menu_output.exists())

    def test_menu_download_checks_digest_size_and_cancellation(self):
        stock = bytearray(builder_source.MENU_SIZE)
        stock[759392:759398] = b"assets"
        with (
            mock.patch.object(builder_source, "MENU_SHA256", hashlib.sha256(stock).hexdigest()),
            mock.patch.object(builder_source, "open_download", return_value=io.BytesIO(stock)),
        ):
            filesystem = builder_source.menu_filesystem(Event())
            self.assertEqual(len(filesystem), 2518410)
            self.assertEqual(filesystem[:6], b"assets")
        for data in (stock, stock + b"extra"):
            with mock.patch.object(builder_source, "open_download", return_value=io.BytesIO(data)):
                with self.assertRaisesRegex(ValueError, "verification"):
                    builder_source.menu_filesystem(Event())
        with mock.patch.object(builder_source, "open_download", side_effect=IncompleteRead(b"")):
            with self.assertRaisesRegex(RuntimeError, "download failed"):
                builder_source.menu_filesystem(Event())
        cancel = Event()
        cancel.set()
        with mock.patch.object(builder_source, "open_download", return_value=io.BytesIO(stock)):
            self.assertIsNone(builder_source.menu_filesystem(cancel))

    def test_menu_isolated_and_published_only_after_rom_success(self):
        summer = next(iter(builder.TARGETS))
        stock = self.root / builder.MENU_NAME
        stock.write_bytes(b"original")
        menu = b"\x80\x37\x12\x40patched-assets"

        def build(command, work, env, observe, *, container=None):
            if command[1] == "compose":
                self.assertEqual(container, job.name)
                self.assertEqual(job.menu_output.read_bytes(), b"previous")
                staged = work / env["KI_BUILDER_OUTPUT"] / job.output.name
                self.assertNotEqual(staged, job.output)
                if frozen:
                    self.assertEqual(staged.parent, work / "output")
                staged.write_bytes(b"rom")
                self.assertEqual(job.output.read_bytes(), b"previous rom")
                observe(f"Ready: output/{job.output.name}\n")
                return 1 if fail else 0
            self.assertEqual(command[1], "build")
            context = work / command[-1]
            self.assertEqual([p.name for p in context.iterdir()], ["N64FlashcartMenu.dfs"])
            self.assertEqual((context / "N64FlashcartMenu.dfs").read_bytes(), b"assets")
            (work / "patched").mkdir()
            (work / "patched" / builder.MENU_NAME).write_bytes(menu)
            return 0

        for frozen, fail in product((False, True), repeat=2):
            with self.subTest(frozen=frozen, fail=fail):
                job = self.job(summer, include_menu=True)
                job.output.parent.mkdir(exist_ok=True)
                job.output.write_bytes(b"previous rom")
                job.menu_output.write_bytes(b"previous")
                with (
                    mock.patch.object(job, "check"),
                    mock.patch.object(builder_source, "FROZEN", frozen),
                    mock.patch.object(builder_source, "RELEASE", {}, create=True),
                    mock.patch.object(
                        builder_source, "checkout", side_effect=lambda root, work, *_: work / "src"
                    ),
                    mock.patch.object(builder_source, "menu_filesystem", return_value=b"assets"),
                    mock.patch.object(job, "run_docker", side_effect=build),
                ):
                    job.run()
                self.assertEqual(self.events[-1][0], "error" if fail else "ready")
                self.assertEqual(job.menu_output.read_bytes(), b"previous" if fail else menu)
                self.assertEqual(stock.read_bytes(), b"original")
                self.assertEqual(job.output.read_bytes(), b"previous rom" if fail else b"rom")

    def test_publish_failure_restores_the_pair_and_late_cancel_finishes_it(self):
        replace = Path.replace

        def move(path, target):
            if path.parent.name == "patched":
                if action == "menu locked":
                    raise PermissionError("menu locked")
                if action == "late cancel":
                    job.cancel.set()
            if target == job.output and action == "rom locked":
                raise PermissionError("rom locked")
            return replace(path, target)

        def menu(source, work):
            (work / "patched").mkdir()
            (work / "patched" / builder.MENU_NAME).write_bytes(b"new menu")

        def compose(source, folder):
            rom = folder / job.output.name
            rom.write_bytes(b"new rom")
            if action == "cancel":
                job.cancel.set()
            return rom

        outcomes = {
            "menu locked": "error",
            "rom locked": "error",
            "cancel": "cancelled",
            "late cancel": "ready",
        }
        for action, existing in product(outcomes, (False, True)):
            with self.subTest(action=action, existing=existing):
                job = self.job(next(iter(builder.TARGETS)), include_menu=True)
                job.output.parent.mkdir(exist_ok=True)
                job.output.write_bytes(b"old rom")
                job.menu_output.unlink(missing_ok=True)
                if existing:
                    job.menu_output.write_bytes(b"old menu")
                with (
                    mock.patch.object(job, "check"),
                    mock.patch.object(job, "build_menu", side_effect=menu),
                    mock.patch.object(job, "compose", side_effect=compose),
                    mock.patch.object(Path, "replace", move),
                ):
                    job.run()
                self.assertEqual(self.events[-1][0], outcomes[action])
                ready = outcomes[action] == "ready"
                self.assertEqual(job.output.read_bytes(), b"new rom" if ready else b"old rom")
                if ready or existing:
                    self.assertEqual(
                        job.menu_output.read_bytes(), b"new menu" if ready else b"old menu"
                    )
                else:
                    self.assertFalse(job.menu_output.exists())
                self.assertFalse(list(job.output.parent.glob("*.bak")))

    def test_both_targets_and_audio(self):
        clips = {}
        for slot in announcer.SLOTS:
            path = self.root / f"{slot}.wav"
            path.write_text(slot)
            clips[slot] = (path, announcer.digest(path))
        choices = [(), ("ultra-combo",), ("combo-breaker",), tuple(clips)]
        for target, narration, enabled in product(builder.TARGETS, ("2025", "original"), choices):
            with self.subTest(target=target, narration=narration, enabled=enabled):
                self.events.clear()
                voices = {slot: clips[slot] for slot in enabled}
                job = self.job(target, narration_2025=narration == "2025", voices=voices)

                self.assertIsNone(job.menu_output)

                def compose(command, cwd, env, **kwargs):
                    flag = "KI_BUILDER_YEAR=" + narration
                    voice_flag = "KI_BUILDER_VOICES=1"
                    if enabled:
                        self.assertIn(voice_flag, command)
                        self.assertEqual(command[command.index(voice_flag) - 1], "-e")
                    else:
                        self.assertNotIn(voice_flag, command)
                    self.assertIn(flag, command)
                    self.assertEqual(command[command.index(flag) - 1], "-e")
                    self.assertEqual(command[-1], job.service)
                    self.assertIn("--build", command)
                    self.assertEqual(cwd, self.root)
                    roms = cwd / env["KI_BUILDER_ROMS"]
                    sources = cwd / env["KI_BUILDER_SOURCES"]
                    self.assertCountEqual(
                        [p.read_text() for p in roms.rglob("*") if p.is_file()],
                        [p.name for p in self.files],
                    )
                    self.assertTrue(sources.is_dir())
                    self.assertFalse((sources / "soundtrack").exists())
                    self.assertFalse((sources / "selected-voices/year").exists())
                    self.assertEqual(
                        {
                            p.relative_to(sources).as_posix(): p.read_text()
                            for p in sources.rglob("*")
                            if p.is_file()
                        },
                        {f"selected-voices/{slot}": slot for slot in enabled},
                    )
                    staged = cwd / env["KI_BUILDER_OUTPUT"] / job.output.name
                    self.assertNotEqual(staged, job.output)
                    staged.write_bytes(b"fixture")
                    proc = mock.MagicMock()
                    proc.__enter__.return_value = proc
                    proc.poll.return_value = proc.returncode = 0
                    proc.stdout = io.StringIO(
                        f"  N64 KI (2013) Ultra: found\nReady: output/{job.output.name}\n"
                    )
                    return proc

                with (
                    mock.patch.object(job, "check"),
                    mock.patch.object(builder.subprocess, "Popen", side_effect=compose),
                ):
                    job.run()
                self.assertEqual(self.events[-1], ("ready", str(job.output)))
                self.assertEqual(job.output.read_bytes(), b"fixture")
                self.assertIn(("log", "  N64 KI (2013) Ultra: found\n"), self.events)
                self.assertFalse(any(kind == "audio" for kind, _ in self.events))
                self.assertIn(("progress", (99, "Finishing the build…")), self.events)
                self.assertFalse(list((self.root / "build").iterdir()))

    def test_window_session_remains_open_after_build_error(self):
        session = mock.Mock()
        job = self.job(next(iter(builder.TARGETS)), session=session)
        with mock.patch.object(job, "check", side_effect=RuntimeError("failed")):
            job.run()
        self.assertEqual(self.events[-1], ("error", "failed"))
        session.finish.assert_not_called()

    def test_old_rom_does_not_count_as_success(self):
        job = self.job(next(iter(builder.TARGETS)))
        job.output.parent.mkdir()
        job.output.write_bytes(b"old")
        with (
            mock.patch.object(job, "check"),
            mock.patch.object(builder.subprocess, "Popen") as popen,
        ):
            proc = popen.return_value.__enter__.return_value
            proc.stdout = io.StringIO("Docker error\n")
            proc.returncode = proc.poll.return_value = 1
            job.run()
        self.assertEqual(self.events[-1][0], "error")
        self.assertEqual(job.output.read_bytes(), b"old")

    def test_missing_docker(self):
        job = self.job(next(iter(builder.TARGETS)))
        job.docker = None
        job.run()
        self.assertEqual(self.events[-1][0], "error")
        self.assertIn("Install Docker", self.events[-1][1])

    def test_cancel_before_build(self):
        job = self.job(next(iter(builder.TARGETS)))
        job.cancel.set()
        with mock.patch.object(job, "check"), mock.patch.object(job, "compose") as compose:
            job.run()
        compose.assert_not_called()
        self.assertEqual(self.events[-1][0], "cancelled")


if __name__ == "__main__":
    unittest.main()
