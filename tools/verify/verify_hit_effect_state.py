#!/usr/bin/env python3
"""Compatibility entry point for the optional arcade reference check."""

from pathlib import Path
from runpy import run_path


if __name__ == "__main__":
    run_path(
        str(Path(__file__).resolve().parents[2] / "tests/reference/verify_hit_effect_state.py"),
        run_name="__main__",
    )
