#!/usr/bin/env python3
"""Run shared session result, draw rematch, and versus continue checks."""

from pathlib import Path
import subprocess


def main():
    root = Path(__file__).resolve().parents[3]
    output = root / "build/n64-main-session-rematch"
    output.mkdir(parents=True, exist_ok=True)
    binary = output / "session"
    sources = ("tests/modern/session.c", "runtime/session.c", "runtime/records.c")
    command = [
        "cc",
        "-std=c11",
        "-O2",
        "-g",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-Wno-misleading-indentation",
        "-fsanitize=address,undefined",
        "-fno-omit-frame-pointer",
        "-I.",
        *sources,
        "-o",
        str(binary),
    ]
    subprocess.run(command, cwd=root, check=True)
    subprocess.run([binary], cwd=root, check=True)


if __name__ == "__main__":
    main()
