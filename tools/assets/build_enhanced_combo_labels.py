#!/usr/bin/env python3
"""Author Enhanced labels from the existing combo alphabet and its blue bevel.

Original rating pixels stay local. C/D derive from O; Z is a new beveled glyph.
The source bank is never changed. Output is a separate, optional graphics pack.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]


def build(bank, metadata, output, preview):
    data = bank.read_bytes()
    palette = struct.unpack_from(">128H", data, 16)
    entries = json.loads(metadata.read_text())["combo_bank"]["entries"]

    def rating(index):
        entry = next(e for e in entries if e["name"] == "rating" and e["index"] == index)
        p = entry["offset"]
        ox, oy, width, height = struct.unpack_from("<hhhh", data, p)
        p += 8
        pixels = [[(0, 0) for _ in range(width + 2)] for _ in range(height)]
        for row in range(height):
            end = p + data[p]
            p += 1
            x = 1
            while p < end:
                flags, skip, n = data[p : p + 3]
                x += skip
                colors = [palette[c // 2] & 32767 for c in data[p + 3 : p + 3 + n]]
                for j in range(-1, n + 1):
                    coverage = (flags >> 1) & 3 if j < 0 else (flags >> 4) & 3 if j == n else 4
                    if coverage:
                        pixels[height - 1 - row][x + j] = (colors[max(0, min(n - 1, j))], coverage)
                x += n
                p += n + 3
            assert p == end
        return pixels

    def crop(index, left, right):
        return [row[left:right] for row in rating(index)]

    glyphs = {
        "R": crop(0, 18, 35),
        "A": crop(3, 19, 40),
        "Y": crop(2, 19, 36),
        "G": crop(6, 44, 64),
        "O": crop(4, 24, 44),
        "L": crop(0, 61, 75),
        "I": crop(0, 36, 41),
        "K": crop(6, 0, 23),
        "E": crop(0, 75, 92),
    }
    glyphs["C"] = [row[:] for row in glyphs["O"]]
    for y in range(3, 10):
        for x in range(13, 20):
            glyphs["C"][y][x] = (0, 0)
    # D retains O's rounded right bowl, with the original L's straight stem.
    glyphs["D"] = [row[:] for row in glyphs["O"]]
    for y in range(13):
        for x in range(4):
            glyphs["D"][y][x] = glyphs["L"][y][x]
    mask = Image.new("L", (20, 13))
    ImageDraw.Draw(mask).polygon(
        [(0, 0), (19, 0), (19, 2), (5, 10), (19, 10), (19, 12), (0, 12), (0, 10), (14, 2), (0, 2)],
        fill=4,
    )
    # Match the original pale top edge, blue middle, white bevel and dark base.
    row_colors = [
        0x7F12,
        0x7BB6,
        0x7BB6,
        0x7F12,
        0x7F12,
        0x7BB6,
        0x7BB6,
        0x7F12,
        0x7F12,
        0x7E8E,
        0x7E8E,
        0x2510,
        0x18A4,
    ]
    glyphs["Z"] = [
        [(row_colors[y], 4) if mask.getpixel((x, y)) else (0, 0) for x in range(20)]
        for y in range(13)
    ]
    output.mkdir(parents=True, exist_ok=True)
    labels = {}
    images = []
    for word in ("CRAZY", "GODLIKE"):
        pixels = [[] for _ in range(13)]
        for i, ch in enumerate(word):
            for y in range(13):
                pixels[y] += ([(0, 0)] if i else []) + glyphs[ch][y]
        width = len(pixels[0])
        assert width <= 150
        raw = (
            b"KICL"
            + struct.pack(">HH", width, 13)
            + b"".join(
                struct.pack(">HB", color, coverage) for row in pixels for color, coverage in row
            )
        )
        name = word.lower() + ".bin"
        (output / name).write_bytes(raw)
        labels["combo." + word.lower()] = dict(file=name)
        image = Image.new("RGBA", (width, 13))
        image.putdata(
            [
                tuple(((c >> shift) & 31) * 255 // 31 for shift in (0, 5, 10))
                + (coverage * 255 // 4,)
                for row in pixels
                for c, coverage in row
            ]
        )
        images.append(image)
    manifest = dict(
        schema_version=1,
        id="ki-enhanced",
        kind="graphics",
        name="KI Enhanced",
        version="1.0.0",
        labels=labels,
    )
    (output / "pack.json").write_text(json.dumps(manifest, indent=2) + "\n")
    if preview:
        sheet = Image.new("RGBA", (640, 160), (25, 27, 35, 255))
        for row, image in enumerate(images):
            sheet.alpha_composite(
                image.resize((image.width * 4, 52), Image.Resampling.NEAREST), (24, 16 + row * 72)
            )
        preview.parent.mkdir(parents=True, exist_ok=True)
        sheet.convert("RGB").save(preview)
    return {
        name: hashlib.sha256((output / entry["file"]).read_bytes()).hexdigest()
        for name, entry in labels.items()
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bank", type=Path, default=ROOT / "assets/generated/combo.bin")
    parser.add_argument(
        "--metadata",
        type=Path,
        default=ROOT / "build/verification/hud-assets.json",
        help="HUD report that extract_hud.py writes",
    )
    parser.add_argument("--output", type=Path, default=ROOT / "content/packs/graphics/ki-enhanced")
    parser.add_argument("--preview", type=Path)
    args = parser.parse_args()
    print(json.dumps(build(args.bank, args.metadata, args.output, args.preview)))
