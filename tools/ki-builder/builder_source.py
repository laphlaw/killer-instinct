"""Download and verify the selected game source and optional cartridge menu."""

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

from builder_paths import builder_home
from builder_version import BUILD

FROZEN = getattr(sys, "frozen", False)
if FROZEN:
    RELEASE = json.loads((Path(sys._MEIPASS) / "release.json").read_text())
    ROOT = builder_home()
    VERSION = RELEASE["version"]
else:
    ROOT = Path(__file__).resolve().parents[2]
    VERSION = (ROOT / "version.mk").read_text().split(":=")[1].strip()


def file_digest(files):
    return hashlib.sha256(json.dumps(files, sort_keys=True).encode()).hexdigest()


def digest(archive, prefix="", *, git_blobs=False):
    """Hash the names and file contents, independent of ZIP headers and timestamps."""
    files = {}
    for entry in archive.infolist():
        if entry.is_dir():
            continue
        name = entry.filename.removeprefix(prefix)
        if (
            not entry.filename.startswith(prefix)
            or name in files
            or not name
            or "\\" in name
            or any(part in ("", ".", "..") for part in name.split("/"))
        ):
            raise ValueError("Unexpected source archive layout")
        data = archive.read(entry)
        if git_blobs:
            # Match GitHub's blob IDs for published commits, including symlink contents.
            data = f"blob {len(data)}\0".encode() + data
            files[name] = hashlib.sha1(data, usedforsecurity=False).hexdigest()
        else:
            files[name] = hashlib.sha256(data).hexdigest()
    return file_digest(files)


def extract(path, release, target):
    prefix = f"killer-instinct-{release['commit']}/"
    with zipfile.ZipFile(path) as archive:
        if sum(entry.file_size for entry in archive.infolist()) > 128 << 20:
            raise ValueError("Oversized source archive")
        stable = "tree_digest" in release
        expected = release["tree_digest"] if stable else release["digest"]
        if digest(archive, prefix, git_blobs=stable) != expected:
            raise ValueError("Source files do not match the selected game release")
        version_path = prefix + "version.mk"
        if version_path not in archive.namelist() or (
            archive.read(version_path).decode().strip() != "KI_VERSION := " + release["version"]
        ):
            raise ValueError("Unexpected source version")
        minimum = prefix + "tools/ki-builder/minimum-build.txt"
        if minimum in archive.namelist() and int(archive.read(minimum)) > BUILD:
            raise RuntimeError(
                "This game requires a newer KI Builder. Download the latest Builder from GitHub."
            )
        for entry in archive.infolist():
            if not entry.is_dir():
                archive.extract(entry, target)
    return target / prefix


MENU_URL = "https://github.com/n64brew/N64FlashcartMenu/releases/download/V0.4.0/sc64menu.n64"
MENU_SHA256 = "0dd57d9ec20198d8ebdd39c2cf6ce99139027904434d1267cd098084dcc6e6f5"
MENU_SIZE = 3_309_568


def open_download(url, *, timeout=45):
    if FROZEN:
        import certifi

        context = ssl.create_default_context(cafile=certifi.where())
    else:
        # The Windows checkout launcher uses isolated Python with the system
        # trust store. It has no third-party packages on the Docker path.
        context = ssl.create_default_context()
    return urllib.request.urlopen(url, timeout=timeout, context=context)


def menu_filesystem(cancel):
    """Use only the filesystem of the verified official v0.4.0 release."""
    stock = bytearray()
    try:
        with open_download(MENU_URL) as response:
            while len(stock) <= MENU_SIZE:
                if cancel.is_set():
                    return None
                chunk = response.read(min(256 * 1024, MENU_SIZE + 1 - len(stock)))
                if not chunk:
                    break
                stock.extend(chunk)
    except (HTTPException, OSError) as exc:
        raise RuntimeError(
            "SummerCart64 menu download failed. Check your connection and retry."
        ) from exc
    return verified_menu_filesystem(stock)


def verified_menu_filesystem(stock):
    if len(stock) != MENU_SIZE or hashlib.sha256(stock).hexdigest() != MENU_SHA256:
        raise ValueError("SummerCart64 menu v0.4.0 failed verification. Build stopped.")
    # The pinned release stores N64FlashcartMenu.dfs at this exact offset.
    return stock[759_392 : 759_392 + 2_518_410]


def download(commit, stream, cancel):
    url = f"https://codeload.github.com/laphlaw/killer-instinct/zip/{commit}"
    with open_download(url) as response:
        while chunk := response.read(256 * 1024):
            if cancel.is_set():
                return
            stream.write(chunk)
            if stream.tell() > 64 << 20:
                raise ValueError("Source download exceeds 64 MiB")


def checkout(root, target, release, send, cancel, offline=False):
    """Cache only the verified archive. Always build in a fresh extraction."""
    cache = root / "cache"
    cache.mkdir(parents=True, exist_ok=True)
    commit = release["commit"]
    path = cache / f"{commit}.zip"
    if path.is_file():
        send("status", "Checking cached source…")
        try:
            return extract(path, release, target)
        except (ValueError, zipfile.BadZipFile, EOFError, zlib.error):
            if offline:
                raise ValueError("Cached game source failed verification.")
            send("log", "Cached source failed verification. Downloading again.\n")
    if offline:
        raise ValueError("Missing verified game source. Build online first.")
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
