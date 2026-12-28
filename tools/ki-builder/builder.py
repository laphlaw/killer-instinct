"""Run the cartridge build with only the files selected in the desktop window."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import threading
import uuid
import zipfile

import announcer
import builder_source
from build_progress import BuildProgress
from docker_session import DockerSession
from docker_setup import FLAGS as PROCESS_FLAGS, docker_path

ROOT = builder_source.ROOT
TARGETS = {
    "Nintendo 64  /  SummerCart64 v2.20.2": ("summercart", "Killer-Instinct.z64"),
    "Nintendo 64  /  EverDrive 64 v2.5": ("everdrive", "Killer-Instinct-ED-v2.5.z64"),
}


def prepare(folder, arcade_files):
    """Stage the two selected arcade files separately from any enabled audio files."""
    if len(arcade_files) != 2:
        raise ValueError("Select the boot and sound ROMs and the hard disk.")
    (folder / "sources").mkdir(parents=True)
    for index, path in enumerate(arcade_files):
        if not path.is_file():
            raise FileNotFoundError(f"Cannot find {path}")
        # Separate folders preserve duplicate names from different sources.
        target = folder / "roms" / str(index) / path.name
        target.parent.mkdir(parents=True)
        try:
            os.link(path.resolve(), target)
        except OSError:
            shutil.copyfile(path, target)


class Build:
    def __init__(
        self, target, arcade_files, send, session=None, *, voices=None, narration_2025=True
    ):
        self.service, filename = TARGETS[target]
        self.output = ROOT / "output" / filename
        self.arcade_files = tuple(arcade_files)
        self.voices = dict(voices or {})
        if "year" in self.voices:
            raise ValueError("Custom release year clips are not supported.")
        self.narration_2025 = narration_2025
        self.send = send
        self.progress = BuildProgress(send)
        self.cancel = threading.Event()
        self.name = "ki-builder-" + uuid.uuid4().hex
        self.owns_session = session is None
        self.session = session or DockerSession(docker_path(), send)
        self.docker = self.session.docker
        self.env = self.session.env

    def check(self):
        if not self.docker:
            raise RuntimeError("Install Docker with Compose, then restart the builder.")
        self.session.start()
        for args, hint in [
            (["compose", "version"], "Docker Compose is missing. Install the Compose plugin."),
            (["info", "--format", "{{.OSType}}"], "Start Docker and try again."),
        ]:
            result = subprocess.run(
                [self.docker, *args],
                capture_output=True,
                env=self.env,
                text=True,
                timeout=20,
                **PROCESS_FLAGS,
            )
            if result.returncode:
                self.send("log", result.stderr)
                raise RuntimeError(hint)
            if args[0] == "info" and result.stdout.strip() != "linux":
                raise RuntimeError("Switch Docker to Linux containers and try again.")

    def run(self):
        try:
            self.progress.advance(1, "Checking Docker and Compose…")
            self.check()
            (ROOT / "build").mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="ki-inputs-") as tmp:
                work = Path(tmp)
                source = ROOT
                if builder_source.FROZEN:
                    source = builder_source.checkout(
                        ROOT, work, builder_source.RELEASE, self.send, self.cancel
                    )
                if not self.cancel.is_set():
                    self.progress.advance(3, "Preparing selected files…")
                    folder = source / "build/inputs" if builder_source.FROZEN else work
                    prepare(folder, self.arcade_files)
                    announcer.stage(folder / "sources/selected-voices", self.voices)
                    if not self.cancel.is_set():
                        self.compose(source, folder)
                        if builder_source.FROZEN and not self.cancel.is_set():
                            self.output.parent.mkdir(exist_ok=True)
                            (source / "output" / self.output.name).replace(self.output)
            result = (
                ("cancelled", "Build cancelled.")
                if self.cancel.is_set()
                else ("ready", str(self.output))
            )
        except (
            OSError,
            RuntimeError,
            ValueError,
            zipfile.BadZipFile,
            subprocess.SubprocessError,
        ) as exc:
            result = ("error", str(exc))
        finally:
            if self.owns_session:
                self.session.finish()
        self.send(*result)

    def compose(self, source, folder):
        output = source / "output" / self.output.name
        # Compose resolves relative paths against compose.yaml on every platform.
        inputs = "./" + folder.relative_to(source).as_posix()
        env = dict(
            self.env,
            KI_BUILDER_ROMS=inputs + "/roms",
            KI_BUILDER_SOURCES=inputs + "/sources",
            BUILDKIT_PROGRESS="plain",
        )
        command = [
            self.docker,
            "compose",
            "-f",
            "compose.yaml",
            "run",
            "--rm",
            "--build",
            "-T",
            "--name",
            self.name,
            "-e",
            "KI_BUILDER_YEAR=" + ("2025" if self.narration_2025 else "original"),
            *(["-e", "KI_BUILDER_VOICES=1"] if self.voices else []),
            self.service,
        ]
        self.progress.advance(4, "Preparing the Docker build environment…")
        ready = False
        audio_error = None
        with subprocess.Popen(
            command,
            cwd=source,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            stdin=subprocess.DEVNULL,
            text=True,
            encoding="utf-8",
            errors="replace",
            **PROCESS_FLAGS,
        ) as proc:

            def read_log():
                nonlocal ready, audio_error
                for line in proc.stdout:
                    self.send("log", line)
                    self.progress.observe(line)
                    if line.startswith(announcer.ERROR_PREFIX):
                        audio_error = line.removeprefix(announcer.ERROR_PREFIX).strip()
                    if line.strip() == f"Ready: output/{self.output.name}":
                        ready = True

            reader = threading.Thread(target=read_log)
            reader.start()
            while proc.poll() is None:
                if self.cancel.wait(0.2):
                    proc.terminate()
                    subprocess.run(
                        [self.docker, "rm", "-f", self.name],
                        capture_output=True,
                        timeout=30,
                        env=self.env,
                        **PROCESS_FLAGS,
                    )
                    break
            reader.join()
        if not self.cancel.is_set() and (
            proc.returncode or not ready or not output.is_file() or not output.stat().st_size
        ):
            raise RuntimeError(audio_error or "Build failed. Check the log below for details.")
