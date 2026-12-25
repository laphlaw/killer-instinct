#!/usr/bin/env python3
"""Reject tracked files that contain a path to someone's home folder."""

from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
HOME = re.compile(r"/Users/[A-Za-z]|/home/[a-z]+/|C:\\Users\\[A-Za-z]")


def main():
    tracked = subprocess.run(
        ["git", "ls-files", "-z"], cwd=ROOT, check=True, capture_output=True, text=True
    )
    found = []
    for name in filter(None, tracked.stdout.split("\0")):
        path = ROOT / name
        if (
            name.startswith("third_party/")
            or path == Path(__file__).resolve()
            or not path.is_file()
        ):
            continue
        text = path.read_bytes().decode("utf-8", "ignore")
        found += [
            f"{name}:{number}: {line.strip()[:120]}"
            for number, line in enumerate(text.splitlines(), 1)
            if HOME.search(line)
        ]
    print("\n".join(found) or "No home-folder paths")
    return int(bool(found))


if __name__ == "__main__":
    sys.exit(main())
