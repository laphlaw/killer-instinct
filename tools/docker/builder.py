"""Run the cartridge build with only the files selected in the desktop window."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import uuid
import zipfile

import builder_source

ROOT = builder_source.ROOT
TARGETS = {
    "Nintendo 64  /  SummerCart64": ("summercart", "Killer-Instinct.z64"),
    "Nintendo 64  /  EverDrive 64 v2.5": ("everdrive", "Killer-Instinct-ED-v2.5.z64"),
}
INPUTS = ("roms", "roms", "sources/ki2013", "sources/soundtrack")
PROCESS_FLAGS = {"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {}


def docker_path():
    docker = shutil.which("docker")
    if not docker and sys.platform == "darwin":
        for folder in (
            Path.home() / ".docker/bin",
            Path("/usr/local/bin"),
            Path("/Applications/Docker.app/Contents/Resources/bin"),
        ):
            if (folder / "docker").is_file():
                return str(folder / "docker")
    return docker


def prepare(folder, selections):
    """Keep user data outside the Docker build context and the tracked source tree."""
    for name in set(INPUTS):
        (folder / name).mkdir(parents=True)
    for index, files in enumerate(selections):
        for number, path in enumerate(files):
            if not path.is_file():
                raise FileNotFoundError(f"Cannot find {path}")
            # Separate folders preserve duplicate names from different sources.
            target = folder / INPUTS[index] / f"{index}-{number}" / path.name
            target.parent.mkdir()
            try:
                os.link(path.resolve(), target)
            except OSError:
                shutil.copyfile(path, target)


class Build:
    def __init__(self, target, selections, send):
        self.service, filename = TARGETS[target]
        self.output = ROOT / "output" / filename
        self.selections = selections
        self.send = send
        self.cancel = threading.Event()
        self.name = "ki-builder-" + uuid.uuid4().hex
        self.docker = docker_path()
        self.env = os.environ.copy()
        if builder_source.FROZEN:
            # Use system libraries for Docker and credential helpers.
            self.env.pop("LD_LIBRARY_PATH", None)
            if sys.platform == "darwin" and self.docker:
                self.env["PATH"] = str(Path(self.docker).parent) + ":" + self.env.get("PATH", "")

    def check(self):
        if not self.docker:
            raise RuntimeError("Install Docker with Compose, then restart the builder.")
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
            self.send("status", "Checking Docker and Compose…")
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
                    self.send("status", "Preparing selected files…")
                    folder = source / "build/inputs" if builder_source.FROZEN else work
                    prepare(folder, self.selections)
                    if not self.cancel.is_set():
                        self.compose(source, folder)
                        if builder_source.FROZEN and not self.cancel.is_set():
                            self.output.parent.mkdir(exist_ok=True)
                            (source / "output" / self.output.name).replace(self.output)
            if self.cancel.is_set():
                self.send("cancelled", "Build cancelled.")
            else:
                self.send("ready", str(self.output))
        except (
            OSError,
            RuntimeError,
            ValueError,
            zipfile.BadZipFile,
            subprocess.SubprocessError,
        ) as exc:
            self.send("error", str(exc))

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
            self.service,
        ]
        self.send("status", "Building the Docker image…")
        ready = False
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
                nonlocal ready
                for line in proc.stdout:
                    self.send("log", line)
                    if line.startswith("Optional packs, from"):
                        self.send("status", "Checking optional recordings…")
                    if line.startswith("  Enhanced music:") or line.startswith("  N64 KI (2013)"):
                        self.send("audio", line.strip())
                    if line.startswith("All assets are ready."):
                        self.send("status", "Compiling the cartridge…")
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
            raise RuntimeError("Build failed. Check the log below for details.")
