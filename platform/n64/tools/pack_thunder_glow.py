"""Pack lossless 1:1 scanline spans for Thunder's wide ender poses."""

import hashlib
import struct
import subprocess
import tempfile
from pathlib import Path

GROUP_OFFSET = 705112
GROUP_BYTES = 63604
GROUP_SHA256 = "7b605d4c69b95f53a8e7cf471d2a328e1b9df4129700820816c8b7533050227a"
POSES = (10, 11, 12, 13, 14, 15, 16)
ASSET = "zz-thunder-glow.bin"
# Three original effect-cache lines already occupy the beginning of this owner.
EFFECT_PREFIX_BYTES = 3 * 12288
EFFECT_OWNER_BYTES = 72400


def scanlines(frame):
    _, _, width, height = struct.unpack_from("<hhHH", frame)
    assert 0 < width <= 320 and 0 < height <= 240
    cursor = 8
    for _ in range(height):
        end = cursor + frame[cursor]
        assert cursor + 1 <= end <= len(frame)
        cursor += 1
        x = 0
        spans = []
        while cursor < end:
            x += frame[cursor]
            cursor += 1
            first = x
            colors = bytearray()
            while cursor < end:
                code = frame[cursor]
                cursor += 1
                if not code:
                    break
                count = (code & 7) + 1
                colors.extend(bytes(((code >> 3) * 2,)) * count)
                x += count
            assert x <= width
            if colors:
                if spans and spans[-1][0] + len(spans[-1][1]) == first:
                    spans[-1][1].extend(colors)
                else:
                    spans.append((first, colors))
        yield b"".join(struct.pack("<HH", start, len(colors)) + colors for start, colors in spans)


def encode(frame):
    rows = bytearray(frame[:8])
    for line in scanlines(frame):
        rows.extend(struct.pack("<H", len(line)))
        rows.extend(line)
    return bytes(rows)


def pack(mkasset: Path, romfs: Path, header: Path):
    bank = (romfs / "fighter-effects.bin").read_bytes()
    group = bank[GROUP_OFFSET : GROUP_OFFSET + GROUP_BYTES]
    assert hashlib.sha256(group).hexdigest() == GROUP_SHA256
    extent = struct.unpack_from("<I", group, 4)[0]
    assert extent <= len(group) and group[2] == 23
    offsets = struct.unpack_from("<23I", group, 8)
    data = bytearray()
    rows = {}
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        compressed = work / "packed"
        decoded = work / "verified"
        compressed.mkdir()
        decoded.mkdir()
        for pose in POSES:
            start = offsets[pose - 1]
            frame_bit = 1 << pose
            if start in rows:
                mask, *record = rows[start]
                rows[start] = (mask | frame_bit, *record)
                continue
            end = min(offset for offset in (*offsets, extent) if offset > start)
            raw = encode(group[start:end])
            source = work / f"pose-{pose}.bin"
            source.write_bytes(raw)
            subprocess.run(
                [mkasset, "-c", "1", "-w", "64", "-o", compressed, source.as_posix()],
                check=True,
                capture_output=True,
            )
            encoded = compressed / source.name
            record = encoded.read_bytes()
            assert record[:4] == b"DCA5" and record[4] >> 4 == 1
            index = 5
            values = []
            for _ in range(3):
                value = shift = 0
                while True:
                    byte = record[index]
                    index += 1
                    value |= (byte & 127) << shift
                    if byte < 128:
                        break
                    shift += 7
                values.append(value)
            block = record[(index + 1) & ~1 :]
            assert values[:2] == [len(block), len(raw)] and 0 < len(block) < len(raw)
            subprocess.run(
                [mkasset, "-c", "0", "-o", decoded, encoded.as_posix()],
                check=True,
                capture_output=True,
            )
            assert (decoded / source.name).read_bytes() == raw
            rows[start] = (frame_bit, len(data), len(block), len(raw))
            data.extend(block)
            data.extend(bytes(-len(data) % 8))
    # The decoder's wide literal load can read eight bytes beyond the block.
    data.extend(bytes(8))
    assert len(data) <= 48 * 1024
    poses = rows.values()
    scratch = (max(row[3] for row in poses) + 15) & ~15
    largest_transfer = (max(row[2] for row in poses) + 8 + 15) & ~15
    assert EFFECT_PREFIX_BYTES + 15 + scratch + largest_transfer <= EFFECT_OWNER_BYTES
    (romfs / ASSET).write_bytes(data)
    header.write_text(
        f"enum {{ KI_THUNDER_GLOW_GROUP_OFFSET = {GROUP_OFFSET}, KI_THUNDER_GLOW_GROUP_BYTES = {GROUP_BYTES}, "
        f"KI_THUNDER_GLOW_SCRATCH = {scratch} }};\n"
        "static const KiThunderGlowPose ki_thunder_glow_poses[] = {\n"
        + "".join("    {UINT32_C(0x%08x), %u, %u, %u},\n" % row for row in poses)
        + "};\n"
    )
