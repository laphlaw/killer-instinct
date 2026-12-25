#!/usr/bin/env python3
"""Package immutable KI2 projected bundles/constants for the native reader.

No conversion, capture, or MAME launch occurs. Output cache.bin files are exact
3808-sector source bundles; the shared K2PC v4 companion remains exact1976bytes.
Retail bytes stay under ignored assets/generated or outside the repository.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct

from private_output import require_private

ROOT = Path(__file__).resolve().parents[2]
BASE = 0x88618000
BYTES = 3808 * 512
SLOTS = (6, 7, 8, 9, 10)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def inventory(data):
    if len(data) != BYTES:
        raise ValueError("Expected fixed3808-sector projected bundle")
    roots = struct.unpack_from("<7I", data)
    if roots[0] != BASE + 28 or any(not BASE <= p <= BASE + len(data) - 4 for p in roots):
        raise ValueError("Projected root table is outside immutable bundle")
    nv = struct.unpack_from("<I", data, roots[0] - BASE)[0]
    ne = struct.unpack_from("<H", data, roots[1] - BASE)[0]
    np = struct.unpack_from("<H", data, roots[2] - BASE)[0]
    if not 0 < nv <= 512 or not 0 < ne <= 512 or not 0 < np <= 256:
        raise ValueError("Projected geometry counts exceed native domains")
    if (
        roots[0] + 4 + nv * 12 != roots[1]
        or roots[1] + 2 + ne * 4 != roots[2]
        or roots[5] != roots[4] + 32
    ):
        raise ValueError("Projected table bounds differ from native reader")
    commands = 0
    objects = 0
    at = roots[5] - BASE
    while at + 4 <= len(data) and struct.unpack_from("<I", data, at)[0] != 0xFFFFFFFF:
        if at + 8 > len(data) or commands >= 32:
            raise ValueError("Truncated/excessive object command table")
        count = data[at]
        if not 1 <= count <= 6:
            raise ValueError("Invalid object command count")
        objects = max(objects, max(data[at + 2 : at + 2 + count]) + 1)
        if objects > 192:
            raise ValueError("Object index exceeds native storage")
        at += 8
        commands += 1
    if (
        at + 4 > len(data)
        or struct.unpack_from("<I", data, at)[0] != 0xFFFFFFFF
        or at + 4 + BASE != roots[6]
        or roots[6] - BASE + objects * 36 > len(data)
    ):
        raise ValueError("Object source bounds differ from native reader")
    return dict(
        vertices=nv,
        edges=ne,
        polygons=np,
        commands=commands,
        objects=objects,
        roots=[hex(p) for p in roots],
    )


def build(args):
    output = args.output.resolve()
    receipt_path = args.manifest.resolve()
    require_private(output, "The projected cache folder")
    require_private(receipt_path, "The identity receipt")
    extraction = json.loads(args.bundles_manifest.read_text())
    constants_receipt = json.loads(args.constants_manifest.read_text())
    if (
        not extraction.get("passed")
        or extraction.get("fixed_sectors") != 3808
        or extraction.get("load_base") != hex(BASE)
    ):
        raise ValueError("Expected successful immutable source extraction")
    constants = args.constants.read_bytes()
    if (
        not constants_receipt.get("passed")
        or constants_receipt.get("version") != 4
        or constants_receipt.get("format") != "K2PC"
        or constants_receipt.get("bytes") != 1976
        or constants_receipt.get("sha256") != sha(constants)
        or constants_receipt.get("ram_sha256") != extraction.get("ram_sha256")
    ):
        raise ValueError("Constants identity/provenance differs from supplied extraction")
    if len(constants) != 1976 or struct.unpack_from("<4s4I", constants) != (
        b"K2PC",
        4,
        1976,
        348,
        19,
    ):
        raise ValueError("Expected K2PC v4 native constants format")
    entries = {entry["slot"]: entry for entry in extraction["stages"]}
    planned = []
    for slot in SLOTS:
        entry = entries[slot]
        source_path = Path(entry["path"])
        data = source_path.read_bytes()
        if (
            entry.get("format_hypothesis") != "projected-candidate"
            or len(data) != entry["bytes"]
            or sha(data) != entry["sha256"]
        ):
            raise ValueError(f"Source slot{slot} identity/format differs")
        metadata = inventory(data)
        path = output / f"stage{slot:02d}/cache.bin"
        if path.exists() and path.read_bytes() != data:
            raise ValueError(f"Refusing to overwrite different projected cache: {path}")
        planned.append((slot, source_path, data, path, metadata))
    companion = output / "projected-constants.bin"
    previous = None
    if companion.exists() and companion.read_bytes() != constants:
        prior = companion.read_bytes()
        # The validated sequence-overrun correction expands the existing v3
        # companion. Old playable app bundles retain their own prior bytes.
        if len(prior) != 1760 or struct.unpack_from("<4s4I", prior) != (b"K2PC", 3, 1760, 132, 19):
            raise ValueError("Refusing to overwrite different projected constants")
        previous = dict(version=3, bytes=len(prior), sha256=sha(prior))
    results = []
    for slot, source_path, data, path, metadata in planned:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        assert path.read_bytes() == data, "Projected bundle roundtrip differs"
        results.append(
            dict(
                source_slot=slot,
                source_path=str(source_path.resolve()),
                source_sha256=sha(data),
                output=str(path),
                bytes=len(data),
                sha256=sha(path.read_bytes()),
                payload_roundtrip_exact=True,
                **metadata,
            )
        )
    output.mkdir(parents=True, exist_ok=True)
    companion.write_bytes(constants)
    assert companion.read_bytes() == constants, "Constants roundtrip differs"
    receipt = dict(
        passed=True,
        scope="Five immutable projected bundles and shared native constants packaging only; no scene/app/render acceptance",
        stages=results,
        constants=dict(
            path=str(companion),
            version=4,
            bytes=1976,
            sha256=sha(constants),
            roundtrip_exact=True,
            previous=previous,
        ),
        inputs={
            str(args.bundles_manifest.resolve()): sha(args.bundles_manifest.read_bytes()),
            str(args.constants_manifest.resolve()): sha(args.constants_manifest.read_bytes()),
            str(args.constants.resolve()): sha(constants),
        },
        tool_sha256=sha(Path(__file__).read_bytes()),
    )
    receipt_path.parent.mkdir(parents=True, exist_ok=True)
    receipt_path.write_text(json.dumps(receipt, indent=2, sort_keys=True) + "\n")
    print(
        json.dumps(
            dict(passed=True, stages=len(results), constants_bytes=1976, manifest=str(receipt_path))
        )
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bundles-manifest", type=Path, required=True)
    p.add_argument("--constants", type=Path, required=True)
    p.add_argument("--constants-manifest", type=Path, required=True)
    p.add_argument("--output", type=Path, default=ROOT / "content/packs/stages/ki2/assets")
    p.add_argument("--manifest", type=Path, required=True)
    build(p.parse_args())
