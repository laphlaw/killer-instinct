#!/usr/bin/env python3
"""Extract KI2 L1.4 stage slots from the user's disk; proprietary output stays private.

The source loader reads 0xee0 sectors, not the legacy size column. Inventory
and runtime byte equality establish extraction only, not complete rendering.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct

from private_output import require_private

BASE = 0x88000000
TABLE = 0x16A48
LOAD_BASE = 0x88618000
SECTORS = 0xEE0
SLOTS = (0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 15)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def extract(args):
    ram = args.ram.read_bytes()
    if len(ram) != 8388608:
        raise ValueError("Expected full 8 MiB original KI2 RAM")
    # Actual 169cc..16a44 loader: index*16, table16a48, fixed read to88618000.
    words = {
        0x169D8: 0x254A6A48,
        0x169DC: 0x00042100,
        0x16A34: 0x3C088861,
        0x16A38: 0x8C850000,
        0x16A3C: 0x24060EE0,
        0x16A40: 0x0A006EB4,
        0x16A44: 0x35088000,
    }
    # v1.4 MIPS register words are checked independently of disassembler text.
    for offset, expected in words.items():
        actual = struct.unpack_from("<I", ram, offset)[0]
        if actual != expected:
            raise ValueError(f"Loader word {BASE + offset:08x}: {actual:08x} != {expected:08x}")
    rows = [struct.unpack_from("<4I", ram, TABLE + i * 16) for i in range(16)]
    nonempty = tuple(i for i, row in enumerate(rows) if row[0])
    if nonempty != SLOTS:
        raise ValueError(f"Unexpected stage slot inventory: {nonempty}")
    disk_size = args.disk.stat().st_size
    if disk_size != 457673216:
        raise ValueError("Unexpected KI2 disk size")
    if args.runtime_slot is not None:
        runtime = 6 if 6 <= args.runtime_slot <= 10 else args.runtime_slot
        if (ram[0x7F5704], ram[0x7F5706]) != (runtime, args.runtime_slot):
            raise ValueError("Captured actual stage identity differs from requested runtime slot")
    output = args.output.resolve()
    require_private(output, "The extracted stage data")
    output.mkdir(parents=True, exist_ok=False)
    manifest = dict(
        scope="Immutable KI2 stage-slot extraction only; render/animation/camera unverified",
        source_ram=str(args.ram.resolve()),
        ram_sha256=sha(ram),
        disk=str(args.disk.resolve()),
        disk_bytes=disk_size,
        tool_sha256=sha(Path(__file__).read_bytes()),
        load_base=hex(LOAD_BASE),
        loader_table=hex(BASE + TABLE),
        fixed_sectors=SECTORS,
        stages=[],
    )
    with args.disk.open("rb") as disk:
        for slot in SLOTS:
            sector, legacy_size, auxiliary_sector, flags = rows[slot]
            if not 0 < sector * 512 < disk_size - SECTORS * 512:
                raise ValueError(f"Out-of-bounds slot {slot}")
            disk.seek(sector * 512)
            bundle = disk.read(SECTORS * 512)
            assert len(bundle) == SECTORS * 512
            path = output / f"stage-{slot:02d}.bin"
            path.write_bytes(bundle)
            assert path.read_bytes() == bundle
            first = struct.unpack_from("<I", bundle)[0]
            kind = "projected-candidate" if first == LOAD_BASE + 28 else "scanline-candidate"
            match = None
            if args.runtime_slot == slot:
                start = LOAD_BASE - BASE
                match = ram[start : start + len(bundle)] == bundle
                if not match:
                    raise ValueError(f"Live slot {slot} differs from disk bundle")
            auxiliary = None
            if auxiliary_sector:
                # 169f0..16a14: original intro stream read to880f8000.
                # Preserve this separately; its presentation ownership is open.
                disk.seek(auxiliary_sector * 512)
                data = disk.read(0xBBA * 512)
                if len(data) != 0xBBA * 512:
                    raise ValueError(f"Truncated auxiliary stream for {slot}")
                auxiliary_path = output / f"stage-{slot:02d}-auxiliary.bin"
                auxiliary_path.write_bytes(data)
                auxiliary = dict(
                    path=str(auxiliary_path),
                    bytes=len(data),
                    sha256=sha(data),
                    scope="Original auxiliary stream; ownership not yet qualified",
                )
            manifest["stages"].append(
                dict(
                    slot=slot,
                    sector=sector,
                    legacy_size_ignored_by_loader=legacy_size,
                    auxiliary_sector=auxiliary_sector,
                    auxiliary_flags=hex(flags),
                    bytes=len(bundle),
                    sha256=sha(bundle),
                    path=str(path),
                    format_hypothesis=kind,
                    runtime_exact=match,
                    auxiliary=auxiliary,
                )
            )
    manifest["passed"] = True
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(json.dumps(manifest, indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("ram", "disk", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument(
        "--runtime-slot",
        type=int,
        choices=SLOTS,
        help="Require captured runtime bundle equality for this observed slot",
    )
    extract(parser.parse_args())
