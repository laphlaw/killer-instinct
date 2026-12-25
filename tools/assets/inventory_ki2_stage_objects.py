#!/usr/bin/env python3
"""Inventory KI2 L1.4 scenery constructors from an owner's original RAM dump.

This inventories the separate actor/scenery system, not the scanline movie or
projected mesh command tables. Output is evidence of omitted objects, not proof
of their appearance, trigger, animation, or native implementation.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct

SLOTS = (0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 15)
BASE = 0x88000000


def inventory(ram):
    if len(ram) != 0x800000:
        raise ValueError("Expected original 8 MiB KI2 L1.4 RAM")

    def word(offset):
        return struct.unpack_from("<I", ram, offset)[0]

    # Constructor table and update dispatch must be the recovered L1.4 owners.
    for offset, expected in (
        (0x16E78, 0x24846FB8),
        (0x16F64, 0x24A50014),
        (0x3518, 0x24E70604),
        (0x299C, 0x24010002),
        (0x29A4, 0x24010011),
        (0x29AC, 0x24010070),
        (0x29BC, 0x28810014),
        (0x29CC, 0x318C0002),
        (0x29E4, 0x24160030),
        (0x2A00, 0x24160090),
    ):
        if word(offset) != expected:
            raise ValueError(f"Original instruction changed at {BASE + offset:08x}")
    stages = []
    for slot in SLOTS:
        runtime = 6 if 6 <= slot <= 10 else slot
        pointer = word(0x16FB8 + runtime * 4)
        offset = pointer - BASE
        if not 0 <= offset <= len(ram) - 8:
            raise ValueError("Constructor pointer outside RAM")
        count = word(offset + 4)
        if not 2 <= count <= 40 or offset + 8 + count * 20 > len(ram):
            raise ValueError("Invalid constructor count")
        objects = []
        for index in range(2, count):
            record = ram[offset + 8 + index * 20 : offset + 28 + index * 20]
            kind, palette, animation, sequence = record[:4]
            fixed_projection_scale = bool(kind & 128)
            kind &= 127
            x, depth_flags, elevation = struct.unpack_from("<iii", record, 4)
            draw_class = ram[0x306EC + kind]
            initial_shadow = (
                0 < draw_class < 128
                and draw_class not in (2, 17)
                and (draw_class != 112 or bool(record[16] & 4))
            )
            objects.append(
                dict(
                    index=index,
                    type=kind,
                    palette=palette,
                    record_flags=record[16],
                    initial_shadow=initial_shadow,
                    fixed_projection_scale=fixed_projection_scale,
                    initial_scale=record[17] << 8,
                    parameter_e0=record[18],
                    parameter_e1=record[19],
                    animation=animation,
                    sequence=sequence,
                    x=x,
                    depth=depth_flags & ~31,
                    depth_flags=depth_flags & 31,
                    elevation=elevation,
                    update_owner=f"{word(0x30604 + kind * 4):08x}",
                    draw_class=ram[0x306EC + kind],
                )
            )
        stages.append(
            dict(
                slot=slot,
                runtime=runtime,
                constructor=f"{pointer:08x}",
                scenery_count=count - 2,
                objects=objects,
            )
        )
    owners = {}
    for stage in stages:
        for obj in stage["objects"]:
            owners.setdefault(obj["update_owner"], []).append(
                dict(slot=stage["slot"], index=obj["index"], type=obj["type"])
            )
    return dict(
        source_sha256=hashlib.sha256(ram).hexdigest(),
        scope="Original separate scenery constructor inventory only; visual identities and triggers unverified",
        update_owners=[
            dict(address=address, constructor_references=rows)
            for address, rows in sorted(owners.items())
        ],
        stages=stages,
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    result = inventory(args.ram.read_bytes())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2) + "\n")
    for stage in result["stages"]:
        print(f"slot={stage['slot']:2} separate_scenery={stage['scenery_count']:2}")
