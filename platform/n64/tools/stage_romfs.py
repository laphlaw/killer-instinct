#!/usr/bin/env python3
"""Prune only generated ROM staging to its explicit Make asset manifest."""

import argparse, hashlib, json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--report", type=Path, required=True)
    p.add_argument("directory", type=Path)
    p.add_argument("files", nargs="+", type=Path)
    a = p.parse_args()
    root = a.directory.resolve()
    allowed = (ROOT / "build/n64").resolve()
    if not root.is_dir() or root == allowed or not root.is_relative_to(allowed):
        p.error("Expected generated staging below build/n64")
    expected = {f.resolve() for f in a.files}
    if len(expected) != len(a.files) or any(
        not f.is_file() or not f.is_relative_to(root) for f in expected
    ):
        p.error("Missing, duplicate or out-of-staging input")
    removed = []
    for f in root.rglob("*"):
        if (f.is_file() or f.is_symlink()) and f.resolve() not in expected:
            removed.append(str(f.relative_to(root)))
            f.unlink()
    removed_directories = []
    for d in sorted(
        (x for x in root.rglob("*") if x.is_dir()), key=lambda x: len(x.parts), reverse=True
    ):
        if not any(d.iterdir()):
            removed_directories.append(str(d.relative_to(root)))
            d.rmdir()
    actual = {f.resolve() for f in root.rglob("*") if f.is_file()}
    assert actual == expected
    rows = [
        {"path": str(f.relative_to(root)), "bytes": f.stat().st_size, "sha256": sha(f)}
        for f in sorted(expected)
    ]
    report = {
        "passed": True,
        "staging": str(root),
        "removed": sorted(removed),
        "removed_empty_directories": sorted(removed_directories),
        "files": rows,
        "bytes": sum(r["bytes"] for r in rows),
        "tool_sha256": sha(Path(__file__)),
    }
    a.report.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            {"staged_files": len(rows), "removed": sorted(removed), "bytes": report["bytes"]}
        )
    )


if __name__ == "__main__":
    main()
