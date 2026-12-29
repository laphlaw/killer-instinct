"""Select published game source independently of KI Builder packages."""

from http.client import HTTPException
import json
from pathlib import Path
import re
import tempfile
from urllib.request import Request

import builder_source

API = "https://api.github.com/repos/laphlaw/killer-instinct"
VERSION = re.compile(r"(?:0|[1-9][0-9]{0,8})(?:\.(?:0|[1-9][0-9]{0,8})){2}")
SHA = re.compile(r"[0-9a-f]{40}")


def fetch(path, accept="application/vnd.github+json"):
    request = Request(API + path, headers={"Accept": accept})
    with builder_source.open_download(request, timeout=8) as response:
        data = response.read(4 * 1024 * 1024 + 1)
    if len(data) > 4 * 1024 * 1024:
        raise ValueError("Oversized GitHub response")
    return data


def latest_tag():
    candidates = []
    page = 1
    while True:
        entries = json.loads(fetch(f"/releases?per_page=100&page={page}"))
        if not isinstance(entries, list):
            raise ValueError("Unexpected release list")
        for entry in entries:
            if entry["draft"] or entry["prerelease"]:
                continue
            tag = entry["tag_name"]
            if tag.startswith("v") and VERSION.fullmatch(tag[1:]):
                candidates.append(tag)
        if len(entries) < 100:
            return max(
                candidates, key=lambda tag: tuple(map(int, tag[1:].split("."))), default=None
            )
        page += 1


def resolve(tag):
    # Resolve annotated and lightweight tags once. Never build from a moving branch.
    commit = fetch(f"/commits/{tag}", "application/vnd.github.sha").decode().strip()
    if not SHA.fullmatch(commit):
        raise ValueError("Invalid game commit")
    tree = json.loads(fetch(f"/git/trees/{commit}?recursive=1"))
    if tree["truncated"]:
        raise ValueError("Incomplete game file list")
    blobs = {item["path"]: item["sha"] for item in tree["tree"] if item["type"] == "blob"}
    if not {"version.mk", "compose.yaml", "Dockerfile"}.issubset(blobs):
        raise ValueError("Incomplete game release")
    return dict(version=tag[1:], commit=commit, tree_digest=builder_source.file_digest(blobs))


def cached(cache):
    try:
        info = json.loads((cache / "stable.json").read_text(encoding="utf-8"))
        if (
            VERSION.fullmatch(info["version"])
            and SHA.fullmatch(info["commit"])
            and re.fullmatch(r"[0-9a-f]{64}", info["tree_digest"])
            and (cache / (info["commit"] + ".zip")).is_file()
        ):
            return info
    except (OSError, ValueError, TypeError, KeyError):
        pass
    return None


def remember(cache, release):
    # Only called after the ZIP has passed verification. Never cache a preview as stable.
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        path = Path(tmp) / "stable.json"
        path.write_text(json.dumps(release), encoding="utf-8")
        path.replace(cache / "stable.json")


def select(root, preview, *, pinned=False):
    if pinned:
        return preview, "Pinned source for testing"
    try:
        tag = latest_tag()
        if tag is None:
            return preview, "Preview source · No stable game release yet"
        return resolve(tag), ""
    except (HTTPException, OSError, ValueError, KeyError, TypeError, AttributeError):
        previous = cached(root / "cache")
        if previous:
            return previous, "Couldn’t check for updates · Using cached game source"
        return preview, "Couldn’t check for updates · Using the Builder’s preview version"
