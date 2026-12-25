#!/usr/bin/env python3
"""Package the original23e50/885a00e8 title RLE; retail pixels stay local."""

import argparse, hashlib, json, struct
from pathlib import Path
import arcade_ram


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ram", type=Path, default=arcade_ram.SELECTION)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--report", type=Path, required=True)
    a = p.parse_args()
    r = a.ram.read_bytes()
    ram_sha256 = arcade_ram.check_selection(r)
    start, end = struct.unpack_from("<II", r, 0x5A00E8)
    assert (start, end) == (0x8879ADB8, 0x887B612C)
    raw = r[start - 0x88000000 : end - 0x88000000]
    assert struct.unpack_from("<HH", raw) == (320, 240)
    count = 0
    i = 4
    while count < 76800:
        assert i + 3 <= len(raw)
        count += raw[i] + 1
        i += 3
    assert count == 76800 and raw[i:] == b"\0"  # Original next-entry alignment byte.
    raw = raw[:i]
    blob = struct.pack("<4sIII", b"KICT", 1, 16 + len(raw), 16) + raw
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_bytes(blob)
    receipt = dict(
        passed=True,
        source_ram_sha256=ram_sha256,
        source="23e50 ->2c624 ->c598;885a00e8",
        source_start=hex(start),
        source_end=hex(end),
        pixels=count,
        bytes=len(blob),
        sha256=hashlib.sha256(blob).hexdigest(),
    )
    a.report.parent.mkdir(parents=True, exist_ok=True)
    a.report.write_text(json.dumps(receipt, indent=2) + "\n")
    print(json.dumps(receipt))


if __name__ == "__main__":
    main()
