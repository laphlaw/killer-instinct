"""Package the checked-out commit with PyInstaller on the target OS."""

import io
import json
import os
import plistlib
import subprocess
import sys
import zipfile

import builder_version as app
from announcer import MANIFEST
from builder_source import ROOT, VERSION, digest

OUT = ROOT / "build/builder"
DIST = OUT / "dist"


def windows_version():
    # PyInstaller's --version-file uses a numeric tuple and human-readable strings.
    numbers = (*map(int, app.VERSION.split(".")), app.BUILD)
    return f"""VSVersionInfo(
    ffi=FixedFileInfo(filevers={numbers}, prodvers={numbers}, flags={2 if app.BETA else 0}),
    kids=[
        StringFileInfo([StringTable('040904B0', [
            StringStruct('FileDescription', 'KI Builder'),
            StringStruct('ProductName', 'KI Builder'),
            StringStruct('FileVersion', '{app.LABEL}'),
            StringStruct('ProductVersion', '{app.LABEL}')
        ])]),
        VarFileInfo([VarStruct('Translation', [1033, 1200])])
    ])"""


def version_mac_bundle(bundle):
    info = bundle / "Contents/Info.plist"
    metadata = plistlib.loads(info.read_bytes())
    metadata.update(
        CFBundleShortVersionString=app.VERSION,
        CFBundleVersion=str(app.BUILD),
        CFBundleGetInfoString=f"KI Builder {app.LABEL}",
    )
    info.write_bytes(plistlib.dumps(metadata))
    # Updating Info.plist invalidates PyInstaller's ad hoc bundle signature.
    subprocess.run(["codesign", "--force", "--sign", "-", str(bundle)], check=True)


def main():
    if sys.platform not in ("darwin", "win32"):
        sys.exit("Package KI Builder on macOS or Windows.")
    OUT.mkdir(parents=True, exist_ok=True)
    commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    tag = os.environ.get("GITHUB_REF", "")
    if tag.startswith("refs/tags/") and tag not in (
        f"refs/tags/v{VERSION}",
        f"refs/tags/{app.TAG}",
    ):
        sys.exit("Release tag does not match the game or Builder version")
    if tag.startswith("refs/tags/"):
        from verify_release import require_release

        require_release(commit)
    tree = subprocess.check_output(
        ["git", "-c", "core.autocrlf=false", "archive", "--format=zip", commit], cwd=ROOT
    )
    with zipfile.ZipFile(io.BytesIO(tree)) as archive:
        release = {
            "builder_version": app.LABEL,
            "version": VERSION,
            "commit": commit,
            "digest": digest(archive),
        }
    (OUT / "release.json").write_text(json.dumps(release))
    flags = ["--windowed"]
    if sys.platform == "win32":
        resource = OUT / "windows-version.txt"
        resource.write_text(windows_version(), encoding="utf-8")
        flags += ["--onefile", "--version-file", str(resource)]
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
            "--paths",
            str(ROOT),
            "--paths",
            str(ROOT / "tools/assets"),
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
    version_mac_bundle(DIST / "KI-Builder.app")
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
