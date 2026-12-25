#!/usr/bin/env python3
"""Losslessly remove the unused half-key bank from the verified KIGC v1 cache.

This consumes the already extracted cache, not the original disk. The original
RSP computes half colors after assembling blocks and never uses this bank.
All retained payload bytes and every descriptor are verified after conversion.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct


def compact(source: bytes) -> bytes:
    h = list(struct.unpack_from(">16I", source))
    assert h[:3] == [0x4B494743, 1, len(source)]
    assert h[3:6] == [320, 240, 8]
    assert 0 < h[11] <= h[6] <= 120
    assert h[9] == 64 and h[9] + h[6] * 16 <= h[7]
    assert h[10] + h[11] * 1200 == len(source)
    start = h[7] + 8 * 320 * 240 * 2
    end = h[8] + 8 * 320 * 240 * 2
    delta = end - start
    out = bytearray(source[:start] + source[end:])
    h[1], h[2], h[8], h[10] = 2, len(out), 0, h[10] - delta
    struct.pack_into(">16I", out, 0, *h)
    for i in range(h[6]):
        pos = h[9] + 16 * i
        key, off, count, reserved = struct.unpack_from(">4I", source, pos)
        if off:
            assert off >= end and count == 2700
            struct.pack_into(">I", out, pos + 4, off - delta)
            assert source[off : off + count * 4] == out[off - delta : off - delta + count * 4]
        assert struct.unpack_from(">I", out, pos)[0] == key
    assert out[h[7] : start] == source[h[7] : start]
    assert out[h[10] :] == source[h[10] + delta :]
    return bytes(out)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path)
    p.add_argument("output", type=Path)
    a = p.parse_args()
    source = a.source.read_bytes()
    out = compact(source)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_bytes(out)
    print(
        json.dumps(
            dict(
                source=str(a.source.resolve()),
                output=str(a.output.resolve()),
                source_sha256=hashlib.sha256(source).hexdigest(),
                sha256=hashlib.sha256(out).hexdigest(),
                source_bytes=len(source),
                bytes=len(out),
                saved_bytes=len(source) - len(out),
                validation="All retained raw keys, descriptors, reference payloads and motion maps exact",
                descriptors=struct.unpack_from(">I", out, 24)[0],
                motion_maps=struct.unpack_from(">I", out, 44)[0],
            ),
            indent=2,
        )
    )
