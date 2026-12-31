"""Pack lossless arena camera maps into the cartridge and unused ordinary sprite bits."""

from concurrent.futures import ThreadPoolExecutor
import lzma
from pathlib import Path
import struct
import subprocess
import tempfile

import numpy as np

MAP_PAGE = 32768
PIXELS = 76800
MAX_POSE = 32768


def compress(data, *, lc=3, lp=0, pb=2):
    filters = [dict(id=lzma.FILTER_LZMA1, dict_size=1 << 20, lc=lc, lp=lp, pb=pb)]
    packed = lzma.compress(data, format=lzma.FORMAT_RAW, filters=filters)
    assert lzma.decompress(packed, format=lzma.FORMAT_RAW, filters=filters) == data
    return packed


def pack_maps(planes, sets, zstd):
    # Group the low X bytes by the source bank bit and vertical displacement.
    # The decoder knows both from the other planes, so it can consume each
    # group in raster order without storing a permutation or a second map.
    n = sets * 4800
    x = np.frombuffer(planes, dtype=np.uint8, count=n)
    y = np.frombuffer(planes, dtype=np.uint8, count=n, offset=n)
    bank = np.unpackbits(np.frombuffer(planes, dtype=np.uint8, count=n // 8, offset=2 * n + n // 8))
    group = 4 * bank + (y != 0) + (y > 4) + (y > 16)
    counts = np.bincount(group, minlength=8)
    planes = x[np.argsort(group, kind="stable")].tobytes() + planes[n:]
    # A zero dense length in KIS4 marks grouped X followed by all-Zstd pages.
    output = bytearray(struct.pack(">9I", 0, *counts))
    for start in range(0, len(planes), MAP_PAGE):
        page = planes[start : start + MAP_PAGE]
        record = zstd.record(page, (12, 19))
        output.extend(struct.pack(">H", len(record)))
        output.extend(record)
    return bytes(output)


def pack_flat_stage(path, raw, zstd):
    size = len(raw)
    header = struct.unpack_from(">16I", raw)
    assert header[2:6] == (size, 320, 240, 8)
    descriptions = raw[header[9] : header[9] + 16 * header[6]]
    offsets = [at for _, at, words, _ in struct.iter_unpack(">4I", descriptions) if words]
    prefix = header[7] + 8 * PIXELS * 2
    sets = len(offsets)
    ref_end = prefix + sets * 10800
    assert sets and offsets == list(range(prefix, ref_end, 10800)) and ref_end <= size
    weights = 1 << np.arange(17, -1, -1, dtype=np.int32)
    bits = np.unpackbits(np.frombuffer(raw[prefix:ref_end], dtype=np.uint8)).reshape(
        sets, 60, 80, 18
    )
    refs = bits @ weights
    pos = np.arange(80) * 4 + np.arange(60)[:, None] * 1280

    def signed(x):
        return np.where(x & 1, -(x // 2) - 1, x // 2)

    bank, within = divmod(refs, PIXELS)
    dx = (within % 320 - pos % 320 + 160) % 320 - 160
    dy = (within // 320 - pos // 320 + 120) % 240 - 120
    xx = np.where(dx < 0, -2 * dx - 1, dx * 2)
    yy = np.where(dy < 0, -2 * dy - 1, dy * 2)
    parts = [
        xx.astype(np.uint8).tobytes(),
        yy.astype(np.uint8).tobytes(),
        np.packbits(xx >> 8).tobytes(),
        np.packbits(bank & 1).tobytes(),
        np.packbits((bank >> 1) & 1).tobytes(),
    ]
    x = signed(
        np.frombuffer(parts[0], dtype=np.uint8).astype(int)
        + 256 * np.unpackbits(np.frombuffer(parts[2], dtype=np.uint8)).astype(int)
    )
    y = signed(np.frombuffer(parts[1], dtype=np.uint8).astype(int))
    b = np.unpackbits(np.frombuffer(parts[3], dtype=np.uint8)).astype(int) + 2 * np.unpackbits(
        np.frombuffer(parts[4], dtype=np.uint8)
    ).astype(int)
    restored = (
        b.reshape(refs.shape) * PIXELS
        + (pos // 320 + y.reshape(refs.shape)) % 240 * 320
        + (pos % 320 + x.reshape(refs.shape)) % 320
    )
    assert np.array_equal(restored, refs)
    used = np.zeros(8 * PIXELS, dtype=bool)
    frame = 0
    for key, ref, words, _ in struct.iter_unpack(">4I", descriptions):
        if not ref:
            assert not words
            used[key * PIXELS : (key + 1) * PIXELS + 1] = True
            continue
        indices = key * PIXELS + refs[frame].ravel()
        assert indices.min() >= 0 and indices.max() + 963 < len(used)
        for row in range(4):
            for col in range(5):
                used[np.minimum(indices + row * 320 + col, len(used) - 1)] = True
        frame += 1
    assert frame == sets
    keys = np.frombuffer(raw[header[7] : prefix], dtype=">u2").copy()
    keys[~used] = 1
    assert np.array_equal(keys[used], np.frombuffer(raw[header[7] : prefix], dtype=">u2")[used])
    motion = raw[ref_end:]
    return (
        path,
        size,
        prefix,
        sets,
        compress(raw[: header[7]] + keys.tobytes(), lc=0, lp=1, pb=1),
        pack_maps(b"".join(parts), sets, zstd),
        compress(motion),
    )


def body_poses(bank, groups):
    spans = {
        (e["offset"], e["bytes"])
        for row in groups["groups"]
        for e in row
        if e["body_rle"] and not e["additive_rle"] and e["bytes"]
    }
    for start, length in sorted(spans):
        count = bank[start + 2]
        points = sorted(set(struct.unpack_from(f"<{count}I", bank, start + 8)) | {length})
        for a, b in zip(points, points[1:]):
            if b - a <= MAX_POSE:
                yield start + a, b - a


def pixel_bits(pose):
    rows = int.from_bytes(pose[6:8], "little")
    i = 8
    positions, shifts = [], []
    for _ in range(rows):
        end = i + pose[i]
        i += 1
        while i < end:
            count = pose[i + 2]
            assert not (pose[i] & 0xC0)
            positions.extend((i, i))
            shifts.extend((7, 6))
            i += 3
            positions.extend(range(i, i + count))
            shifts.extend([0] * count)
            i += count
        assert i == end
    return np.array(positions, dtype=np.int32), np.array(shifts, dtype=np.uint8)


def store_camera_maps(stages, body, groups):
    """Write each flat cache and embed its map prefix in disjoint ordinary body poses."""
    poses = iter(body_poses(body, groups))
    # Share the load across arenas, keeping the stream directory ordered by ROM position.
    per_stage = 295000
    for path, size, prefix, sets, keys, maps, motion in stages:
        wanted = min(per_stage, len(maps))
        entries = []
        at = 0
        while at < wanted:
            entry = next(poses, None)
            if entry is None:
                break
            offset, length = entry
            pose = np.frombuffer(body, dtype=np.uint8, count=length, offset=offset)
            positions, shifts = pixel_bits(bytes(pose))
            amount = min(wanted - at, len(positions) // 8)
            if not amount:
                continue
            pos, bits = positions[: amount * 8], shifts[: amount * 8]
            assert not ((pose[pos] >> bits) & 1).any()
            source = np.unpackbits(np.frombuffer(maps[at : at + amount], dtype=np.uint8))
            original = pose.copy()
            np.bitwise_or.at(pose, pos, source << bits)
            assert np.array_equal((pose[pos] >> bits) & 1, source)
            restored = pose.copy()
            np.bitwise_and.at(restored, pos, ~(np.uint8(1) << bits))
            assert np.array_equal(restored, original)
            entries.append((offset, length))
            at += amount
        header = struct.pack(
            ">4s9I",
            b"KIS4",
            size,
            prefix,
            sets,
            len(keys),
            len(maps),
            len(motion),
            at,
            len(entries),
            max((e[1] for e in entries), default=0),
        )
        raw = header + b"".join(struct.pack(">2I", *e) for e in entries) + maps[at:] + keys + motion
        path.write_bytes(raw)
        print(
            f"{path.parent.name}: {len(raw):,} bytes, {at:,} map bytes in ordinary sprite storage",
            flush=True,
        )


def prepare_stage_caches(filesystem, mkasset, zstd):
    """Unwrap each source cache once. Flat stages share their maps with the body bank."""

    def pack(path):
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(
                [mkasset, "-c", "0", "-o", work, path.as_posix()],
                check=True,
                stdout=subprocess.DEVNULL,
            )
            raw = (Path(work) / path.name).read_bytes()
        if raw.startswith(b"KIGC"):
            return pack_flat_stage(path, raw, zstd)
        packed = struct.pack(">4sI", b"KIL1", len(raw)) + compress(raw)
        if len(packed) < path.stat().st_size:
            path.write_bytes(packed)
        return None

    with ThreadPoolExecutor(4) as pool:
        stages = [
            stage
            for stage in pool.map(pack, sorted(filesystem.glob("*/cache.bin")))
            if stage is not None
        ]
    assert len(stages) == 11
    return stages
