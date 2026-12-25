#!/usr/bin/env python3
"""Build a RAM-resident supported flat stage from the user's extracted KI arcade disk.

Only this conversion code belongs in source control. The input disk and output
cache contain retail game assets and stay in the user's private/ignored paths.
It writes a KIGC version 1 cache: a header of sixteen big-endian words (see
build()), one descriptor per frame, the eight key images, their half colors,
the reference words of compressed frames and the motion maps.
build_stage_cache.py removes the half colors to give the version 2 cache that
platform/n64/src/arenas/flat/flat_stage.c and platform/desktop/game/stage.c read.
"""

import argparse
from array import array
import hashlib
from pathlib import Path
import struct
import sys

MAGIC = 0x4B494743  # KIGC
VERSION = 1
WIDTH, HEIGHT, KEY_COUNT, FRAME_COUNT = 320, 240, 8, 100
PIXELS = WIDTH * HEIGHT
BLOCK_COUNT, REF_WORDS, MOTION_BYTES = 4800, 2700, 1200
BUNDLE_OFFSET, BUNDLE_BYTES = 0x2405A * 512, 0x11EF * 512
BUNDLE_SHA256 = "8e1ad853af7ed3999e801cc9648bfb2ee160aac71f89c3d393b29ddc2d77a032"
STAGES = {
    "glacius": (BUNDLE_OFFSET, BUNDLE_BYTES, BUNDLE_SHA256),
    # Original loader row 0x8800e22c + 1*16; stage name mapping remains open.
    "castle": (
        0x22E6B * 512,
        0x11EF * 512,
        "1a4398642b5b9c259f75c699395c08176a6c244efa64dd7a10208295dc852afb",
    ),
    # Original loader row0; descriptive artwork label, not character mapping.
    "gym": (
        0x1D4C0 * 512,
        0x11EF * 512,
        "97bd8c650b6e534b098231c1a80522160a79c166070087036de33db95bdfccf0",
    ),
    # Original loader row10; descriptive artwork label, not character mapping.
    "temple": (
        0x1E6AF * 512,
        0x11EF * 512,
        "6c89607830ce6d7c0d301f82e197e6893f282d9cf9e4d9085fe780be29566214",
    ),
    # Original loader row11; descriptive artwork label.
    "statue": (
        0x1F89E * 512,
        0x11EF * 512,
        "bf136cd46f3fe3252c960dfa0072cccc6b60362562ce7e82ab942b9527b2ed20",
    ),
    # Original loader row12; descriptive artwork label.
    "factory": (
        0x20A8D * 512,
        0x11EF * 512,
        "934326bdcb31a50b68cd3e5326b2decc4626904a040860b09a77305c0d5f674e",
    ),
    # Original loader row14; descriptive artwork label.
    "lava": (
        0x21C7C * 512,
        0x11EF * 512,
        "5b57d9bda7ac6ca684013f862512323db79229f9a1f102ace792d05f3cf75802",
    ),
    # Original loader row15; descriptive artwork label.
    "catwalk": (
        0x25249 * 512,
        0x11EF * 512,
        "16251e81e0b7051b7487620a138c20b391498ad44d49d1d5641a5350da12ccee",
    ),
    # Original loader row4; descriptive artwork label.
    "ruins": (
        0x1C37E * 512,
        4418 * 512,
        "f6872d1c8b925fcb10b3d46967e7fcafd8e13edd8fcd168f4b5e8429796bc129",
    ),
    # Original loader row13; descriptive artwork label.
    "skull": (
        0x2B226 * 512,
        4591 * 512,
        "a6b5db01ee12d086f71c29d572d15712f5c22a51bf30fda1c24243efebd33396",
    ),
    # Original loader row2; 100 valid descriptors, source input800 unresolved.
    "street": (
        0x26438 * 512,
        4594 * 512,
        "7253d35271f3b77a053506402134b35fecafda9ea4efdfbd9d487f0b0974a2c0",
    ),
}
# Source-validated descriptor count is independent of BE metadata motion count.
LAYOUTS = {"ruins": (91, 89, 85), "skull": (20, 20, 16), "street": (100, 100, 92)}
HEADER_BYTES, DESCRIPTOR_BYTES = 64, 16


