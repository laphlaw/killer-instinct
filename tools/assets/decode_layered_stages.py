#!/usr/bin/env python3
"""Decode original stage5/20 sky/panorama and verify bounded draw brackets.

Asset recovery only: sprites, geometry, scene6 and native integration remain open.
Read-only inputs; all decoded retail payloads and images belong outside Git.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import zlib

BASE = 0x88000000
WIDTH, HEIGHT = 320, 240
FIELDS = (
    "stride",
    "opaque_source",
    "opaque_dest",
    "opaque_height",
    "blend_source",
    "blend_dest",
    "blend_height",
    "sky_dest",
    "sky_height",
    "sky_count",
    "sky_cadence",
    "geometry_kind",
    "objects",
    "sky_extend",
    "sky_shift",
    "clouds",
)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read(data, address, size):
    off = address - BASE
    assert 0 <= off <= len(data) - size, (hex(address), size)
    return data[off : off + size]


def value(data, address, fmt):
    return struct.unpack(fmt, read(data, address, struct.calcsize(fmt)))[0]


def descriptor(ram, fp=None):
    """The layered stage descriptor at fp, or at the round's pointer 0x88034f3c."""
    if fp is None:
        fp = value(ram, 0x88034F3C, "<I")
    projection, *fields = struct.unpack("<f16h", read(ram, fp, 36))
    return dict(zip(FIELDS, fields)), fp, projection


