"""Locate the host compression libraries used by the N64 movie tools."""

import os
from pathlib import Path
import subprocess
import sys


def compression_library(name, override=None):
    if override:
        return override
    if "KI_MAC_BUNDLE" in os.environ:
        return str(Path(os.environ["KI_MAC_BUNDLE"]) / "lib" / f"lib{name}.dylib")
    if os.name == "nt":
        import shutil

        for dll in (f"lib{name}.dll", f"lib{name}-1.dll"):
            if path := shutil.which(dll, mode=os.F_OK):
                return path
        raise SystemExit(f"Install the MSYS2 UCRT64 {name} package.")
    if sys.platform != "darwin":
        return f"lib{name}.so.1"

    # Use the active Homebrew installation, including under Rosetta.
    try:
        prefix = subprocess.check_output(["brew", "--prefix", name], text=True).strip()
    except (OSError, subprocess.CalledProcessError) as exc:
        raise SystemExit(f"Cannot locate {name}. Check Homebrew or pass --{name} PATH.") from exc
    path = Path(prefix) / "lib" / f"lib{name}.dylib"
    if not path.is_file():
        raise SystemExit(f"Missing {path}. Run brew install {name} or pass --{name} PATH.")
    return str(path)


if __name__ == "__main__":
    import ctypes

    for name in ("lz4", "zstd"):
        try:
            ctypes.CDLL(compression_library(name))
        except OSError as exc:
            sys.exit(f"Cannot load {name}: {exc}")
