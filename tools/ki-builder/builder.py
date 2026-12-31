"""Run the cartridge build with only the files selected in the desktop window."""

import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import uuid
import zipfile

import announcer
import builder_source
import game_releases
import native_source
from build_progress import BuildProgress
from builder_paths import tool_cache
from docker_session import DockerSession
from docker_setup import FLAGS as PROCESS_FLAGS, docker_path, external_env

ROOT = builder_source.ROOT
TARGETS = {
    "Nintendo 64  /  SummerCart64 v2.20.2": ("summercart", "Killer-Instinct.z64"),
    "Nintendo 64  /  EverDrive 64 v2.5": ("everdrive", "Killer-Instinct-ED-v2.5.z64"),
}
MENU_NAME = "sc64menu.n64"


def prepare(folder, arcade_files):
    """Stage the two selected arcade files separately from any enabled voice clips."""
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
        self,
        target,
        arcade_files,
        send,
        session=None,
        *,
        voices=None,
        narration_2025=True,
        include_menu=False,
        release=None,
        method="docker",
        output=None,
        cache=None,
        offline=False,
        action=None,
        mac_install=(),
    ):
        if method not in ("native", "docker"):
            raise ValueError("Choose Native or Docker.")
        if method == "native" and include_menu:
            raise ValueError("The patched SummerCart64 menu requires Docker.")
        if action and (method != "native" or action not in ("--setup", "--check")):
            raise ValueError("Only Native supports host checks and SDK setup here.")
        self.mac_install = mac_install
        self.method = method
        self.cache = cache or tool_cache()
        self.offline = offline
        self.action = action
        self.release = release
        self.service, filename = TARGETS[target]
        self.output = (output or ROOT / "output") / filename
        if include_menu and self.service != "summercart":
            raise ValueError("The patched menu is only available for SummerCart64.")
        self.menu_output = self.output.with_name(MENU_NAME) if include_menu else None
        self.arcade_files = tuple(arcade_files)
        self.voices = dict(voices or {})
        if "year" in self.voices:
            raise ValueError("Custom release year clips are not supported.")
        self.narration_2025 = narration_2025
        self.send = send
        self.progress = BuildProgress(send)
        self.cancel = threading.Event()
        self.name = "ki-builder-" + uuid.uuid4().hex
        self.owns_session = method == "docker" and session is None
        if method == "docker":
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
        result = ("cancelled", "Build cancelled.")
        try:
            if self.method == "docker":
                self.progress.advance(1, "Checking Docker and Compose…")
                self.check()
            else:
                self.progress.advance(1, "Preparing native build…")
            (ROOT / "build").mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="ki-inputs-") as tmp:
                work = Path(tmp)
                source = ROOT
                if builder_source.FROZEN:
                    release = self.release or builder_source.RELEASE
                    source = builder_source.checkout(
                        ROOT, work, release, self.send, self.cancel, self.offline
                    )
                    if not self.cancel.is_set() and "tree_digest" in release:
                        game_releases.remember(ROOT / "cache", release)
                    if not self.cancel.is_set() and self.method == "native":
                        source = source.rename(work / "src")
                        native_source.prepare(source, release)
                if self.action and not self.cancel.is_set():
                    self.native(source, work / "inputs")
                    if not self.cancel.is_set():
                        result = ("ready", "")
                elif not self.cancel.is_set():
                    self.progress.advance(3, "Preparing selected files…")
                    folder = source / "build/inputs" if builder_source.FROZEN else work
                    if self.method == "native":
                        folder = work / "inputs"
                    prepare(folder, self.arcade_files)
                    announcer.stage(folder / "sources/selected-voices", self.voices)
                    if self.menu_output and not self.cancel.is_set():
                        self.build_menu(source, work)
                    if not self.cancel.is_set():
                        if self.method == "native":
                            rom = self.native(source, folder)
                        else:
                            rom = self.compose(source, folder)
                        # Once publication starts, finish the pair even if Cancel arrives.
                        if not self.cancel.is_set():
                            self.publish(rom, work)
                            result = ("ready", str(self.output))
        except (
            ImportError,
            OSError,
            RuntimeError,
            ValueError,
            zipfile.BadZipFile,
            subprocess.SubprocessError,
        ) as exc:
            if result[0] == "ready":
                self.send("log", f"Build succeeded, but temporary file cleanup failed: {exc}\n")
            else:
                result = ("error", str(exc))
        finally:
            if self.owns_session:
                self.session.finish()
        self.send(*result)

    def publish(self, rom, work):
        """Install the ROM last so a failed menu update cannot replace a working game."""
        self.output.parent.mkdir(parents=True, exist_ok=True)
        if rom.stat().st_dev != self.output.parent.stat().st_dev:
            # Keep publication atomic even for an output directory on another drive.
            with tempfile.TemporaryDirectory(dir=self.output.parent) as tmp:
                stage = Path(tmp)
                shutil.copyfile(rom, stage / rom.name)
                if self.menu_output:
                    shutil.copytree(work / "patched", stage / "patched")
                self.publish(stage / rom.name, stage)
            return
        menu = self.menu_output
        if not menu:
            rom.replace(self.output)
            return

        # Keep the previous menu outside temporary storage until both moves succeed.
        backup = None
        if menu.is_file() or menu.is_symlink():
            backup = menu.replace(menu.with_name(f".{menu.name}.{self.name}.bak"))
        installed = False
        try:
            (work / "patched" / MENU_NAME).replace(menu)
            installed = True
            rom.replace(self.output)
        except OSError:
            if backup:
                backup.replace(menu)
            elif installed:
                menu.unlink()
            raise
        if backup:
            try:
                backup.unlink()
            except OSError as exc:
                self.send("log", f"Could not remove the previous menu at {backup}: {exc}\n")

    def build_menu(self, source, work):
        self.send("status", "Downloading and verifying SummerCart64 menu v0.4.0…")
        filesystem = builder_source.menu_filesystem(self.cancel)
        if self.cancel.is_set():
            return
        self.send("status", "Building the patched SummerCart64 menu…")
        context = work / "menu"
        context.mkdir()
        (context / "N64FlashcartMenu.dfs").write_bytes(filesystem)
        command = [
            self.docker,
            "build",
            "--progress=plain",
            "-f",
            str(source / "tools/docker/SummerCart.Dockerfile"),
            "--output",
            "type=local,dest=patched",
            "menu",
        ]
        code = self.run_docker(command, work, self.env, lambda line: self.send("log", line))
        if self.cancel.is_set():
            return
        menu = work / "patched" / MENU_NAME
        data = menu.read_bytes() if not code and menu.is_file() else b""
        if not data.startswith(b"\x80\x37\x12\x40") or filesystem not in data:
            raise RuntimeError("SummerCart64 menu build failed. Check the log below for details.")

    def compose(self, source, folder):
        # Downloaded sources already have a private output folder, including older
        # releases whose Compose files do not support KI_BUILDER_OUTPUT.
        staged = folder if source == ROOT else source
        output = staged / "output" / self.output.name
        output.parent.mkdir(exist_ok=True)
        # Compose resolves relative paths against compose.yaml on every platform.
        inputs = "./" + folder.relative_to(source).as_posix()
        env = dict(
            self.env,
            KI_BUILDER_ROMS=inputs + "/roms",
            KI_BUILDER_SOURCES=inputs + "/sources",
            KI_BUILDER_OUTPUT="./" + output.parent.relative_to(source).as_posix(),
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

        def observe(line):
            nonlocal ready, audio_error
            self.send("log", line)
            self.progress.observe(line)
            if line.startswith(announcer.ERROR_PREFIX):
                audio_error = line.removeprefix(announcer.ERROR_PREFIX).strip()
            if line.strip() == f"Ready: output/{self.output.name}":
                ready = True

        code = self.run_docker(command, source, env, observe, container=self.name)
        if not self.cancel.is_set() and (
            code or not ready or not output.is_file() or not output.stat().st_size
        ):
            raise RuntimeError(audio_error or "Build failed. Check the log below for details.")
        return output

    def native(self, source, folder):
        env = external_env()
        for key in (
            "KI_MAC_BUNDLE",
            "KI_SDK_CACHE",
            "KI_LINUX_SANDBOX",
            "PYTHONPATH",
            "PYTHONHOME",
        ):
            env.pop(key, None)
        env["PYTHONUNBUFFERED"] = "1"
        if self.mac_install:
            self.send("status", "Installing selected Homebrew packages…")
            result = self.run_process(
                self.mac_install, source, env, lambda line: self.send("log", line), native=True
            )
            if self.cancel.is_set():
                return
            if result:
                raise RuntimeError("Homebrew setup failed. Check the build log.")
        if sys.platform == "win32":
            shell = Path(env["SYSTEMROOT"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
            command = [
                str(shell),
                "-NoProfile",
                "-NonInteractive",
                "-ExecutionPolicy",
                "RemoteSigned",
                "-File",
                str(source / "tools/ki-builder/windows/bootstrap.ps1"),
            ]
        else:
            command = ["/bin/sh", str(source / "ki-build")]
        voices = "both" if len(self.voices) == 2 else next(iter(self.voices), "none")
        output = folder.parent / "native" / self.output.name
        command += (
            [self.action, "--cache", str(self.cache.resolve())]
            if self.action
            else [
                "--assets",
                str(folder),
                "--target",
                self.service,
                "--year",
                "2025" if self.narration_2025 else "original",
                "--voices",
                voices,
                "--cache",
                str(self.cache.resolve()),
                "--output",
                str(output.parent),
            ]
        )
        if self.offline:
            command.append("--offline")
        self.progress.advance(4, "Checking native tools…")
        error = None

        def observe(line):
            nonlocal error
            if line.startswith("Ready:"):
                self.progress.advance(99, "Finishing the build…")
                return
            self.send("log", line)
            self.progress.observe(line)
            if line.startswith("ki-build:"):
                error = line.removeprefix("ki-build:").strip()

        code = self.run_process(command, source, env, observe, native=True)
        if not self.cancel.is_set() and (
            code or (not self.action and (not output.is_file() or not output.stat().st_size))
        ):
            raise RuntimeError(
                error or "Native build failed. Check the log for setup instructions."
            )
        return output

    def run_docker(self, command, source, env, observe, *, container=None):
        return self.run_process(command, source, env, observe, container=container)

    def run_process(self, command, source, env, observe, *, container=None, native=False):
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
            start_new_session=native and os.name != "nt",
            **PROCESS_FLAGS,
        ) as proc:

            def read_log():
                for line in proc.stdout:
                    observe(line)

            reader = threading.Thread(target=read_log)
            reader.start()
            while proc.poll() is None:
                if self.cancel.wait(0.2):
                    if native:
                        if os.name == "nt":
                            subprocess.run(
                                [
                                    str(Path(env["SYSTEMROOT"]) / "System32/taskkill.exe"),
                                    "/T",
                                    "/F",
                                    "/PID",
                                    str(proc.pid),
                                ],
                                check=False,
                                capture_output=True,
                                **PROCESS_FLAGS,
                            )
                        else:
                            try:
                                os.killpg(proc.pid, signal.SIGTERM)
                            except ProcessLookupError:
                                pass
                        break
                    proc.terminate()
                    if not container:
                        break
                    subprocess.run(
                        [self.docker, "rm", "-f", container],
                        capture_output=True,
                        timeout=30,
                        env=self.env,
                        **PROCESS_FLAGS,
                    )
                    break
            reader.join()
        return proc.returncode
