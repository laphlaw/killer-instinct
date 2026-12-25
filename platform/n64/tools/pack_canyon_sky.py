"""Repack the original Canyon sky into CI8 regions and indexed runs."""

from functools import lru_cache
import struct

WIDTH = 320
HEIGHT = 80
FRAMES = 100
INDEXED_ROWS = 50
GROUP_FRAMES = 20
REGION_STEP = 40
BASE_ADDRESS = 0x88600000
BUNDLE_OFFSET = 336
STAGE_BANK_BYTES = 2344064
OBJECT_CACHE_BYTES = 130560


def unpack_sky(raw):
    assert len(raw) == BUNDLE_OFFSET + 4020 * 512
    assert struct.unpack_from("<4s5I", raw) == (b"KILS", 1, len(raw), 5, 0, BUNDLE_OFFSET)
    fields = struct.unpack_from("<16h", raw, 68)
    assert fields[7:11] == (8, HEIGHT, FRAMES, 2) and fields[13:16] == (1, 0, 0)
    table = struct.unpack_from(f"<{FRAMES}I", raw, BUNDLE_OFFSET + 64)
    offsets = [address - BASE_ADDRESS + BUNDLE_OFFSET for address in table]
    frames = []
    for i, offset in enumerate(offsets):
        assert BUNDLE_OFFSET + 64 + 4 * FRAMES <= offset <= len(raw) - 4
        assert struct.unpack_from("<HH", raw, offset) == (WIDTH, HEIGHT)
        cursor = offset + 4
        pixels = []
        while len(pixels) < WIDTH * HEIGHT:
            run, hi, lo = raw[cursor : cursor + 3]
            count = min(run + 1, WIDTH * HEIGHT - len(pixels))
            pixels.extend([hi << 8 | lo] * count)
            cursor += 3
        if i + 1 < FRAMES:
            assert cursor == offsets[i + 1]
        frames.append(pixels)
    assert len(raw) - cursor < 512
    return offsets[0], frames, raw[cursor:]


def indexed_regions(frames, indexed_rows=INDEXED_ROWS):
    """Partition one group into rectangles with at most 256 shared colors."""
    colors = sorted(set().union(*(frame[: WIDTH * indexed_rows] for frame in frames)))
    bits = {color: 1 << index for index, color in enumerate(colors)}
    columns = WIDTH // REGION_STEP
    cells = [[0] * columns for _ in range(indexed_rows)]
    for frame in frames:
        for y, row in enumerate(cells):
            for x, mask in enumerate(row):
                start = y * WIDTH + x * REGION_STEP
                for color in set(frame[start : start + REGION_STEP]):
                    mask |= bits[color]
                row[x] = mask

    @lru_cache(None)
    def rectangle(x0, x1, y0, y1):
        if y1 - y0 > 1:
            return rectangle(x0, x1, y0, y1 - 1) | rectangle(x0, x1, y1 - 1, y1)
        mask = 0
        for cell in cells[y0][x0:x1]:
            mask |= cell
        return mask

    @lru_cache(None)
    def partition(x0, x1, y0, y1):
        mask = rectangle(x0, x1, y0, y1)
        width = (x1 - x0) * REGION_STEP
        rows = y1 - y0
        rows_per_tile = 2048 // width
        if mask.bit_count() <= 256:
            return 1 + 2 * ((rows + rows_per_tile - 1) // rows_per_tile), [
                (x0 * REGION_STEP, y0, width, rows, mask)
            ]
        splits = [(partition(x0, x, y0, y1), partition(x, x1, y0, y1)) for x in range(x0 + 1, x1)]
        splits.extend(
            (partition(x0, x1, y0, y), partition(x0, x1, y, y1)) for y in range(y0 + 1, y1)
        )
        left, right = min(
            splits, key=lambda pair: (pair[0][0] + pair[1][0], len(pair[0][1]) + len(pair[1][1]))
        )
        return left[0] + right[0], left[1] + right[1]

    _, regions = partition(0, columns, 0, indexed_rows)
    result = [
        (x, y, width, rows, [color for index, color in enumerate(colors) if mask >> index & 1])
        for x, y, width, rows, mask in regions
    ]
    # Clear the caches now because the recursive closures retain one another.
    partition.cache_clear()
    rectangle.cache_clear()
    return result


