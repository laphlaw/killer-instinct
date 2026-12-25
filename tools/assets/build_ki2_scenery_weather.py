#!/usr/bin/env python3
"""Package the original KI2 weather emitter descriptors and sequence selector."""

import argparse
import hashlib
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[2]


def build(args):
    ram = args.ram.read_bytes()
    assert len(ram) == 0x800000
    for offset, expected in [(0x13450, 0x93D1005B), (0x13458, 0x277B33F0), (0x13680, 0x92100000)]:
        assert struct.unpack_from("<I", ram, offset)[0] == expected, hex(offset)
    templates = 96 if args.include_street else 64
    payload = ram[0x133F0 : 0x133F0 + templates] + ram[0x1368C:0x13690] + ram[0x97F9C:0x9A0A0]
    data = (
        struct.pack(
            "<4s7I",
            b"K2SW",
            2 if args.include_street else 1,
            8488 + templates,
            templates,
            4,
            0x88097F9C,
            8452,
            0,
        )
        + payload
    )
    out = args.output.resolve()
    assert out.is_relative_to(ROOT / "content/packs/stages/ki2/assets")
    if out.exists():
        assert out.read_bytes() == data
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
    args.receipt.write_text(
        json.dumps(
            dict(
                passed=True,
                ram=str(args.ram),
                ram_sha256=hashlib.sha256(ram).hexdigest(),
                output=str(out),
                bytes=len(data),
                sha256=hashlib.sha256(data).hexdigest(),
                scope="Original emitter templates/sequence selector only, not behavior acceptance",
            ),
            indent=2,
        )
        + "\n"
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ram", type=Path, required=True)
    p.add_argument(
        "--output",
        type=Path,
        default=ROOT / "content/packs/stages/ki2/assets/scenery-weather-v1.bin",
    )
    p.add_argument("--receipt", type=Path, required=True)
    p.add_argument(
        "--include-street",
        action="store_true",
        help="Package all three original descriptors in K2SWv2; use a distinct output path",
    )
    build(p.parse_args())
