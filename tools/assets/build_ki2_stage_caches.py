#!/usr/bin/env python3
"""Package unchanged user-owned KI2 scanline bundles into native KI2S v1 caches.

The64-byte little-endian header contains magic/version/total size at0/4/8,
source slot/mode/camera divisor at12/16/20, immutable loadbase/source bytes
at24/28, maximum scroll784 at32, key thresholds[8] at36, width/height at44/48,
and three reserved zero words at52/56/60. Payload bytes remain unchanged.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct

from private_output import require_private

ROOT = Path(__file__).resolve().parents[2]
SLOTS = (0, 1, 3, 4, 5, 11, 12, 15)
MODES = (3, 0, 0, 2, 0, 1, 4, 0)
DIVISORS = (230, 170, 270, 270, 420, 260, 160, 260)
THRESHOLDS = bytes((0, 13, 28, 42, 56, 70, 85, 99))
SOURCE_BYTES = 3808 * 512
BASE = 0x88618000


def sha(data):
    return hashlib.sha256(data).hexdigest()


def build(args):
    output, manifest_path = args.output.resolve(), args.manifest.resolve()
    require_private(manifest_path, "The identity manifest")
    require_private(output, "The stage cache folder")
    ram = args.ram.read_bytes()
    if len(ram) != 8388608:
        raise ValueError("Expected original8MiB KI2 RAM constants image")
    # Original animation mode caller88000bac..be0 including every branch delay.
    words = (
        0x24020003,
        0x1060000A,
        0x24010004,
        0x10610008,
        0x24020002,
        0x2401000C,
        0x10610005,
        0x24020004,
        0x2401000B,
        0x14610002,
        0x00001025,
        0x24020001,
        0x0E00B764,
        0,
    )
    for i, expected in enumerate(words):
        actual = struct.unpack_from("<I", ram, 0xBAC + i * 4)[0]
        if actual != expected:
            raise ValueError(f"Original animation caller word {0x88000BAC + i * 4:08x} differs")
    if ram[0x3D170:0x3D178] != THRESHOLDS:
        raise ValueError("Original source key thresholds differ")
    original = json.loads(args.bundles_manifest.read_text())
    if (
        not original.get("passed")
        or original.get("fixed_sectors") != 3808
        or original.get("load_base") != hex(BASE)
    ):
        raise ValueError("Expected successful fixed3808-sector source extraction manifest")
    if original.get("ram_sha256") != sha(ram):
        raise ValueError("Constants RAM identity differs from extraction manifest")
    entries = {entry["slot"]: entry for entry in original["stages"]}
    planned = []
    for slot, mode, divisor in zip(SLOTS, MODES, DIVISORS):
        if struct.unpack_from("<H", ram, 0x16B48 + slot * 2)[0] != divisor:
            raise ValueError(f"Source camera divisor differs for slot{slot}")
        entry = entries[slot]
        if entry["format_hypothesis"] != "scanline-candidate":
            raise ValueError(f"Unexpected source format for slot{slot}")
        source_path = Path(entry["path"])
        source = source_path.read_bytes()
        if len(source) != SOURCE_BYTES or sha(source) != entry["sha256"]:
            raise ValueError(f"Source identity differs for slot{slot}")
        header = bytearray(64)
        struct.pack_into(
            "<4s8I",
            header,
            0,
            b"KI2S",
            1,
            64 + len(source),
            slot,
            mode,
            divisor,
            BASE,
            len(source),
            784,
        )
        header[36:44] = THRESHOLDS
        struct.pack_into("<2I", header, 44, 320, 240)
        cache = bytes(header) + source
        path = output / f"stage{slot:02d}" / "cache.bin"
        if path.exists() and path.read_bytes() != cache:
            raise ValueError(f"Refusing to replace different cache: {path}")
        planned.append((slot, mode, divisor, source_path, source, path, cache))
    results = []
    for slot, mode, divisor, source_path, source, path, cache in planned:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(cache)
        readback = path.read_bytes()
        assert readback == cache and readback[64:] == source, "Cache roundtrip differs"
        results.append(
            dict(
                source_slot=slot,
                source_mode=mode,
                camera_divisor=divisor,
                source_path=str(source_path),
                source_sha256=sha(source),
                output=str(path),
                bytes=len(readback),
                sha256=sha(readback),
                payload_roundtrip_exact=True,
            )
        )
    # Runtime5 water's additive caller sets BC10. Its color table is code/data,
    # separate from the immutable stage tile palette. Ship only these64bytes.
    water_pointer = struct.unpack_from("<I", ram, 0x30DCC + 10 * 4)[0]
    if water_pointer != 0x88031462:
        raise ValueError("Original runtime5 additive water palette route differs")
    water = ram[water_pointer - 0x88000000 : water_pointer - 0x88000000 + 64]
    bridge = struct.pack("<4s3I", b"KI2L", 1, 80, 32) + water
    bridge_path = output / "stage05/bridge.bin"
    if bridge_path.exists() and bridge_path.read_bytes() != bridge:
        raise ValueError("Refusing to replace different bridge companion")
    bridge_path.write_bytes(bridge)
    assert bridge_path.read_bytes()[16:] == water
    receipt = dict(
        passed=True,
        format="KI2S",
        version=1,
        header_bytes=64,
        scope="Eight immutable scanline source bundles packaged with verified original constants; no render or integration acceptance",
        ram=str(args.ram.resolve()),
        ram_sha256=sha(ram),
        bundles_manifest=str(args.bundles_manifest.resolve()),
        bundles_manifest_sha256=sha(args.bundles_manifest.read_bytes()),
        tool_sha256=sha(Path(__file__).read_bytes()),
        stages=results,
        bridge=dict(
            path=str(bridge_path),
            bytes=len(bridge),
            sha256=sha(bridge),
            source_address=hex(water_pointer),
            payload_roundtrip_exact=True,
        ),
    )
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(json.dumps(receipt, indent=2, sort_keys=True) + "\n")
    print(json.dumps(dict(passed=True, stages=len(results), manifest=str(manifest_path))))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bundles-manifest", type=Path, required=True)
    parser.add_argument("--ram", type=Path, required=True)
    parser.add_argument("--output", type=Path, default=ROOT / "content/packs/stages/ki2/assets")
    parser.add_argument("--manifest", type=Path, required=True)
    build(parser.parse_args())