def rgba5551(value: int) -> int:
    return ((value & 31) << 11) | ((value & 0x3E0) << 1) | ((value >> 9) & 0x3E) | 1


def source_bundle(path: Path, stage: str = "glacius") -> tuple[bytes, list[int]]:
    offset, size, identity = STAGES[stage]
    with path.open("rb") as disk:
        disk.seek(offset)
        bundle = disk.read(size)
    if len(bundle) != size or hashlib.sha256(bundle).hexdigest() != identity:
        raise ValueError(f"Expected the original KI {stage} stage bundle in this disk image")
    pointers = [i * 4 + struct.unpack_from("<I", bundle, i * 4)[0] for i in range(122)]
    return bundle, pointers


def big_endian_bytes(values: array) -> bytes:
    if sys.byteorder == "little":
        values.byteswap()
    return values.tobytes()


def build(raw_path: Path, output_path: Path, verify: bool = False, stage: str = "glacius") -> None:
    bundle, pointers = source_bundle(raw_path, stage)
    frame_count, motion_count, expected_compressed = LAYOUTS.get(stage, (100, 99, 92))
    source = array("H", bundle[pointers[0] : pointers[0] + KEY_COUNT * PIXELS * 2])
    if sys.byteorder != "little":
        source.byteswap()
    output = bytearray(HEADER_BYTES + frame_count * DESCRIPTOR_BYTES)
    raw_offset = len(output)
    output.extend(big_endian_bytes(array("H", (rgba5551(p) for p in source))))
    # The VR4300 has a direct-mapped 8 KiB data cache. Eight raw images occupy
    # an exact multiple of 8 KiB; padding avoids color/half-color cache aliases.
    output.extend(bytes(64))
    half_offset = len(output)
    # Keep adjacency across the entire key bank: a block can read both its
    # selected key and the following key. Coarse-frame block edges are repaired
    # by the runtime because their next pixel can use a different reference.
    half = array("H")
    for i, left in enumerate(source):
        right = source[min(i + 1, len(source) - 1)]
        average = (((left + 0x421) & 0x7BDE) + (right & 0x7BDE)) >> 1
        half.append(rgba5551(average))
    output.extend(big_endian_bytes(half))
    compressed_frames = 0
    for index in range(frame_count):
        at = pointers[index + 2]
        flag, key = struct.unpack_from("<hh", bundle, at)
        if not 0 <= key < KEY_COUNT or flag not in (-1, 0):
            raise ValueError(f"Invalid flat-stage frame descriptor {index}")
        refs_offset, words = 0, 0
        if flag == 0:
            refs_offset, words = len(output), REF_WORDS
            # Original words are little-endian, but their bits are consumed
            # MSB first. Converting only word byte order avoids runtime swaps.
            refs = struct.unpack_from(f"<{REF_WORDS}I", bundle, at + 4)
            output.extend(struct.pack(f">{REF_WORDS}I", *refs))
            compressed_frames += 1
        struct.pack_into(
            ">4I", output, HEADER_BYTES + index * DESCRIPTOR_BYTES, key, refs_offset, words, 0
        )
    motion_offset = len(output)
    metadata = pointers[1]
    if struct.unpack_from(">I", bundle, metadata + 8)[0] != motion_count:
        raise ValueError(f"Expected {motion_count} original {stage} motion maps")
    for offset in struct.unpack_from(f">{motion_count}I", bundle, metadata + 12):
        assert metadata + offset + MOTION_BYTES <= pointers[0]
        output.extend(bundle[metadata + offset : metadata + offset + MOTION_BYTES])
    struct.pack_into(
        ">16I",
        output,
        0,
        MAGIC,
        VERSION,
        len(output),
        WIDTH,
        HEIGHT,
        KEY_COUNT,
        frame_count,
        raw_offset,
        half_offset,
        HEADER_BYTES,
        motion_offset,
        motion_count,
        MOTION_BYTES,
        REF_WORDS,
        PIXELS,
        0,
    )
    assert compressed_frames == expected_compressed
    expected_size = (
        HEADER_BYTES
        + frame_count * DESCRIPTOR_BYTES
        + 2 * KEY_COUNT * PIXELS * 2
        + 64
        + expected_compressed * REF_WORDS * 4
        + motion_count * MOTION_BYTES
    )
    assert len(output) == expected_size
    if stage not in LAYOUTS:
        assert compressed_frames == 92 and len(output) == 3_571_728
    assert all(offset % 16 == 0 for offset in (raw_offset, half_offset, motion_offset))
    if verify:
        verify_cache(bundle, pointers, output)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_bytes(output)
    print(
        f"{stage} cache: {len(output):,} bytes; 8 keys, {compressed_frames} compressed + {frame_count - compressed_frames} raw views, {motion_count} motion maps"
    )
    print(
        f"Offsets: raw={raw_offset}, half={half_offset}, descriptors={HEADER_BYTES}, motion={motion_offset}"
    )
    print(f"SHA256: {hashlib.sha256(output).hexdigest()}")
    print(f"Wrote {output_path}")


