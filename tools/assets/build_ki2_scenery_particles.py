#!/usr/bin/env python3
"""Package original generic particle sprites and preceding fade colors privately."""

import argparse
import hashlib
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[2]


def build(args):
    ram = args.ram.read_bytes()
    if len(ram) != 8388608:
        raise ValueError("Expected original KI2 L1.4 RAM")
    word = lambda offset: struct.unpack_from("<I", ram, offset)[0]
    if word(0x90140) != 0x88095D00 or word(0x95D04) != 3900 or word(0x96C40) != 4960:
        raise ValueError("Original particle sprite group route differs")
    if word(0x1815C) != 0x01D97023:
        raise ValueError("Original preceding-color fade instruction differs")
    colors = []
    for index in range(19):
        origin = word(0x30DCC + index * 4) - 0x88000000
        if not 64 <= origin < len(ram) - 64:
            raise ValueError("Palette outside RAM")
        colors.append(ram[origin - 64 : origin + 64])
    payload = b"".join(colors) + ram[0x95D00 : 0x95D00 + 8860]
    data = (
        struct.pack("<4s7I", b"K2PF", 1, 32 + len(payload), 0x88095D00, 8860, 19, 32, 0) + payload
    )
    output = args.output.resolve()
    if (
        not output.is_relative_to(ROOT / "content/packs/stages/ki2/assets")
        and not output.is_relative_to(ROOT / "assets/generated")
        and output.is_relative_to(ROOT)
    ):
        raise ValueError("Retail output must remain in ignored assets")
    if output.exists() and output.read_bytes() != data:
        raise ValueError("Refusing to replace different source content")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(data)
    receipt = dict(
        passed=output.read_bytes() == data,
        bytes=len(data),
        ram=str(args.ram.resolve()),
        ram_sha256=hashlib.sha256(ram).hexdigest(),
        output=str(output),
        sha256=hashlib.sha256(data).hexdigest(),
        tool_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        scope="Immutable original sprite and fade colors only",
    )
    args.receipt.parent.mkdir(parents=True, exist_ok=True)
    args.receipt.write_text(json.dumps(receipt, indent=2) + "\n")
    print(json.dumps(receipt))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ram", type=Path, required=True)
    p.add_argument(
        "--output",
        type=Path,
        default=ROOT / "content/packs/stages/ki2/assets/scenery-particles.bin",
    )
    p.add_argument("--receipt", type=Path, required=True)
    build(p.parse_args())
