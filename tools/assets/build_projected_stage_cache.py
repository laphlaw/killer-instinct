#!/usr/bin/env python3
"""Package the original stage6/7/8/9 bundle verbatim; retail bytes stay outside Git."""

import argparse
import hashlib
import json
from pathlib import Path
import struct


def run(a):
    ram = a.ram.read_bytes()
    assert len(ram) == 8388608
    destination, sector, count, flags = struct.unpack_from("<4I", ram, 0xE22C + a.stage * 16)
    expected = {
        6: (161322, 1022, "a6b590e96e5f551cd2d15439c86af059261f51b72cf191863c6a298d3f01801e"),
        7: (162344, 1799, "09cbd22ea72ef0ddb2e7e139c9818bc204e3bb356f0bd4b79416b02af99d827f"),
        8: (164143, 1462, "3cd801e58f050cfd32e1dad0c1c11fd944df28a360d1a058ca75466de18e421e"),
        9: (165605, 3841, "36ae1252db500c6f475d9031adf9025db923219434e97cf91fcd792c841b44eb"),
    }[a.stage]
    assert (destination, sector, count, flags) == (0x88610000, expected[0], expected[1], 0)
    with a.disk.open("rb") as stream:
        stream.seek(sector * 512)
        bundle = stream.read(count * 512)
    digest = hashlib.sha256(bundle).hexdigest()
    assert len(bundle) == expected[1] * 512 and digest == expected[2]
    assert struct.unpack_from("<I", bundle)[0] == destination + 16
    root = struct.unpack_from("<18I", bundle, 16)
    word = lambda index: struct.unpack_from("<I", bundle, root[index] - destination)[0]
    assert (word(0), word(3), word(7), word(13), word(16), root[14]) == {
        6: (4, 0, 446, 3, 1, 1),
        7: (4, 0, 455, 3, 8, 0),
        8: (4, 0, 435, 2, 3, 2),
        9: (4, 0, 73, 0, 0, 0),
    }[a.stage]
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_bytes(bundle)
    assert a.output.read_bytes() == bundle
    if a.stage == 7:
        # Retained graphics-bank neighborhood underlying original8860efe0..fa00.
        # Package disk bytes; native source13f90 writes generated palettes/guards.
        with a.disk.open("rb") as stream:
            stream.seek(110000 * 512 + 0x6EFE0)
            palette = stream.read(2592)
        assert (
            len(palette) == 2592
            and hashlib.sha256(palette).hexdigest()
            == "10900c58d1b41c52031664124723f9c269f00b12b0bd5bba695463dded5333e1"
        )
        # Immutable source constants surrounding phase-based palette20. Retain
        # its neighboring words too: general triangles can cross shade zero.
        pulse = ram[0x359E4:0x35BE4]
        assert (
            len(pulse) == 512
            and hashlib.sha256(pulse).hexdigest()
            == "772f3a2665c1767da521b9d7ac885df1e2004e42b0dbf3df95e57a3bf3e712bb"
        )
        a.output.with_name("palette.bin").write_bytes(palette + pulse)
    # 1457c uses two compressed images plus an ordinary RLE overlay group.
    # Preserve the observed source initialization neighborhood before image1:
    # shake offsets read up to five rows above it. Dynamic cross-match carry
    # remains a fidelity dependency; this is the retained stage constructor.
    fall_ram = a.fall_ram.read_bytes() if a.fall_ram else ram
    assert len(fall_ram) == 8388608
    record = struct.unpack_from("<10i", ram, 0x35D40 + root[17] * 40)
    fall_sector, fall_count = record[7:9]
    assert (fall_sector, fall_count) == {
        6: (115358, 224),
        7: (115134, 224),
        8: (179488, 295),
        9: (179783, 168),
    }[a.stage]
    with a.disk.open("rb") as stream:
        stream.seek(fall_sector * 512)
        fall = stream.read(fall_count * 512)
    assert len(fall) == fall_count * 512
    palette, group, image0, image1, end = struct.unpack_from("<5I", fall)
    assert palette == 0x88600020 and group == 0x88600120 and end <= 0x88600000 + len(fall)
    assert (
        struct.unpack_from("<H", fall, group - 0x88600000 + 2)[0]
        == {6: 31, 7: 23, 8: 26, 9: 23}[a.stage]
    )
    guard = fall_ram[0x760000 - 3840 : 0x760000]
    guard_sha = hashlib.sha256(guard).hexdigest()
    assert guard_sha == (
        "b7f72ddf82a1c3b2785505867b3ec778ae9abc9d3f610ebf693c0a59337cfc7d"
        if a.stage == 9
        else "124ce35eea941df7a4d595bd0564d752f27a2caa0c6bec72fa733f19c1fe08db"
    )
    quant = ram[0x41470:0x414F0]
    zigzag = ram[0x338C0:0x33900]
    packed = (
        struct.pack(
            "<8I", 0x4C46494B, 1, 32 + 128 + 64 + 3840 + len(fall), a.stage, 32, 160, 224, 4064
        )
        + quant
        + zigzag
        + guard
        + fall
    )
    a.output.with_name("fall.bin").write_bytes(packed)
    report = dict(
        passed=True,
        stage=a.stage,
        format="Original immutable little-endian bundle; native parser normalizes graph pointers",
        output=str(a.output.resolve()),
        bytes=len(bundle),
        sha256=digest,
        sector=sector,
        sectors=count,
        ram=str(a.ram),
        ram_sha256=hashlib.sha256(ram).hexdigest(),
        disk=str(a.disk),
        generator_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        native_delivery=False,
        fall_sector=fall_sector,
        fall_sectors=fall_count,
        fall_sha256=hashlib.sha256(fall).hexdigest(),
        fall_guard_sha256=guard_sha,
        fall_guard_scope="Retained stage constructor; dynamic cross-match carry remains unaccepted",
    )
    a.output.with_suffix(".json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=int, choices=(6, 7, 8, 9), default=9)
    for name in ("ram", "disk", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument(
        "--fall-ram",
        type=Path,
        help="Retained original stage constructor for the pre-image shake neighborhood",
    )
    run(parser.parse_args())
