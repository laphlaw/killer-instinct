"""Package the checked-out commit with PyInstaller on the target OS."""

import io
import json
import os
import plistlib
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

import builder_version as app
import native_source
from announcer import MANIFEST
from builder_source import ROOT, VERSION, digest

OUT = ROOT / "build/builder"
DIST = OUT / "dist"
UI = "KI-Builder-UI"
CLI = "KI-Builder-CLI"


def windows_version(name):
    # PyInstaller's --version-file uses a numeric tuple and human-readable strings.
    numbers = (*map(int, app.VERSION.split(".")), app.BUILD)
    return f"""VSVersionInfo(
    ffi=FixedFileInfo(filevers={numbers}, prodvers={numbers}, flags={2 if app.BETA else 0}),
    kids=[
        StringFileInfo([StringTable('040904B0', [
            StringStruct('FileDescription', '{name.replace("-", " ")}'),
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


def package_mac():
    bundle = DIST / f"{UI}.app"
    version_mac_bundle(bundle)
    # Stage only the release files. PyInstaller also leaves an onedir tree in dist.
    with tempfile.TemporaryDirectory(dir=OUT) as folder:
        stage = Path(folder)
        shutil.copytree(bundle, stage / bundle.name, symlinks=True)
        shutil.copy2(DIST / CLI, stage / CLI)
        subprocess.run(
            ["ditto", "-c", "-k", "--norsrc", stage, DIST / "KI-Builder-macOS.zip"],
            check=True,
        )


def main():
    if sys.platform not in ("darwin", "win32", "linux"):
        sys.exit("Package KI Builder on macOS, Windows or Linux.")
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
    native_source.package(ROOT, commit, OUT / native_source.COMPAT)
    flags = ["--windowed"]
    if sys.platform == "win32":
        flags += ["--onefile"]
    elif sys.platform == "darwin":
        flags += [
            "--onedir",
            "--osx-bundle-identifier",
            "org.kiport.builder",
            "--target-arch",
            "universal2",
        ]
    else:
        flags = ["--onefile"]
    common = [
        sys.executable,
        "-m",
        "PyInstaller",
        "--noconfirm",
        "--clean",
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
        str(OUT / native_source.COMPAT) + ":.",
        "--add-data",
        str(MANIFEST) + ":content/packs/voices/ki-enhanced",
    ]
    cli_flags = ["--onefile", "--console"]
    if sys.platform == "darwin":
        cli_flags += ["--target-arch", "universal2"]
    for name, entry, options in [
        (UI, "main.py", flags),
        (CLI, "builder_cli.py", cli_flags),
    ]:
        if sys.platform == "win32":
            resource = OUT / f"{name}-version.txt"
            resource.write_text(windows_version(name), encoding="utf-8")
            options += ["--version-file", str(resource)]
        subprocess.run(
            [*common, "--name", name, *options, str(ROOT / "tools/ki-builder" / entry)],
            cwd=ROOT,
            check=True,
        )
    if sys.platform == "darwin":
        package_mac()


if __name__ == "__main__":
    main()
