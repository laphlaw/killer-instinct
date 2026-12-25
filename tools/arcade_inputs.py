"""Resolve local arcade input directories supplied by the caller."""

import argparse
import os
from pathlib import Path

# Private arcade captures. Tools that read it fail on a missing file if it is unset.
REFERENCE_DIR = Path(os.environ.get("ARCADE_REFERENCE_DIR") or "arcade-reference").expanduser()


def require_directory(
    parser: argparse.ArgumentParser, path: Path | None, option: str, variable: str
) -> Path:
    if path is None:
        value = os.environ.get(variable)
        if not value:
            parser.error(f"Specify {option} or set {variable} to a private input directory")
        path = Path(value)
    path = path.expanduser().resolve()
    if not path.is_dir():
        parser.error(f"{option} must be an existing directory: {path}")
    return path


def require_ki_rom_directory(parser: argparse.ArgumentParser, path: Path | None) -> Path:
    rom_dir = require_directory(parser, path, "--rom-dir", "ARCADE_ROM_DIR")
    if rom_dir.name != "kinst":
        parser.error("MAME needs the private ROM directory to be named kinst")
    return rom_dir
