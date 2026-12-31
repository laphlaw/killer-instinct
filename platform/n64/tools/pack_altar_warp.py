"""Pack exact nearest-sampling rectangles from a flat arena bank."""

from collections import defaultdict
from pathlib import Path
import struct
import subprocess
import tempfile

WIDTH, HEIGHT, TILE = 320, 240, 8
MAX_WIDTH = 240
TMEM_BYTES = 4096
WARP_ARENAS = {10: ("temple", 1024), 12: ("factory", 800), 15: ("catwalk", 1024)}
MAPS = 99
COLUMNS, ROWS = WIDTH // TILE, HEIGHT // TILE


def split_width(dx, dy, sx, sy, width, height, plane):
    while width:
        count = min(width, MAX_WIDTH)
        yield dx, dy, sx, sy, count, height, plane
        dx += count
        sx += count
        width -= count


def strips(motion, fraction):
    for ty in range(ROWS):
        row = motion[ty * COLUMNS : (ty + 1) * COLUMNS]
        offsets = [(value * fraction) >> 4 for value in row]
        first = 0
        while first < COLUMNS:
            end = first + 1
            while end < COLUMNS and offsets[first] == offsets[end]:
                end += 1
            x, y = first * TILE, ty * TILE
            width = (end - first) * TILE
            row_delta, sx = divmod(x + offsets[first], WIDTH)
            while width:
                count = min(width, WIDTH - sx)
                dy, sy, height = y, y + row_delta, TILE
                if sy < 0:
                    yield from split_width(x, dy, 0, 0, count, 1, 2)
                    sy, dy, height = sy + 1, dy + 1, height - 1
                bottom = sy + height > HEIGHT
                if bottom:
                    height -= 1
                yield from split_width(x, dy, sx, sy, count, height, 0)
                if bottom:
                    yield from split_width(x, dy + height, 0, 0, count, 1, 4)
                x += count
                width -= count
                sx = 0
                row_delta += 1
            first = end


def merge_strips(rectangles):
    results = []
    previous_by_x = {}
    for dx, dy, sx, sy, width, height, plane in rectangles:
        pitch = (width * 2 + 7) & ~7
        if height == TILE and plane == 0 and (pitch + 8) * 16 <= TMEM_BYTES:
            slot = previous_by_x.get(dx)
            if slot is not None:
                old_x, old_y, old_sx, old_sy, old_w, old_h, _ = results[slot]
                if (
                    old_sx == sx
                    and old_w == width
                    and old_y + old_h == dy
                    and old_sy + old_h == sy
                    and (pitch + 8) * (old_h + TILE) <= TMEM_BYTES
                ):
                    results[slot] = old_x, old_y, old_sx, old_sy, old_w, old_h + TILE, plane
                    continue
            previous_by_x[dx] = len(results)
        results.append((dx, dy, sx, sy, width, height, plane))
    return results


def row_spans(rectangles):
    rows = [[] for _ in range(HEIGHT)]
    for dx, dy, sx, sy, width, height, plane in rectangles:
        for y in range(height):
            rows[dy + y].append((dx, width, plane, sx + (sy + y) * WIDTH))
    for row in rows:
        row.sort()
        assert row[0][0] == 0 and row[-1][0] + row[-1][1] == WIDTH
        assert all(a[0] + a[1] == b[0] for a, b in zip(row, row[1:]))
    return rows


def encode(rectangles):
    by_y = defaultdict(list)
    for x, y, sx, sy, width, height, plane in rectangles:
        by_y[y].append((x, sx, sy, width, height, plane))
    stream = bytearray()
    for y, row in sorted(by_y.items()):
        stream.extend((y, len(row)))
        for x, sx, sy, width, height, plane in row:
            shift = sx - x
            if plane == 0 and y == sy and not ((x | width | height) & 7) and -64 <= shift <= 63:
                token = (
                    ((shift + 64) << 16)
                    | ((height // TILE) << 11)
                    | ((width // TILE) << 6)
                    | (x // TILE)
                )
                stream.extend(token.to_bytes(3, "big"))
            else:
                token = 0x80000000 | (x << 20) | (sx << 11) | (width << 3) | plane
                stream.extend(struct.pack(">IBB", token, sy, height))
    stream.append(255)
    if len(stream) & 1:
        stream.append(0)
    return stream


def decode(stream):
    offset = 0
    while stream[offset] != 255:
        y, count = stream[offset : offset + 2]
        offset += 2
        for _ in range(count):
            if stream[offset] & 128:
                token, sy, height = struct.unpack_from(">IBB", stream, offset)
                yield (
                    (token >> 20) & 511,
                    y,
                    (token >> 11) & 511,
                    sy,
                    (token >> 3) & 255,
                    height,
                    token & 7,
                )
                offset += 6
            else:
                token = int.from_bytes(stream[offset : offset + 3], "big")
                x = (token & 63) * TILE
                yield (
                    x,
                    y,
                    x + (token >> 16) - 64,
                    y,
                    ((token >> 6) & 31) * TILE,
                    ((token >> 11) & 31) * TILE,
                    0,
                )
                offset += 3
    assert len(stream) - offset in (1, 2)


def pack(mkasset: Path, romfs: Path, arena: int = 12):
    name, view_capacity = WARP_ARENAS[arena]
    source = romfs / name / "cache.bin"
    with tempfile.TemporaryDirectory() as decoded:
        subprocess.run(
            [mkasset, "-c", "0", "-o", decoded, source.as_posix()], check=True, capture_output=True
        )
        bank = (Path(decoded) / source.name).read_bytes()
    header = struct.unpack_from(">16I", bank)
    cells = COLUMNS * ROWS
    assert header[0] == 0x4B494743 and header[1] == 2 and header[2] == len(bank)
    assert header[3:5] == (WIDTH, HEIGHT) and header[11:13] == (MAPS, cells)

    index = bytearray()
    payload = bytearray()
    largest = 0
    for frame in range(MAPS):
        motion = struct.unpack_from(f"{cells}b", bank, header[10] + frame * cells)
        for fraction in range(1, TILE):
            original = list(strips(motion, fraction))
            packed = encode(merge_strips(original))
            assert row_spans(original) == row_spans(decode(packed))
            index.extend(struct.pack(">II", len(payload), len(packed)))
            payload.extend(packed)
            largest = max(largest, len(packed))
    assert largest <= view_capacity
    path = romfs / f"zz-{name}-packed-strips.bin"
    path.write_bytes(
        struct.pack(
            ">8I",
            0x4B495752,
            2,
            arena,
            MAPS * (TILE - 1),
            32,
            32 + len(index),
            len(payload),
            largest,
        )
        + index
        + payload
    )
    return path
