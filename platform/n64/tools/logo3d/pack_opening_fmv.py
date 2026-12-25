#!/usr/bin/env python3
"""Pack the attract ROM's opening: scene 83 at the original arcade quality.

Takes the first 72 pictures (the opening fades out on picture 70) from the
predecoded attract cache: lossless 15-bit colour, each an LZ4 block, copied
byte for byte. The output is private, like the cache, and never committed.

  'KOP1', u32 count, then count x (u32 offset, u32 compressed bytes), all
  big-endian; each block is 8-byte aligned and followed by 8 zero bytes, the
  decoder's read guard.
"""

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from logo_frames import _lz4_block, _varint, read_scene  # noqa: E402

SCENE, PICTURES, FRAME_BYTES = 4, 72, 320 * 240 * 2


def main():
    p = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    p.add_argument("frames", type=Path)
    p.add_argument("output", type=Path)
    a = p.parse_args()
    data = a.frames.read_bytes()
    magic, version, _, scenes, _, width, height, directory = struct.unpack_from(">4s7I", data, 0)
    assert magic == b"KIVF" and version == 1 and (width, height) == (320, 240)
    frames = directory + scenes * 8
    first, count = struct.unpack_from(">II", data, directory + SCENE * 8)
    assert count >= PICTURES
    blocks = []
    for n in range(PICTURES):
        offset, length, _ = struct.unpack_from(">III", data, frames + (first + n) * 12)
        record = data[offset : offset + length]
        assert record[:4] == b"DCA5" and record[4] & 15 == 4
        i = 5
        compressed, i = _varint(record, i)
        raw, i = _varint(record, i)
        _, i = _varint(record, i)
        i += i & 1
        assert raw == FRAME_BYTES and i + compressed == length
        blocks.append(record[i : i + compressed])
    assert _lz4_block(blocks[0], FRAME_BYTES)
    at = (8 + PICTURES * 8 + 7) & ~7
    table, body = [], bytearray()
    for block in blocks:
        table.append((at + len(body), len(block)))
        body += block + bytes(8)
        body += bytes(-len(body) & 7)
    head = b"KOP1" + struct.pack(">I", PICTURES) + b"".join(struct.pack(">II", *t) for t in table)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_bytes(head + bytes(at - len(head)) + body)
    print(
        f"{a.output}: {PICTURES} pictures, {at + len(body)} bytes, largest block {max(map(len, blocks))}"
    )


if __name__ == "__main__":
    main()
