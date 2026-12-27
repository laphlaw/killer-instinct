"""Package the checked-out commit with PyInstaller on the target OS."""

import io
import json
import os
import subprocess
import sys
import zipfile

from announcer import MANIFEST
from builder_source import ROOT, VERSION, digest

OUT = ROOT / "build/builder"
DIST = OUT / "dist"


def main():
    if sys.platform not in ("darwin", "win32"):
        sys.exit("Package KI Builder on macOS or Windows.")
    OUT.mkdir(parents=True, exist_ok=True)
    commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    tag = os.environ.get("GITHUB_REF", "")
    if tag.startswith("refs/tags/") and tag != f"refs/tags/v{VERSION}":
        sys.exit("Release tag does not match version.mk")
    tree = subprocess.check_output(
        ["git", "-c", "core.autocrlf=false", "archive", "--format=zip", commit], cwd=ROOT
    )
    with zipfile.ZipFile(io.BytesIO(tree)) as archive:
        release = {"version": VERSION, "commit": commit, "digest": digest(archive)}
    (OUT / "release.json").write_text(json.dumps(release))
    flags = ["--windowed"]
    if sys.platform == "win32":
        flags.append("--onefile")
    else:
        flags += [
            "--onedir",
            "--osx-bundle-identifier",
            "org.kiport.builder",
            "--target-arch",
            "universal2",
        ]
    subprocess.run(
        [
            sys.executable,
            "-m",
            "PyInstaller",
            "--noconfirm",
            "--clean",
            "--name",
            "KI-Builder",
            "--distpath",
            str(DIST),
            "--workpath",
            str(OUT / "work"),
            "--specpath",
            str(OUT),
            "--add-data",
            str(OUT / "release.json") + ":.",
            "--add-data",
            str(MANIFEST) + ":content/packs/voices/ki-enhanced",
            *flags,
            str(ROOT / "tools/ki-builder/main.py"),
        ],
        cwd=ROOT,
        check=True,
    )
    if sys.platform == "win32":
        return
    subprocess.run(
        [
            "ditto",
            "-c",
            "-k",
            "--norsrc",
            "--keepParent",
            str(DIST / "KI-Builder.app"),
            str(DIST / "KI-Builder-macOS.zip"),
        ],
        check=True,
    )


if __name__ == "__main__":
    main()
