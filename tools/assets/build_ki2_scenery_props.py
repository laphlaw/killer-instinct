#!/usr/bin/env python3
"""Package original KI2 scenery descriptors, animation data and used palettes."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
from inventory_ki2_stage_objects import inventory

ROOT = Path(__file__).resolve().parents[2]


def build(args):
    ram = args.ram.read_bytes()
    rows = inventory(ram)
    ids = sorted({o["palette"] for s in rows["stages"] for o in s["objects"] if o["draw_class"]})
    if ids != [9, 78, 79, 80, 81, 84, 85, 91]:
        raise ValueError("Original scenery palette inventory differs")
    mask = bytearray(16)
    palettes = bytearray(32768)
    for i in ids:
        mask[i // 8] |= 1 << (i % 8)
        palettes[i * 256 : (i + 1) * 256] = ram[0x90100 + i * 256 : 0x90200 + i * 256]
    constructors = ram[0x16FB8:0x176D4]
    scripts = ram[0x5E410:0x60810]
    payload = constructors + scripts + mask + palettes
    data = (
        struct.pack(
            "<4s7I", b"K2SP", 1, 32 + len(payload), len(constructors), len(scripts), 128, 0, 0
        )
        + payload
    )
    output = args.output.resolve()
    if (
        output.is_relative_to(ROOT)
        and not output.is_relative_to(ROOT / "content/packs/stages/ki2/assets")
        and not output.is_relative_to(ROOT / "assets/generated")
    ):
        raise ValueError("Original payload must remain in ignored assets")
    if output.exists() and output.read_bytes() != data:
        raise ValueError("Refusing to replace different original content")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(data)
    receipt = dict(
        passed=output.read_bytes() == data,
        ram=str(args.ram.resolve()),
        ram_sha256=hashlib.sha256(ram).hexdigest(),
        output=str(output),
        bytes=len(data),
        sha256=hashlib.sha256(data).hexdigest(),
        tool_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        palettes=ids,
        scope="Immutable original descriptor/animation/palette data; not behavior acceptance",
    )
    args.receipt.parent.mkdir(parents=True, exist_ok=True)
    args.receipt.write_text(json.dumps(receipt, indent=2) + "\n")
    print(json.dumps(receipt))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ram", type=Path, required=True)
    p.add_argument(
        "--output", type=Path, default=ROOT / "content/packs/stages/ki2/assets/scenery-props.bin"
    )
    p.add_argument("--receipt", type=Path, required=True)
    build(p.parse_args())
