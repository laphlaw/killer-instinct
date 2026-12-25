"""Locate Killer Instinct executables in current and retained macOS builds."""

import plistlib
from pathlib import Path


def _bundle_info(bundle):
    try:
        with (bundle / "Contents/Info.plist").open("rb") as stream:
            info = plistlib.load(stream)
    except (OSError, ValueError, plistlib.InvalidFileException):
        return {}
    return info if isinstance(info, dict) else {}


def app_executable(bundle):
    """Use the bundle's declared executable, including for older builds."""
    executable = _bundle_info(bundle).get("CFBundleExecutable")
    if (
        not isinstance(executable, str)
        or executable in ("", ".", "..")
        or Path(executable).name != executable
    ):
        executable = "killer-instinct"
    return bundle / "Contents/MacOS" / executable


def is_game_bundle(bundle):
    return _bundle_info(bundle).get("CFBundleName") == "Killer Instinct"


def app_bundle(build_dir):
    current = build_dir / "Killer-Instinct.app"
    if app_executable(current).is_file():
        return current
    for bundle in sorted(build_dir.glob("*.app")):
        if is_game_bundle(bundle) and app_executable(bundle).is_file():
            return bundle
    return current
