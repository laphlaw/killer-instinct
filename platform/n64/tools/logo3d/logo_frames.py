"""Read attract scene pictures from the predecoded KIVF attract cache.

KIVF v1 is documented in platform/n64/tools/build_movie_cache.py. Each frame
record is a DCA5 header followed by one LZ4 block of BGR555 big-endian pixels.
Scene index 3 is source scene 76, the Nintendo logo (210 pictures).
"""

import struct
from pathlib import Path
import numpy as np

SCENE_NINTENDO = 3


def _varint(data, i):
    value = shift = 0
    while True:
        byte = data[i]
        i += 1
        value |= (byte & 127) << shift
        shift += 7
        if byte < 128:
            return value, i


def _lz4_block(src, size):
    out = bytearray()
    i = 0
    while i < len(src):
        token = src[i]
        i += 1
        literal = token >> 4
        if literal == 15:
            while True:
                b = src[i]
                i += 1
                literal += b
                if b != 255:
                    break
        out += src[i : i + literal]
        i += literal
        if i >= len(src):
            break
        offset = src[i] | src[i + 1] << 8
        i += 2
        match = token & 15
        if match == 15:
            while True:
                b = src[i]
                i += 1
                match += b
                if b != 255:
                    break
        match += 4
        start = len(out) - offset
        for k in range(match):
            out.append(out[start + k])
    if len(out) != size:
        raise ValueError(f"LZ4 produced {len(out)} bytes, expected {size}")
    return bytes(out)


def read_scene(path: Path, scene: int = SCENE_NINTENDO):
    """Return a (frames, 240, 320, 3) uint8 RGB array for one scene index."""
    data = Path(path).read_bytes()
    magic, version, _, scenes, _, width, height, directory = struct.unpack_from(">4s7I", data, 0)
    if magic != b"KIVF" or version != 1:
        raise ValueError("not a KIVF v1 attract cache")
    frame_directory = directory + scenes * 8
    first, count = struct.unpack_from(">II", data, directory + scene * 8)
    out = np.empty((count, height, width, 3), np.uint8)
    for n in range(count):
        offset, length, _ = struct.unpack_from(">III", data, frame_directory + (first + n) * 12)
        record = data[offset : offset + length]
        if record[:4] != b"DCA5":
            raise ValueError("unexpected frame record")
        i = 5
        compressed, i = _varint(record, i)
        raw, i = _varint(record, i)
        _, i = _varint(record, i)
        i += i & 1
        pixels = (
            np.frombuffer(_lz4_block(record[i : i + compressed], raw), ">u2")
            .reshape(height, width)
            .astype(np.uint32)
        )
        out[n] = (
            np.stack([pixels & 31, (pixels >> 5) & 31, (pixels >> 10) & 31], -1) * 255 // 31
        ).astype(np.uint8)
    return out
