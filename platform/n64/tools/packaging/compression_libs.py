"""Locate the host compression libraries used by the N64 movie tools."""

from pathlib import Path
import subprocess
import sys


def compression_library(name, override=None):
    if override:
        return override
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
