"""Import or verify the N64 asset bundle (assets.dfs) and its tables."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory

MANIFEST = Path(__file__).with_name("playable_assets.json")


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def accepted(entry):
    """Return the digests a file may have: the bundle may leave out the 2025 narration."""
    return {entry["sha256"], entry.get("sha256_original_narration", entry["sha256"])}


def verify(path, entry):
    if not path.is_file():
        raise SystemExit(f"Missing playable asset {path}")
    if digest(path) not in accepted(entry):
        raise SystemExit(f"Playable asset differs from {MANIFEST.name}: {path}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="private asset package directory")
    parser.add_argument(
        "--import-from",
        type=Path,
        metavar="BUILD",
        help="directory containing a packed full-playable filesystem and generated tables",
    )
    args = parser.parse_args()
    entries = json.loads(MANIFEST.read_text())
    if args.import_from:
        args.directory.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=args.directory) as tmp:
            for name, entry in entries.items():
                source = args.import_from / entry["source"]
                staged = Path(tmp) / name
                shutil.copyfile(source, staged)
                verify(staged, entry)
            for name in entries:
                (Path(tmp) / name).replace(args.directory / name)
    else:
        for name, entry in entries.items():
            verify(args.directory / name, entry)


if __name__ == "__main__":
    main()
