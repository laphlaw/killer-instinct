"""Exercise the desktop build handoff without Docker or arcade data."""

import hashlib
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

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/docker"))
import announcer  # noqa: E402
import builder  # noqa: E402
import builder_source  # noqa: E402


import docker_session  # noqa: E402
import docker_setup  # noqa: E402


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

    def test_custom_year(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "year.wav"
            for frames in (43750, 43751):
                with wave.open(str(source), "wb") as audio:
                    audio.setparams((1, 2, 31250, 0, "NONE", "not compressed"))
                    audio.writeframes(bytes(frames * 2))
                if frames == 43750:
                    self.assertEqual(
                        announcer.inspect_clip("year", source), announcer.digest(source)
                    )
                else:
                    with self.assertRaisesRegex(ValueError, "too long"):
                        announcer.inspect_clip("year", source)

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
            ("linux", "ubuntu", ".deb"),
            ("linux", "fedora", ".rpm"),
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
                self.assertNotIn("--accept-license", str(calls))

    def test_verified_installer_only(self):
        digest = hashlib.sha256(b"installer").hexdigest()

        def fetch(url, **kwargs):
            if url.endswith("checksums.txt"):
                return io.BytesIO(f"{digest} *Docker.dmg\n".encode())
            return io.BytesIO(data)

        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.object(docker_setup, "urlopen", fetch),
        ):
            args = (("mac/main/arm64", "Docker.dmg"), Path(tmp), Event(), mock.Mock())
            data = b"corrupt"
            with self.assertRaisesRegex(RuntimeError, "verification failed"):
                docker_setup.download(*args)
            self.assertFalse(list(Path(tmp).iterdir()))
            data = b"installer"
            self.assertEqual(docker_setup.download(*args).read_bytes(), data)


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
        if args[1] == "info":
            return "engine" if self.running else None
        if args[1] == "context":
            return "desktop-linux" if args[2] == "show" else self.host
        if args[1] == "ps":
            return self.containers
        if args[2] == "status":
            return '{"Status":"stopped"}'
        if args[2] == "show":
            return {
                "--property=InvocationID": self.token,
                "--property=ActiveState": "inactive",
                "--property=LoadState": "loaded",
            }[args[4]]
        if args[2] in ("start", "stop"):
            self.running = args[2] == "start"
            return ""
        self.fail(args)

    def test_start_and_close_only_on_demand(self):
        for system in ("darwin", "win32", "linux"):
            with mock.patch.object(sys, "platform", system):
                self.session.unit = None
                self.session.start()
                self.assertTrue(self.running)
                self.session.start()
                self.session.finish()
                self.assertFalse(self.running)
        self.session.command.assert_any_call(
            "systemctl", "--user", "start", "--no-block", "docker-desktop.service"
        )
        self.session.command.assert_any_call(
            "systemctl", "--user", "stop", "docker-desktop.service"
        )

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
        self.files = [[], [], [], []]
        for i, name in enumerate(["a game.zip", "disk.raw", "clip.wav", "album.zip"]):
            path = self.root / name
            path.write_text(name)
            self.files[i].append(path)

    def job(self, target, **kwargs):
        return builder.Build(target, self.files, lambda *event: self.events.append(event), **kwargs)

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
        self.files[2] = [folder]
        stage = self.root / "staged"
        builder.prepare(stage, self.files[:3])
        self.assertCountEqual(
            [p.name for p in (stage / "sources/ki2013").rglob("*") if p.is_file()],
            ["clip.wav", "clip.wav", "pack.ZIP"],
        )

    def test_both_targets_and_audio(self):
        for target, narration in product(builder.TARGETS, ("2025", "original", "custom")):
            with self.subTest(target=target, narration=narration):
                year = self.root / "spoken.wav"
                year.write_bytes(b"selected")
                voices = {"year": (year, announcer.digest(year))} if narration != "2025" else {}
                job = self.job(target, narration_2025=narration != "original", voices=voices)

                def compose(command, cwd, env, **kwargs):
                    flag = "KI_BUILDER_YEAR=" + narration
                    self.assertEqual("KI_BUILDER_VOICES=1" in command, narration == "custom")
                    selected = cwd / env["KI_BUILDER_SOURCES"] / "selected-voices/year"
                    self.assertEqual(selected.exists(), narration == "custom")
                    if narration == "custom":
                        self.assertEqual(selected.read_bytes(), year.read_bytes())
                    self.assertIn(flag, command)
                    self.assertEqual(command[command.index(flag) - 1], "-e")
                    self.assertEqual(command[-1], job.service)
                    self.assertIn("--build", command)
                    self.assertEqual(cwd, self.root)
                    for key, files in [
                        ("KI_BUILDER_ROMS", self.files[:2]),
                        ("KI_BUILDER_SOURCES", self.files[2:3]),
                    ]:
                        staged = [
                            p for p in (cwd / env[key]).rglob("*") if p.is_file() and p != selected
                        ]
                        self.assertCountEqual(
                            [p.read_text() for p in staged],
                            [p.name for group in files for p in group],
                        )
                    self.assertFalse((cwd / env["KI_BUILDER_SOURCES"] / "soundtrack").exists())
                    job.output.parent.mkdir(exist_ok=True)
                    job.output.write_bytes(b"fixture")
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
                self.assertIn(("log", "  N64 KI (2013) Ultra: found\n"), self.events)
                self.assertFalse(any(kind == "audio" for kind, _ in self.events))
                self.assertIn(("progress", (99, "Finishing the build…")), self.events)
                self.assertFalse(list((self.root / "build").iterdir()))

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