def decode_sky(bundle, pointer, height):
    # c92c..c970: run byte + big-endian color, n+1 pixels across rows.
    start = pointer - 0x88600000
    assert 0 <= start <= len(bundle) - 4
    assert struct.unpack_from("<HH", bundle, start) == (WIDTH, height)
    pos, pixels, out = start + 4, WIDTH * height, bytearray()
    while len(out) // 2 < pixels:
        assert pos + 3 <= len(bundle)
        count, high, low = bundle[pos : pos + 3]
        pos += 3
        count += 1
        # The final run may extend past the draw height; the CPU stops there.
        out.extend(bytes((low, high)) * min(count, pixels - len(out) // 2))
    return bytes(out), pos - start


def png(path, data, width, height):
    assert len(data) == width * height * 2
    rgb = bytearray()
    for y in range(height):
        rgb.append(0)
        for x in range(width):
            c = struct.unpack_from("<H", data, (y * width + x) * 2)[0]
            rgb.extend(
                ((c & 31) * 255 // 31, ((c >> 5) & 31) * 255 // 31, ((c >> 10) & 31) * 255 // 31)
            )

    def chunk(kind, payload):
        return (
            struct.pack(">I", len(payload))
            + kind
            + payload
            + struct.pack(">I", zlib.crc32(kind + payload))
        )

    path.write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">2I5B", width, height, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(rgb))
        + chunk(b"IEND", b"")
    )


def sky_pass(ram, bundle, before, d):
    phase = value(ram, 0x88034F46, "<b") + value(ram, 0x8808622C, "<B") + 1
    if phase >= d["sky_cadence"]:
        phase = 0
    frame = value(ram, 0x88087B18, "<h")
    if not phase:
        frame = (frame + 1) % d["sky_count"]
    pointer = struct.unpack_from("<I", bundle, 0x40 + 4 * frame)[0]
    data, _ = decode_sky(bundle, pointer, d["sky_height"])
    out = bytearray(before)
    shake = value(ram, 0x880884EB, "<b") >> 1
    nominal = (d["sky_dest"] + shake) * WIDTH * 2
    start = nominal - (phase * 4 if d["sky_shift"] else 0)
    assert 0 <= start <= len(out) - len(data)
    out[start : start + len(data)] = data
    if d["sky_extend"]:
        # c988..c9cc copies 12 rows starting eight rows above the sky.
        dest = nominal - 8 * 640
        for row in range(4):
            for repeat in range(3):
                source = nominal + row * 640
                out[dest : dest + 640] = out[source : source + 640]
                dest += 640
        # c9ec copies each word from the preceding row, including its own writes.
        dest = nominal + d["sky_height"] * 640
        for off in range(dest, dest + 10 * 640, 8):
            out[off : off + 8] = out[off - 640 : off - 632]
    return bytes(out), dict(frame=frame, phase=phase)


def edge_pass(ram, before, d):
    out = bytearray(before)
    if d["clouds"]:
        start = (d["sky_dest"] + (value(ram, 0x880884EB, "<b") >> 1)) * 640
        # cd4c..cd88: repeat each of four source columns three times at right edge.
        dest, source = start + 638, start + 622
        for col in range(4):
            for repeat in range(3):
                for row in range(d["sky_height"]):
                    a, b = dest + row * 640, source + row * 640
                    out[a : a + 2] = out[b : b + 2]
                dest -= 2
            source -= 2
    return bytes(out)


def panorama_pass(ram, before, d, blend):
    out = bytearray(before)
    origin = value(ram, 0x88088982, "<h")
    offset = ((d["stride"] >> 2) - origin) * 2
    # Original a0 includes this offset, but does NOT skip the four-byte header.
    source = value(ram, 0x88600004, "<I") + offset
    shake = value(ram, 0x880884EB, "<b") >> 1
    if not blend:
        source += d["opaque_source"] * d["stride"]
        dest = (d["opaque_dest"] + shake) * 640
        for row in range(d["opaque_height"]):
            off = dest + row * 640
            assert 0 <= off <= len(out) - 640
            out[off : off + 640] = read(ram, source + row * d["stride"], 640)
    else:
        source += d["blend_source"] * d["stride"]
        dest = (d["blend_dest"] + shake) * 640
        direction = 1 if d["blend_height"] > 0 else -1
        for col in range(WIDTH):
            seen = False
            for row in range(abs(d["blend_height"])):
                a = source + col * 2 + row * direction * d["stride"]
                b = dest + col * 2 + row * direction * 640
                assert 0 <= b <= len(out) - 2
                c = value(ram, a, "<H")
                if seen:
                    struct.pack_into("<H", out, b, c)
                elif c:
                    old = struct.unpack_from("<H", out, b)[0]
                    struct.pack_into("<H", out, b, ((c & 0x7BDE) + (old & 0x7BDE)) >> 1)
                    seen = True
    return bytes(out)


def run(args):
    static = args.ram.read_bytes()
    report = dict(
        scope="Stage5/20 source asset recovery and captured-state layers only",
        ram_sha256=sha(static),
        tool_sha256=sha(Path(__file__).read_bytes()),
        native_delivery=False,
        stages=[],
    )
    # Preserve prior reports/failures; require a fresh private output directory.
    args.output.mkdir(parents=True, exist_ok=False)
    with args.disk.open("rb") as disk:
        for stage, baseline, brackets in [
            (5, args.stage5_ram, args.stage5_draw),
            (20, args.stage20_ram, args.stage20_draw),
        ]:
            ram = baseline.read_bytes()
            assert ram[0x86238] == 5 and ram[0x34F3A] == (stage == 20)
            dest, sector, count, flags = struct.unpack_from("<4I", static, 0xE22C + stage * 16)
            assert dest == 0x88600000 and count > 0
            disk.seek(sector * 512)
            bundle = disk.read(count * 512)
            assert read(ram, dest, len(bundle)) == bundle
            d, fp, projection = descriptor(ram)
            out = args.output / f"stage{stage}"
            out.mkdir(exist_ok=True)
            (out / "source-bundle.bin").write_bytes(bundle)
            frames = []
            for i in range(d["sky_count"]):
                pointer = struct.unpack_from("<I", bundle, 0x40 + 4 * i)[0]
                data, used = decode_sky(bundle, pointer, d["sky_height"])
                (out / f"sky{i:03d}.bin").write_bytes(data)
                frames.append(
                    dict(index=i, pointer=hex(pointer), encoded_bytes=used, sha256=sha(data))
                )
                if not i:
                    png(out / "sky000.png", data, WIDTH, d["sky_height"])
            panorama = value(ram, 0x88600004, "<I")
            width, height = struct.unpack("<HH", read(ram, panorama, 4))
            pixels = read(ram, panorama + 4, width * height * 2)
            (out / "panorama.bin").write_bytes(pixels)
            png(out / "panorama.png", pixels, width, height)
            checks = []
            for clock in (220, 222, 224):
                prefix = brackets / f"clock{clock}"
                context = Path(str(prefix) + "-before-ram.bin").read_bytes()
                assert value(context, 0x8808726C, "<H") == clock
                assert context[0x86238] == 5 and context[0x34F3A] == (stage == 20)
                assert read(context, dest, len(bundle)) == bundle
                assert descriptor(context)[0] == d

                def buf(name):
                    data = Path(str(prefix) + f"-{name}.bin").read_bytes()
                    assert len(data) == WIDTH * HEIGHT * 2
                    return data

                sky, animation = sky_pass(context, bundle, buf("before"), d)
                candidates = [
                    ("sky", sky),
                    ("sky-edge", edge_pass(context, buf("sky"), d)),
                    ("blend", panorama_pass(context, buf("sky-edge"), d, True)),
                    ("panorama", panorama_pass(context, buf("blend"), d, False)),
                ]
                for name, actual in candidates:
                    expected = buf(name)
                    assert len(actual) == len(expected)
                    mismatch = sum(
                        a != b
                        for a, b in zip(
                            struct.unpack("<76800H", actual), struct.unpack("<76800H", expected)
                        )
                    )
                    checks.append(
                        dict(
                            clock=clock,
                            layer=name,
                            mismatching_pixels=mismatch,
                            expected_sha256=sha(expected),
                            actual_sha256=sha(actual),
                            context_sha256=sha(context),
                            **animation,
                        )
                    )
            report["stages"].append(
                dict(
                    stage=stage,
                    runtime=5,
                    mode=int(stage == 20),
                    sector=sector,
                    count=count,
                    bundle_sha256=sha(bundle),
                    descriptor=hex(fp),
                    projection=projection,
                    fields=d,
                    panorama_size=[width, height],
                    frames=frames,
                    checks=checks,
                )
            )
    report["passed"] = all(
        c["mismatching_pixels"] == 0 for s in report["stages"] for c in s["checks"]
    )
    (args.output / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            dict(
                passed=report["passed"],
                checks=24,
                mismatches=[
                    c for s in report["stages"] for c in s["checks"] if c["mismatching_pixels"]
                ],
            )
        )
    )
    assert report["passed"], "Original layer mismatches retained in report"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in (
        "ram",
        "disk",
        "stage5-ram",
        "stage5-draw",
        "stage20-ram",
        "stage20-draw",
        "output",
    ):
        parser.add_argument("--" + name, type=Path, required=True)
    run(parser.parse_args())
