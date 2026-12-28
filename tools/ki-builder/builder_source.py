"""A packaged builder fetches the public source tree used to build it."""

import hashlib
from http.client import HTTPException
import json
from pathlib import Path
import ssl
import sys
import tempfile
import urllib.request
import zipfile
import zlib

FROZEN = getattr(sys, "frozen", False)
if FROZEN:
    RELEASE = json.loads((Path(sys._MEIPASS) / "release.json").read_text())
    ROOT = Path.home() / "KI-Builder"
    VERSION = RELEASE["version"]
else:
    ROOT = Path(__file__).resolve().parents[2]
    VERSION = (ROOT / "version.mk").read_text().split(":=")[1].strip()


def digest(archive, prefix=""):
    """Hash the names and file contents, independent of ZIP headers and timestamps."""
    files = {}
    for entry in archive.infolist():
        if entry.is_dir():
            continue
        name = entry.filename.removeprefix(prefix)
        if not entry.filename.startswith(prefix) or name in files:
            raise ValueError("Unexpected source archive layout")
        files[name] = hashlib.sha256(archive.read(entry)).hexdigest()
    return hashlib.sha256(json.dumps(files, sort_keys=True).encode()).hexdigest()


def extract(path, release, target):
    prefix = f"killer-instinct-{release['commit']}/"
    with zipfile.ZipFile(path) as archive:
        if sum(entry.file_size for entry in archive.infolist()) > 128 << 20:
            raise ValueError("Oversized source archive")
        if digest(archive, prefix) != release["digest"]:
            raise ValueError("Source files do not match this builder")
        for entry in archive.infolist():
            if not entry.is_dir():
                archive.extract(entry, target)
    source = target / prefix
    if (source / "version.mk").read_text().strip() != "KI_VERSION := " + release["version"]:
        raise ValueError("Unexpected source version")
    return source


def download(commit, stream, cancel):
    import certifi

    url = f"https://codeload.github.com/laphlaw/killer-instinct/zip/{commit}"
    context = ssl.create_default_context(cafile=certifi.where())
    with urllib.request.urlopen(url, timeout=45, context=context) as response:
        while chunk := response.read(256 * 1024):
            if cancel.is_set():
                return
            stream.write(chunk)
            if stream.tell() > 64 << 20:
                raise ValueError("Source download exceeds 64 MiB")


def checkout(root, target, release, send, cancel):
    """Cache only the verified archive. Always run Compose in a fresh extraction."""
    cache = root / "cache"
    cache.mkdir(parents=True, exist_ok=True)
    commit = release["commit"]
    path = cache / f"{commit}.zip"
    if path.is_file():
        send("status", "Checking cached source…")
        try:
            return extract(path, release, target)
        except (ValueError, zipfile.BadZipFile, EOFError, zlib.error):
            send("log", "Cached source failed verification. Downloading again.\n")
    send("status", f"Downloading v{release['version']} source from GitHub…")
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        archive = Path(tmp) / "source.zip"
        try:
            with archive.open("wb") as stream:
                download(commit, stream, cancel)
            if cancel.is_set():
                return None
            source = extract(archive, release, target)
        except (HTTPException, zipfile.BadZipFile, EOFError, zlib.error) as exc:
            raise RuntimeError("Source download interrupted or damaged. Please try again.") from exc
        archive.replace(path)
        return source