def verify_cache(bundle: bytes, pointers: list[int], cache: bytes) -> None:
    """Compare all coarse frames and motion views with the source-format oracle.

    NumPy is only needed for this exhaustive offline check, not normal builds.
    Fractional out-of-image reads retain the preview/runtime clamp convention;
    this check does not claim to reproduce KI's separate right-edge repair.
    """
    import numpy as np

    header = struct.unpack_from(">16I", cache)
    frame_count, motion_count = header[6], header[11]
    assert 0 < motion_count <= frame_count <= 120
    raw = np.frombuffer(cache, dtype=">u2", count=KEY_COUNT * PIXELS, offset=header[7])
    halves = np.frombuffer(cache, dtype=">u2", count=KEY_COUNT * PIXELS, offset=header[8])
    original = np.frombuffer(bundle, dtype="<u2", count=KEY_COUNT * PIXELS, offset=pointers[0])
    row_col = np.arange(4)[:, None] * WIDTH + np.arange(4)

    def rgba(p):
        p = p.astype("uint32")
        return (((p & 31) << 11) | ((p & 0x3E0) << 1) | ((p >> 9) & 0x3E) | 1).astype("uint16")

    def bgr(p):
        p = p.astype("uint32")
        return ((p >> 11) & 31) | ((p >> 1) & 0x3E0) | ((p & 0x3E) << 9)

    def raster(bank, base, refs):
        pixels = bank[base + refs[:, None, None] + row_col]
        return pixels.reshape(60, 80, 4, 4).transpose(0, 2, 1, 3).reshape(HEIGHT, WIDTH).copy()

    def cache_refs(offset):
        # Mirror the portable runtime's word/bit cursor, independently from
        # the source oracle's unpackbits implementation below.
        words = struct.unpack_from(f">{REF_WORDS}I", cache, offset)
        refs, cursor, bit = [], 0, 0
        for _ in range(BLOCK_COUNT):
            value = (words[cursor] << bit & 0xFFFFFFFF) >> 14
            if bit >= 15:
                value |= words[cursor + 1] >> (46 - bit)
            refs.append(value)
            bit += 18
            if bit >= 32:
                bit &= 31
                cursor += 1
        return np.asarray(refs, dtype="int64")

    flat_indices = np.arange(PIXELS).reshape(HEIGHT, WIDTH)
    checked = 0
    for index in range(frame_count):
        key, refs_offset, _, _ = struct.unpack_from(
            ">4I", cache, HEADER_BYTES + index * DESCRIPTOR_BYTES
        )
        at = pointers[index + 2]
        flag, original_key = struct.unpack_from("<hh", bundle, at)
        assert key == original_key
        base = key * PIXELS
        if refs_offset:
            words = np.frombuffer(bundle, dtype="<u4", count=REF_WORDS, offset=at + 4)
            bits = np.unpackbits(words.astype(">u4").view("uint8")).reshape(BLOCK_COUNT, 18)
            expected_refs = (bits * (1 << np.arange(17, -1, -1))).sum(axis=1).astype("int64")
            refs = cache_refs(refs_offset)
            assert np.array_equal(refs, expected_refs), f"Reference bits differ in frame {index}"
            expected = raster(original, base, expected_refs)
            coarse = raster(raw, base, refs)
            half = raster(halves, base, refs)
        else:
            assert flag < 0
            expected = original[base : base + PIXELS].reshape(HEIGHT, WIDTH)
            coarse = raw[base : base + PIXELS].reshape(HEIGHT, WIDTH).copy()
            half = halves[base : base + PIXELS].reshape(HEIGHT, WIDTH).copy()
        assert np.array_equal(coarse, rgba(expected)), f"Coarse pixels differ in frame {index}"
        # Every fourth pixel ends a reconstructed block. Its neighbor must be
        # read from the completed coarse image, including across screen rows.
        boundary = np.arange(3, PIXELS, 4)
        left = bgr(coarse.ravel()[boundary])
        right = bgr(coarse.ravel()[np.minimum(boundary + 1, PIXELS - 1)])
        half.ravel()[boundary] = rgba((((left + 0x421) & 0x7BDE) + (right & 0x7BDE)) >> 1)
        checked += 1
        if index >= motion_count:
            continue
        metadata = pointers[1]
        map_offset = struct.unpack_from(">I", bundle, metadata + 12 + index * 4)[0]
        original_map = np.frombuffer(
            bundle, dtype="int8", count=MOTION_BYTES, offset=metadata + map_offset
        ).reshape(30, 40)
        motion = np.frombuffer(
            cache, dtype="int8", count=MOTION_BYTES, offset=header[10] + index * MOTION_BYTES
        ).reshape(30, 40)
        assert np.array_equal(original_map, motion)
        for fraction in range(1, 8):
            offsets = np.repeat(
                np.repeat((original_map.astype("int32") * fraction) >> 3, 8, 0), 8, 1
            )
            source_index = flat_indices + (offsets >> 1)
            a = expected.ravel()[np.clip(source_index, 0, PIXELS - 1)].astype("uint32")
            b = expected.ravel()[np.clip(source_index + (offsets & 1), 0, PIXELS - 1)].astype(
                "uint32"
            )
            reference = rgba(np.where(offsets & 1, (((a + 0x421) & 0x7BDE) + (b & 0x7BDE)) >> 1, a))
            actual = np.where(
                offsets & 1,
                half.ravel()[np.clip(source_index, 0, PIXELS - 1)],
                coarse.ravel()[np.clip(source_index, 0, PIXELS - 1)],
            )
            # A negative index is clamped independently for both source pixels.
            first = int(expected.ravel()[0])
            actual[(source_index < 0) & ((offsets & 1) != 0)] = rgba5551(
                (((first + 0x421) & 0x7BDE) + (first & 0x7BDE)) >> 1
            )
            assert np.array_equal(actual, reference), (
                f"Fractional pixels differ at view {index * 8 + fraction}"
            )
            checked += 1
    assert checked == frame_count + motion_count * 7
    print(
        f"Verified all {frame_count} coarse and {motion_count * 7} fractional views against the source-format oracle (clamped borders)"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--verify",
        action="store_true",
        help="Compare every retained coarse/motion view (requires NumPy)",
    )
    parser.add_argument("--stage", choices=STAGES, default="glacius")
    parser.add_argument("input", type=Path, help="Private kinst.raw extracted by chdman")
    parser.add_argument(
        "output", type=Path, help="KIGC version 1 cache, such as build/generated/glacius-v1.bin"
    )
    args = parser.parse_args()
    build(args.input, args.output, args.verify, args.stage)
