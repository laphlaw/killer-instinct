#!/usr/bin/env python3
"""Package the original Combo City still; retail bytes stay local/ignored."""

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
    start, end = struct.unpack_from("<II", r, 0x5A00F0)
    assert (start, end) == (0x887CD440, 0x887D3650)
    stream = r[start - 0x88000000 : end - 0x88000000]
    assert stream[:3] == bytes((3, 1, 0))
    blob = (
        struct.pack("<4sIII", b"KIRP", 1, 208 + len(stream), 208)
        + r[0x41470:0x414F0]
        + r[0x338C0:0x33900]
        + stream
    )
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_bytes(blob)
    report = dict(
        passed=True,
        ram=str(a.ram),
        ram_sha256=ram_sha256,
        stream_start=hex(start),
        stream_end=hex(end),
        bytes=len(blob),
        sha256=hashlib.sha256(blob).hexdigest(),
        source="Original27038 uses885a00f0 via2cd58/31170/31250; immutable single320x240 movie frame",
    )
    a.report.parent.mkdir(parents=True, exist_ok=True)
    a.report.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report))


if __name__ == "__main__":
    main()
