"""Pack the 50 original Sky images as indexed textures for the N64."""

import struct

SKY_BASE = 0x88610000
FRAME_TABLE = 0xA000
ROWS = 120
ROW_BYTES = 640
INDEXED_BANDS = (0, 31, 67, ROWS)


def unpack_frames(bank):
    for frame in range(50):
        start = struct.unpack_from("<I", bank, FRAME_TABLE + frame * 4)[0] - SKY_BASE
        assert FRAME_TABLE + 200 <= start < len(bank) - 4
        offset = start + 4
        lower = bytearray()
        while len(lower) < ROWS * ROW_BYTES:
            assert offset + 3 <= len(bank)
            count = min(bank[offset] + 1, (ROWS * ROW_BYTES - len(lower)) // 2)
            lower.extend(bank[offset + 1 : offset + 3] * count)
            offset += 3
        upper = b"".join(
            lower[y : y + ROW_BYTES] for y in range(len(lower) - ROW_BYTES, -1, -ROW_BYTES)
        )
        yield start, offset, upper


def pack_indexed_frames(frames):
    pixels = [struct.unpack(f">{ROWS * ROW_BYTES // 2}H", image) for _, _, image in frames]
    bands = [
        (start * ROW_BYTES // 2, end * ROW_BYTES // 2)
        for start, end in zip(INDEXED_BANDS, INDEXED_BANDS[1:])
    ]
    palettes = []
    indices = []
    for start, end in bands:
        colors = sorted(set().union(*(frame[start:end] for frame in pixels)))
        assert len(colors) <= 256
        palettes.append(colors)
        indices.append({word: i for i, word in enumerate(colors)})

    palette_bgr = b"".join(
        struct.pack(f">{len(colors)}H", *colors).ljust(512, b"\0") for colors in palettes
    )
    palette_rgba = b"".join(
        struct.pack(
            f">{len(colors)}H",
            *(
                ((word & 31) << 11) | ((word & 992) << 1) | ((word >> 9) & 62) | 1
                for word in colors
            ),
        ).ljust(512, b"\0")
        for colors in palettes
    )
    pictures = bytearray()
    for frame in pixels:
        for (start, end), colors, lookup in zip(bands, palettes, indices):
            indexed = bytes(lookup[word] for word in frame[start:end])
            assert tuple(colors[i] for i in indexed) == frame[start:end]
            pictures.extend(indexed)
    data = palette_bgr + palette_rgba + pictures
    return struct.pack(">4s3I", b"KSC8", len(data), *INDEXED_BANDS[1:-1]) + data


def pack_sky_platform(bank):
    """Replace the run-length Sky frames in a stage 9 bank with indexed ones."""
    frames = list(unpack_frames(bank))
    assert all(left[1] == right[0] for left, right in zip(frames, frames[1:]))
    start, end = frames[0][0], frames[-1][1]
    record = pack_indexed_frames(frames)
    assert start % 16 == 0 and len(record) <= end - start
    packed = bytearray(bank)
    packed[start:end] = record.ljust(end - start, b"\0")
    for frame in range(1, len(frames)):
        address = SKY_BASE + start + 16 + 6 * 512 + frame * ROWS * ROW_BYTES // 2
        struct.pack_into("<I", packed, FRAME_TABLE + frame * 4, address)
    return bytes(packed)
