"""Replace Coliseum's lossless sky runs with draw-ready CI8 images."""

import struct

from pack_canyon_sky import BASE_ADDRESS, BUNDLE_OFFSET, WIDTH, indexed_regions

HEIGHT = 60
FRAMES = 40
GROUP_FRAMES = 8
SKY_TABLE = BUNDLE_OFFSET + 64


def unpack_sky(bank):
    assert len(bank) == BUNDLE_OFFSET + 3212 * 512
    assert struct.unpack_from("<4s5I", bank) == (b"KILS", 1, len(bank), 20, 1, BUNDLE_OFFSET)
    offsets = [
        address - BASE_ADDRESS + BUNDLE_OFFSET
        for address in struct.unpack_from(f"<{FRAMES}I", bank, SKY_TABLE)
    ]
    images = []
    for start, limit in zip(offsets, offsets[1:] + [len(bank)]):
        assert struct.unpack_from("<HH", bank, start) == (WIDTH, HEIGHT)
        offset = start + 4
        pixels = []
        while len(pixels) < WIDTH * HEIGHT:
            assert offset + 3 <= limit
            run, high, low = bank[offset : offset + 3]
            count = min(run + 1, WIDTH * HEIGHT - len(pixels))
            color = (high << 8) | low
            assert color < 0x8000
            pixels.extend([color] * count)
            offset += 3
        images.append(pixels)
    return offsets[0], images


def rgba(word):
    return ((word & 31) << 11) | ((word & 992) << 1) | ((word >> 9) & 62) | 1


def pack_coliseum(bank):
    start, frames = unpack_sky(bank)
    groups = [
        indexed_regions(frames[i : i + GROUP_FRAMES], HEIGHT)
        for i in range(0, FRAMES, GROUP_FRAMES)
    ]
    group_dir = 32
    region_dir = group_dir + 8 * len(groups)
    palette_start = (region_dir + 16 * sum(map(len, groups)) + 15) & ~15
    records, palettes, directory = bytearray(), bytearray(), bytearray()
    images = [bytearray() for _ in frames]
    for first, regions in enumerate(groups):
        directory.extend(struct.pack(">2I", region_dir + len(records), len(regions)))
        image_offset = 0
        for x, y, width, rows, colors in regions:
            records.extend(
                struct.pack(">4H2I", x, y, width, rows, palette_start + len(palettes), image_offset)
            )
            palettes.extend(
                struct.pack(f">{len(colors)}H", *(rgba(word) for word in colors)).ljust(512, b"\0")
            )
            lookup = {word: index for index, word in enumerate(colors)}
            for f in range(first * GROUP_FRAMES, (first + 1) * GROUP_FRAMES):
                words = [
                    pixel
                    for row in range(y, y + rows)
                    for pixel in frames[f][row * WIDTH + x : row * WIDTH + x + width]
                ]
                indices = bytes(lookup[word] for word in words)
                assert all(
                    colors[index] == word for index, word in zip(indices, words, strict=True)
                )
                images[f].extend(indices)
            image_offset += width * rows
        assert image_offset == WIDTH * HEIGHT
    # Four texels stretch to the twelve right-edge pixels. A fifth row at the
    # start of each phase stores the few pixels that spill into the prior row.
    edges = bytearray()
    for frame in frames:
        for phase in range(4):
            shift = phase * 2
            spill = ([1] * (8 - shift)) + [rgba(word) for word in frame[:shift]]
            edges.extend(struct.pack(">8H", *spill))
            for y in range(HEIGHT):
                begin = y * WIDTH + 308 + shift
                edges.extend(struct.pack(">4H", *(rgba(word) for word in frame[begin : begin + 4])))
    image_start = palette_start + len(palettes)
    edge_start = image_start + FRAMES * WIDTH * HEIGHT
    size = edge_start + len(edges)
    header = struct.pack(
        ">4s7I",
        b"RIX1",
        size,
        group_dir,
        image_start,
        edge_start,
        palette_start,
        len(groups),
        GROUP_FRAMES,
    )
    packed = (
        (header + directory + records).ljust(palette_start, b"\0")
        + palettes
        + b"".join(images)
        + edges
    )
    assert len(packed) == size
    start = (start + 15) & ~15
    assert size <= len(bank) - start
    prefix = bytearray(bank[:start])
    struct.pack_into("<I", prefix, SKY_TABLE, BASE_ADDRESS + start - BUNDLE_OFFSET)
    return (prefix + packed).ljust(len(bank), b"\0")
