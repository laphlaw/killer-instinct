#!/usr/bin/env python3
"""Retain the exact original ending directory, with its original logical length.

Owner data only; no extraction, timeline changes or upstream writes. Native
KiEndings selected-init validates this prefix with its declared logical size.
"""

import hashlib, json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "assets/generated/selection/ending-movies.bin"
PREFIX_BYTES = 18504
PREFIX_SHA = "19d741705d6bd6f50a541f7dbeb527ae91242ddb79c6a43a46ee06153749679e"


def sha(b):
    return hashlib.sha256(b).hexdigest()


def main():
    data = SOURCE.read_bytes()
    assert (
        len(data) == 19975752
        and sha(data) == "6418cc7d4b865860dcd1edb1e380b114a64d4c45c203b37ebf5cab52bd78c632"
    ), "Retained ending source changed"
    prefix = data[:PREFIX_BYTES]
    assert sha(prefix) == PREFIX_SHA
    output = ROOT / "assets/generated/selection/ending-metadata.bin"
    output.parent.mkdir(parents=True, exist_ok=True)
    temp = output.with_suffix(".n64-copy")
    temp.write_bytes(prefix)
    temp.replace(output)
    assert output.read_bytes() == prefix
    report = {
        "passed": True,
        "scope": __doc__,
        "source": str(SOURCE),
        "source_bytes": len(data),
        "source_sha256": sha(data),
        "output": str(output),
        "output_bytes": len(prefix),
        "output_sha256": sha(prefix),
        "tool_sha256": sha(Path(__file__).read_bytes()),
    }
    out = ROOT / "build/n64-ending-metadata"
    out.mkdir(parents=True, exist_ok=True)
    (out / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"passed": True, "bytes": len(prefix), "sha256": sha(prefix)}))


if __name__ == "__main__":
    main()
