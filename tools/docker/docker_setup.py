"""Offer the official Docker Desktop installer. Never change login or boot settings."""

import hashlib
import os
from pathlib import Path
import platform
import re
import shutil
import ssl
import subprocess
import sys
import tempfile
from urllib.parse import quote
from urllib.request import urlopen

GUIDE = "https://docs.docker.com/get-started/get-docker/"
FLAGS = {"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {}


def windows_folders():
    return [
        Path(os.environ[key]) / suffix
        for key, suffix in (
            ("LOCALAPPDATA", "Programs/DockerDesktop"),
            ("ProgramFiles", "Docker/Docker"),
        )
        if key in os.environ
    ]


def docker_path():
    docker = shutil.which("docker")
    if docker:
        return docker
    folders = [Path.home() / ".docker/bin", Path("/usr/local/bin"), Path("/usr/bin")]
    if sys.platform == "darwin":
        folders.append(Path("/Applications/Docker.app/Contents/Resources/bin"))
    elif sys.platform == "win32":
        folders = [folder / "resources/bin" for folder in windows_folders()]
    for folder in folders:
        candidate = folder / ("docker.exe" if os.name == "nt" else "docker")
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return str(candidate)
    return None


def external_env():
    env = os.environ.copy()
    if getattr(sys, "frozen", False):
        # External commands need their system libraries, not the app bundle's.
        env.pop("LD_LIBRARY_PATH", None)
    return env


def installer():
    machine = platform.machine().lower()
    arch = {"x86_64": "amd64", "amd64": "amd64", "aarch64": "arm64", "arm64": "arm64"}.get(machine)
    if not arch:
        return None
    if sys.platform == "darwin":
        return f"mac/main/{arch}", "Docker.dmg"
    if sys.platform == "win32":
        return f"win/main/{arch}", "Docker Desktop Installer.exe"
    if sys.platform == "linux" and arch == "amd64":
        try:
            distro = platform.freedesktop_os_release()["ID"]
        except (OSError, AttributeError, KeyError):
            return None
        package = {
            "debian": "docker-desktop-amd64.deb",
            "ubuntu": "docker-desktop-amd64.deb",
            "fedora": "docker-desktop-x86_64.rpm",
            "rhel": "docker-desktop-x86_64-rhel.rpm",
        }.get(distro)
        if package:
            return "linux/main/amd64", package
    return None


def download(package, folder, cancel, progress):
    directory, name = package
    base = f"https://desktop.docker.com/{directory}/"
    if getattr(sys, "frozen", False):
        import certifi

        context = ssl.create_default_context(cafile=certifi.where())
    else:
        context = ssl.create_default_context()
    with urlopen(base + "checksums.txt", timeout=25, context=context) as response:
        checksums = response.read(8192).decode("ascii")
    match = re.search(r"^([0-9a-f]{64}) +\*?" + re.escape(name) + r"\s*$", checksums, re.M)
    if not match:
        raise RuntimeError("Docker did not provide a checksum for this installer.")
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=folder) as tmp:
        path = Path(tmp) / name
        digest = hashlib.sha256()
        with (
            urlopen(base + quote(name), timeout=45, context=context) as response,
            path.open("wb") as out,
        ):
            while block := response.read(1024 * 1024):
                if cancel.is_set():
                    return None
                if out.tell() + len(block) > 2 << 30:
                    raise RuntimeError("Unexpected installer size.")
                digest.update(block)
                out.write(block)
                progress(out.tell() // (1024 * 1024))
        if digest.hexdigest() != match[1]:
            raise RuntimeError("Docker installer verification failed. Please retry.")
        target = folder / name
        path.replace(target)
        return target


def launch_installer(path):
    # Use the interactive installer. The user handles licensing and OS prompts.
    if sys.platform == "win32":
        subprocess.Popen([str(path), "install", "--user"], env=external_env())
    else:
        launcher = "open" if sys.platform == "darwin" else "xdg-open"
        subprocess.Popen([launcher, str(path)], env=external_env())
