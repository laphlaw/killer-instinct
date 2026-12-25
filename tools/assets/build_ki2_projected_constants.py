#!/usr/bin/env python3
"""Package KI2 object sequences/additive colors from the user's original RAM.

The1976-byte K2PC companion contains a20-byte header,348source sequence bytes,
nineteen32-color LE555 additive palettes and four8-byte entrance camera records and90angle thresholds.
Original code/pixel payloads are never written to Git.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct

from private_output import is_private

ROOT = Path(__file__).resolve().parents[2]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    args = parser.parse_args()
    data = args.ram.read_bytes()
    if len(data) != 8388608:
        parser.error("Expected original8MiB KI2 L1.4 RAM")
    table = struct.unpack_from("<10I", data, 0x32148)
    expected = (
        0x8801F7C0,
        0x8801F814,
        0x8801F8AC,
        0x8801F9A8,
        0x8801FC14,
        0x8801F78C,
        0x8801FC4C,
        0x8801F664,
        0x8801F6E8,
        0x8801FD0C,
    )
    if table != expected:
        parser.error("Original object update dispatch differs")
    output = args.output.resolve()
    for path, what in ((output, "The constants"), (args.manifest, "The source manifest")):
        if not is_private(path):
            parser.error(f"{what} must stay out of Git: {path}")
    sequences = data[0x320C0:0x3221C]
    palettes = []
    addresses = []
    for index in range(19):
        pointer = struct.unpack_from("<I", data, 0x30DCC + index * 4)[0]
        offset = pointer - 0x88000000
        if not 0 <= offset <= len(data) - 64:
            parser.error("Additive palette pointer out of bounds")
        palettes.append(data[offset : offset + 64])
        addresses.append(hex(pointer))
    entrances = data[0x320A0:0x320C0]
    packed = (
        struct.pack("<4s4I", b"K2PC", 4, 1976, 348, 19)
        + sequences
        + b"".join(palettes)
        + entrances
        + data[0x32170:0x322D8]
    )
    assert len(packed) == 1976
    if output.exists() and output.read_bytes() != packed:
        parser.error("Refusing to replace a different constants cache")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(packed)
    assert output.read_bytes() == packed
    receipt = dict(
        passed=True,
        format="K2PC",
        version=4,
        bytes=len(packed),
        path=str(output),
        sha256=sha(packed),
        ram=str(args.ram.resolve()),
        ram_sha256=sha(data),
        tool_sha256=sha(Path(__file__).read_bytes()),
        sequence_address="0x880320c0",
        additive_palette_addresses=addresses,
        entrances_address="0x880320a0",
        scope="Original immutable sequence/palette/camera constants only; no object lifecycle or renderer acceptance",
    )
    args.manifest.parent.mkdir(parents=True, exist_ok=True)
    args.manifest.write_text(json.dumps(receipt, indent=2) + "\n")
    print(
        json.dumps(
            dict(passed=True, bytes=1976, path=str(output), manifest=str(args.manifest.resolve()))
        )
    )


if __name__ == "__main__":
    main()
