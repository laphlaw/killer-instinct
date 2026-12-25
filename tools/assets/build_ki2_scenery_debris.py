#!/usr/bin/env python3
"""Package the original KI2 debris spawn templates and integer rotation table."""

import argparse
import hashlib
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[2]


def build(args):
    ram = args.ram.read_bytes()
    if len(ram) != 8388608:
        raise ValueError("Expected original8MiB KI2 RAM")
    for at, expected in ((0x7E60, 0x27BDFFF8), (0x14EF0, 0x3C148801)):
        if struct.unpack_from("<I", ram, at)[0] != expected:
            raise ValueError(f"Original debris owner changed at{at:08x}")
    data = (
        struct.pack("<4s7I", b"K2SD", 1, 312, 216, 64, 0, 0, 0)
        + ram[0x7D80:0x7E58]
        + ram[0x14FA8:0x14FE8]
    )
    output = args.output.resolve()
    if not output.is_relative_to(ROOT / "content/packs/stages/ki2/assets"):
        raise ValueError("Original payload must remain in ignored stage assets")
    if output.exists() and output.read_bytes() != data:
        raise ValueError("Refusing to replace different original data")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(data)
    receipt = dict(
        passed=output.read_bytes() == data,
        input=str(args.ram.resolve()),
        input_sha256=hashlib.sha256(ram).hexdigest(),
        output=str(output),
        bytes=len(data),
        sha256=hashlib.sha256(data).hexdigest(),
        tool_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        scope="Nine original24-byte spawn templates and64 integer trigonometry bytes; not lifecycle acceptance",
    )
    args.receipt.parent.mkdir(parents=True, exist_ok=True)
    args.receipt.write_text(json.dumps(receipt, indent=2) + "\n")
    print(json.dumps(receipt))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ram", type=Path, required=True)
    p.add_argument(
        "--output", type=Path, default=ROOT / "content/packs/stages/ki2/assets/scenery-debris.bin"
    )
    p.add_argument("--receipt", type=Path, required=True)
    build(p.parse_args())
