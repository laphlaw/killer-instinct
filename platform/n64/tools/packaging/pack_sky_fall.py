"""Pack Sky's original fall backdrop for exact indexed presentation."""

from collections import Counter
from pathlib import Path
import struct
import subprocess

WIDTH, ROWS = 320, 751
INDEXED_COLORS = 255


def rgba5551(word):
    return ((word & 31) << 11) | ((word & 0x03E0) << 1) | ((word >> 9) & 62) | 1


def fnv(data):
    h = 2166136261
    for byte in data:
        h = ((h ^ byte) * 16777619) & 0xFFFFFFFF
    return h


def indexed_backdrop(raw):
    pixels = tuple(map(rgba5551, struct.unpack(f">{WIDTH * ROWS}H", raw)))
    palette = [color for color, _ in Counter(pixels).most_common(INDEXED_COLORS)]
    assert len(palette) == INDEXED_COLORS
    palette.append(1)
    lookup = {color: index for index, color in enumerate(palette[:-1])}
    indices = bytearray()
    exceptions = bytearray()
    rows = [0]
    for start in range(0, len(pixels), WIDTH):
        for x, color in enumerate(pixels[start : start + WIDTH]):
            index = lookup.get(color, INDEXED_COLORS)
            indices.append(index)
            if index == INDEXED_COLORS:
                exceptions.extend(((x << 15) | (color >> 1)).to_bytes(3, "big"))
        rows.append(len(exceptions) // 3)
    assert rows[-1] <= 0xFFFF
    rebuilt = [palette[index] for index in indices]
    for row in range(ROWS):
        for position in range(rows[row], rows[row + 1]):
            word = int.from_bytes(exceptions[3 * position : 3 * position + 3], "big")
            rebuilt[row * WIDTH + (word >> 15)] = ((word & 0x7FFF) << 1) | 1
    assert tuple(rebuilt) == pixels
    return (
        struct.pack(">4s3I", b"KSF8", ROWS, rows[-1], len(indices))
        + struct.pack(">256H", *palette)
        + indices
        + struct.pack(f">{ROWS + 1}H", *rows)
        + exceptions
    )


def pack_sky_fall(original, sdk, work):
    cache = original.read_bytes()
    if len(cache) < 64 or cache[:4] != b"KIFC":
        raise ValueError(f"Unknown Sky fall cache {original}")
    version, size, stage = struct.unpack_from(">3I", cache, 4)
    packet_bytes, packet_hash, image_bytes = struct.unpack_from(">3I", cache, 16)
    image_hash, offset, record_bytes = struct.unpack_from(">3I", cache, 28)
    header_hash = struct.unpack_from(">I", cache, 60)[0]
    if (
        (version, size, stage, offset, record_bytes) != (2, len(cache), 9, 64, len(cache) - 64)
        or fnv(cache[:60]) != header_hash
        or image_bytes != WIDTH * ROWS * 2
    ):
        raise ValueError(f"Invalid Sky fall cache header {original}")
    packet = original.with_name("fall.bin").read_bytes()
    if len(packet) != packet_bytes or fnv(packet) != packet_hash:
        raise ValueError(f"Sky fall cache does not match its original packet {original}")
    record = cache[offset:]
    if fnv(record) != struct.unpack_from(">I", cache, 52)[0] or not record.startswith(b"DCA5"):
        raise ValueError(f"Invalid Sky fall cache record {original}")
    work = Path(work)
    packed = work / "sky-fall-source.bin"
    raw_dir = work / "raw"
    raw_dir.mkdir()
    packed.write_bytes(record)
    subprocess.run([sdk, "-c", "0", "-o", raw_dir, packed.as_posix()], check=True)
    raw = (raw_dir / packed.name).read_bytes()
    if len(raw) != WIDTH * ROWS * 2 or fnv(raw) != image_hash:
        raise ValueError(f"Invalid Sky fall backdrop pixels {original}")
    atlas = raw_dir / "sky-fall-atlas.bin"
    indexed = indexed_backdrop(raw)
    atlas.write_bytes(indexed)
    subprocess.run([sdk, "-c", "2", "-w", "32", "-o", work, atlas.as_posix()], check=True)
    packed_atlas = work / atlas.name
    replacement = packed_atlas.read_bytes()
    if len(replacement) >= len(cache):
        raise ValueError("Indexed Sky fall must fit in the existing cache footprint")
    subprocess.run([sdk, "-c", "0", "-o", raw_dir, packed_atlas.as_posix()], check=True)
    if atlas.read_bytes() != indexed:
        raise ValueError("Indexed Sky fall did not survive its compression round trip")
    original.write_bytes(replacement)


def movie_header(image):
    """Keep the complete header and six coding trees consumed by ki_movie_init."""
    assert image[:3] == b"\x03\x01\x00" and image[3] and image[4]
    at = 5
    for _ in range(6):
        size = struct.unpack_from("<H", image, at)[0]
        assert size
        at += 2 + size
    assert at < len(image)
    return image[:at]


def pack_desert_fall(filesystem):
    """The cached Desert backdrop replaces both movie bitstreams."""
    body = 4064
    address = 0x88600000
    stage = 8
    path = filesystem / f"stage{stage}/fall.bin"
    source = path.read_bytes()
    assert struct.unpack_from("<4s3I", source) == (b"KIFL", 1, len(source), stage)
    palette, group, first, second, end = (
        body + a - address for a in struct.unpack_from("<5I", source, body)
    )
    assert palette == 4096 and group == palette + 256
    assert group + struct.unpack_from("<I", source, group + 4)[0] <= first
    assert first < second < end <= len(source)
    packet = bytearray(source[:first])
    images = []
    for start, stop in ((first, second), (second, end)):
        images.append(address + len(packet) - body)
        packet.extend(movie_header(source[start:stop]))
    images.append(address + len(packet) - body)
    packet.extend(bytes(-len(packet) % 16))
    struct.pack_into("<3I", packet, body + 8, *images)
    assert len(packet) == 80800
    struct.pack_into("<I", packet, 8, len(packet))
    # Rebind the unmodified image cache to the compact metadata packet.
    cache_path = path.with_name("fall-cache.bin")
    cache = bytearray(cache_path.read_bytes())
    assert struct.unpack_from(">4s5I", cache) == (
        b"KIFC",
        2,
        len(cache),
        stage,
        len(source),
        fnv(source),
    )
    assert fnv(cache[:60]) == struct.unpack_from(">I", cache, 60)[0]
    struct.pack_into(">II", cache, 16, len(packet), fnv(packet))
    struct.pack_into(">I", cache, 60, fnv(cache[:60]))
    cache_path.write_bytes(cache)
    path.write_bytes(packet)
