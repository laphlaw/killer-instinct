"""Paths for the installed libdragon SDK, toolchain, and matching sources."""

import os
from pathlib import Path


def _path(name, default):
    return Path(os.environ.get(name, default)).expanduser()


# Keep the layout and override names aligned with ../mk/sdk.mk.
N64_SDK_ROOT = _path("N64_SDK_ROOT", Path.home() / ".local/share/libdragon")
N64_INST = _path("N64_INST", N64_SDK_ROOT / "sdk")
N64_GCCPREFIX = _path("N64_GCCPREFIX", N64_SDK_ROOT / "toolchain")
LIBDRAGON_SRC = _path("LIBDRAGON_SRC", N64_SDK_ROOT / "src/libdragon")
T3D_SRC = _path("T3D_SRC", N64_SDK_ROOT / "src/tiny3d")
