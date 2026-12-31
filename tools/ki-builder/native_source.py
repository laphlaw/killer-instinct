"""Adapt a fresh, verified Builder release for the native checkout launcher."""

import hashlib
import subprocess
import sys
import zipfile
from pathlib import Path

# The first stable game predates the native runner. Limit the compatibility
# files to this exact commit and the reviewed build-related changes. Never
# replace gameplay files in other releases with the Builder's checkout.
GAME_102 = "25d35c08c6d9d39c530c130490cb5cf3a6f3ce92"
LEGACY = "d4ef661ef41728b416e5a516876439b642adb6e4"
PORT = [
    "platform/n64/assets/shadow_trail_profile.h",
    "platform/n64/mk/playable.mk",
    "platform/n64/mk/profiles/game.mk",
    "platform/n64/src/render/effects/shadow_trails.c",
    "platform/n64/tools/build_fall_cache.py",
    "platform/n64/tools/build_movie_cache.py",
    "platform/n64/tools/frame_metadata.c",
    "platform/n64/tools/pack_altar_warp.py",
    "platform/n64/tools/pack_thunder_glow.py",
    "platform/n64/tools/packaging/arena_storage.py",
    "platform/n64/tools/packaging/build_playable_assets.py",
    "platform/n64/tools/packaging/cart64_fmv.py",
    "platform/n64/tools/packaging/compression_libs.py",
    "platform/n64/tools/packaging/pack_sky_fall.py",
    "runtime/attract.c",
    "runtime/attract.h",
    "runtime/ending.h",
    "runtime/movie.c",
    "tools/assets/make_ultra64_2025.py",
    "tools/assets/setup.py",
    "tools/setup_n64.py",
]
MENU_LAUNCHER = [
    f"tools/ki-builder/{path}"
    for path in [
        "builder_paths.py",
        "builder_source.py",
        "menu/fetch.sh",
        "menu/downloads.lock",
        "native_menu.py",
        "native_build.py",
        "joey.py",
        "joey_image.py",
        "joey_windows.py",
        "linux/bootstrap.sh",
        "macos/bootstrap.sh",
        "windows/bootstrap.ps1",
    ]
]
LAUNCHER = (
    MENU_LAUNCHER
    + ["ki-build", "ki-build.cmd"]
    + [
        f"tools/ki-builder/{path}"
        for path in [
            "announcer.py",
            "asset_folder.py",
            "mac_tools.py",
            "macos/ffmpeg.sh",
            "native_helpers.py",
            "native_setup.py",
            "native_sdk.py",
            "linux/fetch.sh",
            "linux/downloads.lock",
            "windows/bootstrap.py",
            "windows/downloads.lock",
            "toolchain/build.sh",
            "toolchain/fetch.py",
            "toolchain/package.py",
            "toolchain/notices.py",
            "toolchain/smoke.sh",
            "toolchain/sources.txt",
        ]
    ]
)
COMPAT = "native-1.0.1.zip"


def port_digest(archive):
    digest = hashlib.sha256()
    for name in PORT:
        digest.update(hashlib.sha256(archive.read(name)).digest())
    return digest.hexdigest()


def package(root, commit, output):
    """Include only source, from the packaging commit, with no local build files."""
    subprocess.run(
        [
            "git",
            "-c",
            "core.autocrlf=false",
            "archive",
            "--format=zip",
            "-o",
            output,
            commit,
            "--",
            *PORT,
            *LAUNCHER,
        ],
        cwd=root,
        check=True,
    )
    with zipfile.ZipFile(output) as archive:
        if {n for n in archive.namelist() if not n.endswith("/")} != set(PORT + LAUNCHER):
            raise RuntimeError("Incomplete native compatibility files")
        if (
            port_digest(archive)
            != "a93b67796b31c46912e816d7e8ea8e9afff6baf5e4d74d0ab0e1060a705c0494"
        ):
            raise RuntimeError("Review v1.0.1 native compatibility changes before packaging.")


def prepare(source, release, *, include_menu=False):
    """Take a deterministic snapshot before staging inputs, caches or bytecode."""
    # Keep the v1.0.2 snapshot (and its offline helper cache) unchanged
    # unless the user selected the new feature.
    if release["commit"] == LEGACY or (include_menu and release["commit"] == GAME_102):
        with zipfile.ZipFile(Path(sys._MEIPASS) / COMPAT) as compat:
            # Game 1.0.2 already has the native port, but its launcher lacks menu support.
            files = PORT + LAUNCHER if release["commit"] == LEGACY else MENU_LAUNCHER
            compat.extractall(source, members=files)
    if not (source / "tools/ki-builder/native_helpers.py").is_file():
        raise ValueError(f"Game v{release['version']} needs Docker. Choose Docker and retry.")
    # GitHub ZIPs have no .git or executable modes. The launcher is invoked
    # explicitly via the platform shell. Export only these verified files.
    paths = sorted(path for path in source.rglob("*") if path.is_file())
    with zipfile.ZipFile(source / ".ki-native.zip", "x") as snapshot:
        for path in paths:
            name = path.relative_to(source).as_posix()
            snapshot.writestr(zipfile.ZipInfo(name), path.read_bytes())
