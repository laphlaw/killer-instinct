"""Start local Docker on demand and only stop a session we can still identify."""

import csv
import json
import os
from pathlib import Path
import subprocess
import sys
import threading
import time

from docker_setup import FLAGS, external_env, windows_folders


MAC_APP = Path("/Applications/Docker.app")
MAC_DESKTOP_PLUGIN = MAC_APP / "Contents/Resources/cli-plugins/docker-desktop"


def processes():
    """Return Desktop backend PIDs and whether another local Docker client is active."""
    windows = sys.platform == "win32"
    command = ["tasklist", "/FO", "CSV", "/NH"] if windows else ["ps", "-A", "-o", "pid=,comm="]
    result = subprocess.run(
        command,
        capture_output=True,
        text=True,
        errors="replace",
        env=external_env(),
        timeout=8,
        **FLAGS,
    )
    if result.returncode or not result.stdout.strip():
        return None, True
    pids = set()
    busy = False
    for line in result.stdout.splitlines():
        if windows:
            name, pid = next(csv.reader([line]))[:2]
        else:
            pid, name = line.split(None, 1)
        name = Path(name).name.lower().removesuffix(".exe")
        if name == "com.docker.backend":
            pids.add(pid)
        if name in {"docker", "docker-compose", "docker-buildx", "buildctl", "docker-scout"}:
            busy = True
    return pids, busy


class DockerSession:
    def __init__(self, docker, send):
        self.docker = docker
        self.send = send
        self.env = external_env()
        if docker:
            self.env["PATH"] = str(Path(docker).parent) + os.pathsep + self.env.get("PATH", "")
        self.owner = None
        self.lock = threading.Lock()

    def command(self, *args, timeout=10):
        result = subprocess.run(
            args,
            capture_output=True,
            text=True,
            errors="replace",
            timeout=timeout,
            env=self.env,
            **FLAGS,
        )
        return result.stdout.strip() if result.returncode == 0 else None

    def cli(self, *args, **kwargs):
        return self.command(self.docker, *args, **kwargs)

    def engine(self):
        return self.cli("info", "--format", "{{.ID}}")

    def engine_ready(self):
        try:
            return bool(self.engine())
        except subprocess.TimeoutExpired:
            # The socket can exist before the engine answers requests.
            return False

    def context(self):
        if sys.platform not in ("darwin", "win32"):
            return None
        name = self.cli("context", "show")
        if name not in ("default", "desktop-linux"):
            return None
        host = self.cli("context", "inspect", name, "--format", "{{.Endpoints.docker.Host}}")
        if host and host.startswith(("unix:///", "npipe:////./pipe/")):
            return name
        return None

    def desktop(self, *args, **kwargs):
        # On first launch Docker hasn't registered its CLI plugin yet.
        if sys.platform == "darwin" and MAC_DESKTOP_PLUGIN.is_file():
            return self.command(str(MAC_DESKTOP_PLUGIN), "desktop", *args, **kwargs)
        return self.cli("desktop", *args, **kwargs)

    def desktop_state(self):
        data = json.loads(self.desktop("status", "--format", "json") or "{}")
        if not isinstance(data, dict):
            return ""
        return str(data.get("Status", data.get("status", ""))).lower()

    def docker_frontmost(self):
        # Read the active app through AppKit without requiring Accessibility access.
        try:
            bundle = self.command(
                "/usr/bin/osascript",
                "-l",
                "JavaScript",
                "-e",
                "ObjC.import('AppKit'); $.NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier.js",
                timeout=2,
            )
        except (OSError, subprocess.SubprocessError):
            return False
        return bundle in ("com.docker.docker", "com.electron.dockerdesktop")

    def identity(self):
        context = self.context()
        if not context:
            return None
        token, _ = processes()
        engine = self.engine()
        if token and engine and engine != "<no value>":
            return context, token, engine
        return None

    def start(self):
        try:
            self._start()
        except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
            self.send("log", f"Automatic Docker startup unavailable: {exc}\n")

    def _start(self):
        with self.lock:
            if not self.docker:
                return
            if self.env.get("DOCKER_HOST") or self.env.get("DOCKER_CONTEXT"):
                return
            if not self.context() or self.engine_ready():
                return
            self.owner = None
            self.send("status", "Starting Docker in the background…")
            if sys.platform == "darwin" and MAC_APP.is_dir():
                # Desktop status can hang while the app is closed. Launch through
                # macOS and wait for the engine, including an in-progress startup.
                managed = processes()[0] == set()
                if managed and self.command("open", "-gj", str(MAC_APP)) is None:
                    raise RuntimeError("Could not open Docker Desktop.")
            else:
                backends, _ = processes()
                state = self.desktop_state() if not backends else ""
                if backends or state in ("starting", "running"):
                    # Desktop may have launched before its engine accepts requests.
                    managed = False
                elif backends is None:
                    return
                elif state == "stopped":
                    result = self.desktop("start", "--detach")
                    if result is None:
                        return
                    managed = "already" not in result.lower()
                elif not state and sys.platform == "win32":
                    # First launch can precede installation of the Desktop CLI plugin.
                    # Leave this session open because we couldn't confirm prior state.
                    managed = False
                    for folder in windows_folders():
                        app = folder / "Docker Desktop.exe"
                        if app.is_file():
                            subprocess.Popen([str(app)], env=self.env, **FLAGS)
                            break
                    else:
                        return
                else:
                    return
            deadline = time.monotonic() + 120
            while time.monotonic() < deadline:
                if self.engine_ready():
                    if managed:
                        if sys.platform == "darwin" and self.docker_frontmost():
                            self.send("docker-focus", None)
                        self.owner = self.identity()
                    return
                time.sleep(1)
            raise RuntimeError(
                "Docker is still starting. Complete any setup prompts and try again."
            )

    def idle(self):
        if not self.owner or self.identity() != self.owner:
            return False
        if processes()[1]:
            return False
        # A failed query is not an empty list. Include paused and restarting containers.
        return self.cli("ps", "--quiet") == ""

    def finish(self, *, requested=False):
        with self.lock:
            try:
                # Only an explicit quit choice can include an existing Desktop session.
                if not self.owner and requested and self.docker:
                    if self.env.get("DOCKER_HOST") or self.env.get("DOCKER_CONTEXT"):
                        return
                    if not self.context():
                        return
                    if self.desktop_state() == "running":
                        self.owner = self.identity()
                if not self.owner:
                    return
                if self.idle():
                    time.sleep(1)
                    if self.idle():
                        stopped = self.desktop("stop", "--timeout", "25", timeout=30)
                        if stopped is not None:
                            self.send("log", "Closed Docker.\n")
                            return
            except (OSError, ValueError, subprocess.SubprocessError):
                pass
            finally:
                self.owner = None
            self.send("log", "Left Docker running because it may still be in use.\n")
