"""Stage the shared N64 arithmetic implementation for isolated comparison builds."""

from pathlib import Path
from shutil import copyfile

ROOT = Path(__file__).resolve().parents[3]


def prepare(output):
    copyfile(ROOT / "platform/n64/src/runtime/math_compat.c", output)
    return output
