#!/usr/bin/env python3
"""Check, or with --fix apply, the C and Python formatting.

Needs the versions in requirements-format.txt. clang-format reads
.clang-format-ignore for files it must leave alone.
"""

import argparse
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
C_SUFFIXES = (".c", ".cpp", ".h", ".m")
BATCH = 100


def tracked():
    output = subprocess.run(
        ["git", "ls-files", "-z"], cwd=ROOT, check=True, capture_output=True, text=True
    )
    return [name for name in output.stdout.split("\0") if name]


def clang_format(names, fix):
    """Format included fragments as C, because clang-format does not know .inc."""
    failed = 0
    flags = ["-i"] if fix else ["--dry-run", "--Werror"]
    plain = [name for name in names if name.endswith(C_SUFFIXES)]
    for start in range(0, len(plain), BATCH):
        failed |= subprocess.run(
            ["clang-format", *flags, *plain[start : start + BATCH]], cwd=ROOT
        ).returncode
    for name in (name for name in names if name.endswith(".inc")):
        path = ROOT / name
        text = path.read_bytes()
        formatted = subprocess.run(
            ["clang-format", f"--assume-filename={name.removesuffix('.inc')}.c"],
            cwd=ROOT,
            input=text,
            check=True,
            capture_output=True,
        ).stdout
        if formatted != text:
            print(f"{name}: not formatted")
            failed = 1
            if fix:
                path.write_bytes(formatted)
    return failed


def ignored(names):
    """Names covered by .clang-format-ignore, which does not apply to piped text."""
    patterns = [
        line.strip()
        for line in (ROOT / ".clang-format-ignore").read_text().splitlines()
        if line.strip() and not line.startswith("#")
    ]
    return {
        name
        for name in names
        for pattern in patterns
        if Path(name).match(pattern.replace("/**", "/*"))
        or (pattern.endswith("/**") and name.startswith(pattern[:-2]))
    }


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--fix", action="store_true")
    args = parser.parse_args()
    names = [
        name
        for name in tracked()
        if name.endswith((*C_SUFFIXES, ".inc")) and not (ROOT / name).is_symlink()
    ]
    skip = ignored(names)
    failed = clang_format([name for name in names if name not in skip], args.fix)
    failed |= subprocess.run(
        ["ruff", "format", *([] if args.fix else ["--check"]), "."], cwd=ROOT
    ).returncode
    return int(bool(failed) and not args.fix)


if __name__ == "__main__":
    sys.exit(main())