def indexed_tail(frame, lookup, palette):
    pixels = frame[WIDTH * INDEXED_ROWS :]
    packet = bytearray()
    start = 0
    while start < len(pixels):
        word = pixels[start]
        end = start + 1
        while end < min(start + 256, len(pixels)) and pixels[end] == word:
            end += 1
        packet.extend((end - start - 1, lookup[word]))
        start = end
    assert [
        palette[packet[i + 1]] for i in range(0, len(packet), 2) for _ in range(packet[i] + 1)
    ] == pixels
    return packet


def pack_canyon(raw):
    original_start, frames, sector_tail = unpack_sky(raw)
    start = (original_start + 15) & ~15
    groups = [indexed_regions(frames[i : i + GROUP_FRAMES]) for i in range(0, FRAMES, GROUP_FRAMES)]
    tail_colors = sorted(set().union(*(frame[WIDTH * INDEXED_ROWS :] for frame in frames)))
    assert len(tail_colors) <= 256
    tail_lookup = {word: index for index, word in enumerate(tail_colors)}

    group_dir = 32
    region_dir = group_dir + len(groups) * 8
    tail_dir = region_dir + sum(len(group) * 16 for group in groups)
    palette_start = (tail_dir + (FRAMES + 1) * 4 + 15) & ~15
    palettes = bytearray(struct.pack(f">{len(tail_colors)}H", *tail_colors).ljust(512, b"\0"))
    pictures = [bytearray() for _ in frames]
    records = bytearray()
    group_offsets = []
    for group_index, group in enumerate(groups):
        group_offsets.append((region_dir + len(records), len(group)))
        image_offset = 0
        for x, y, width, rows, colors in group:
            records.extend(
                struct.pack(">4H2I", x, y, width, rows, palette_start + len(palettes), image_offset)
            )
            palettes.extend(struct.pack(f">{len(colors)}H", *colors).ljust(512, b"\0"))
            lookup = {word: index for index, word in enumerate(colors)}
            first = group_index * GROUP_FRAMES
            for frame_index in range(first, first + GROUP_FRAMES):
                words = [
                    pixel
                    for row in range(y, y + rows)
                    for pixel in frames[frame_index][row * WIDTH + x : row * WIDTH + x + width]
                ]
                indices = bytes(lookup[word] for word in words)
                assert all(
                    colors[index] == word for index, word in zip(indices, words, strict=True)
                )
                pictures[frame_index].extend(indices)
            image_offset += width * rows
        assert image_offset == WIDTH * INDEXED_ROWS
    image_start = palette_start + len(palettes)
    tails = [indexed_tail(frame, tail_lookup, tail_colors) for frame in frames]
    tail_offsets = [image_start + FRAMES * WIDTH * INDEXED_ROWS]
    for tail in tails:
        tail_offsets.append(tail_offsets[-1] + len(tail))

    header = struct.pack(
        ">4s7I",
        b"KCX9",
        tail_offsets[-1],
        INDEXED_ROWS,
        len(groups),
        palette_start,
        tail_dir,
        image_start,
        group_dir,
    )
    dirs = b"".join(struct.pack(">2I", *group) for group in group_offsets) + records
    dirs += struct.pack(f">{len(tail_offsets)}I", *tail_offsets)
    data = (header + dirs).ljust(palette_start, b"\0") + palettes + b"".join(pictures + tails)
    assert len(data) == tail_offsets[-1]
    prefix = bytearray(raw[:start])
    struct.pack_into("<I", prefix, BUNDLE_OFFSET + 64, BASE_ADDRESS + start - BUNDLE_OFFSET)
    packed = prefix + data + sector_tail
    assert ((len(packed) + 15) & ~15) + OBJECT_CACHE_BYTES <= STAGE_BANK_BYTES
    return packed
