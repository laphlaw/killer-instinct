#!/usr/bin/env python3
"""Preserve original HUD and combo-display streams from existing arcade RAM."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from verification_paths import verification_directory
import argparse, hashlib, json, struct
from pathlib import Path
from decode_fighters import ROOT, BASE, decode

import arcade_ram


def compact_frame(ram, address):
    """Validate original additive sprite rows; do not treat them as normal spans."""
    start = address - BASE
    ox, oy, width, height = struct.unpack_from("<4h", ram, start)
    assert width > 0 and height > 0, (hex(address), width, height)
    p = start + 8
    pixels = 0
    for row in range(height):
        end = p + ram[p]
        p += 1
        x = 0
        assert p <= end <= len(ram), (hex(address), row)
        while p < end:
            x += ram[p]
            p += 1
            assert p < end, (hex(address), row, "skip without run")
            while p < end:
                run = ram[p]
                p += 1
                if not run:
                    break
                n = (run & 7) + 1
                x += n
                pixels += n
                assert x <= width, (hex(address), row, x, width)
        assert p == end, (hex(address), row, "row boundary")
    return dict(
        raw_bytes=p - start, origin_x=ox, origin_y=oy, width=width, height=height, pixels=pixels
    )


def combo_bank(ram, ram_sha256):
    root = struct.unpack_from("<I", ram, 0x90184)[0]
    rating = root + struct.unpack_from("<I", ram, root - BASE + 4)[0]
    digits = struct.unpack_from("<I", ram, 0x9017C)[0]
    gradient = struct.unpack_from("<I", ram, 0x34714)[0]
    assert (root, rating, digits, gradient) == (0x880A3ADC, 0x880AAFE0, 0x880A0A60, 0x8803480A)
    blob = bytearray(16)
    blob.extend(struct.pack(">128H", *struct.unpack_from("<128H", ram, 0x94B00)))
    blob.extend(struct.pack(">32H", *struct.unpack_from("<32H", ram, gradient - BASE)))
    entries = []
    groups = {}
    cache = {}
    # Rating slot18 is the next-group sentinel, not a valid image.
    messages = rating + struct.unpack_from("<I", ram, rating - BASE + 4)[0]
    assert messages == 0x880AF7D0
    # c33c uses message20 (READY), then17 for the final shrinking outline.
    # Append only these two streams; existing HUD/combo indices stay unchanged.
    for name, group, indices, compact in [
        ("flying", root, range(15), True),
        ("rating", rating, range(18), False),
        ("digits", digits, range(11), False),
        ("ready", messages, (20, 17), False),
    ]:
        group_end = group + struct.unpack_from("<I", ram, group - BASE + 4)[0]
        group_entries = []
        for index in indices:
            address = group + struct.unpack_from("<I", ram, group - BASE + 8 + index * 4)[0]
            assert group < address < group_end, (name, index, hex(address))
            f = compact_frame(ram, address) if compact else decode(ram, address, 74)
            assert address + f["raw_bytes"] <= group_end, (name, index, "stream exceeds group")
            if address not in cache:
                while len(blob) % 4:
                    blob.append(0)
                cache[address] = len(blob)
                blob.extend(ram[address - BASE : address - BASE + f["raw_bytes"]])
            entry = dict(
                name=name,
                index=index,
                address=hex(address),
                offset=cache[address],
                bytes=f["raw_bytes"],
                format="compact-additive-rle" if compact else "normal-antialiased-spans",
                origin_x=f["origin_x"],
                origin_y=f["origin_y"],
                width=f["width"],
                height=f["height"],
            )
            entries.append(entry)
            group_entries.append(entry)
        groups[name] = group_entries
    blob[:16] = struct.pack(">4sIII", b"KICB", 1, len(entries), len(blob))
    for e in entries:
        a = int(e["address"], 16) - BASE
        assert blob[e["offset"] : e["offset"] + e["bytes"]] == ram[a : a + e["bytes"]]
    (ROOT / "assets/generated").mkdir(parents=True, exist_ok=True)
    (ROOT / "assets/generated/combo.bin").write_bytes(blob)
    h = [
        "/* Separate combo bank: legacy hud.bin and its 23 indices are unchanged. */",
        "typedef struct { unsigned offset,bytes; } KiComboGlyph;",
        "#define KI_COMBO_VERSION 1",
        f"#define KI_COMBO_BYTES {len(blob)}",
        f"#define KI_COMBO_GLYPHS {len(entries)}",
        "#define KI_COMBO_PALETTE_OFFSET 16",
        "#define KI_COMBO_ADDITIVE_PALETTE_OFFSET 272",
    ]
    h.append(
        "static const unsigned char ki_combo_flight[112]={"
        + ",".join(str(v) for v in ram[0xBE48:0xBEB8])
        + "};"
    )
    h.append(
        "static const unsigned char ki_combo_rating_ids[10]={"
        + ",".join(str(ram[0xBEBA + i * 4]) for i in range(10))
        + "};"
    )
    for name, items in groups.items():
        h.append(f"#define KI_COMBO_{name.upper()}_COUNT {len(items)}")
        h.append(
            f"static const KiComboGlyph ki_combo_{name}[{len(items)}]={{"
            + ",".join("{%d,%d}" % (e["offset"], e["bytes"]) for e in items)
            + "};"
        )
    report = dict(
        version=1,
        bytes=len(blob),
        sha256=hashlib.sha256(blob).hexdigest(),
        source_ram_sha256=ram_sha256,
        asset_root=hex(root),
        rating_group=hex(rating),
        digits_group=hex(digits),
        palette_address="0x88094b00",
        palette_offset=16,
        additive_palette_address=hex(gradient),
        additive_palette_offset=272,
        unique_streams=len(cache),
        entries=entries,
        exclusions=[
            "rating slot18 is a next-group sentinel",
            "included special artwork is not special-move acceptance",
        ],
    )
    return h, report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", type=Path, default=arcade_ram.MAIN, help="Main RAM snapshot")
    args = parser.parse_args()
    ram = args.ram.read_bytes()
    ram_sha256 = arcade_ram.check_main(ram)
    root = struct.unpack_from("<I", ram, 0x9017C)[0]
    names = root
    for _ in range(2):
        names += struct.unpack_from("<I", ram, names - BASE + 4)[0]
    blob = bytearray(16) + bytearray(
        struct.pack(">128H", *struct.unpack_from("<128H", ram, 0x90100 + 74 * 256))
    )
    entries = []
    for kind, g, index in (
        [("digit" + str(i), root, 12 + i) for i in range(10)]
        + [("combo", names, ram[0xE15F + 2]), ("fulgore", names, ram[0xE15F + 6])]
        + [
            ("timer" + str(i), root + struct.unpack_from("<I", ram, root - BASE + 4)[0], i)
            for i in range(10)
        ]
        + [
            ("sabrewulf", names, ram[0xE15F + 8]),
            ("jago", names, ram[0xE15F + 1]),
            ("orchid", names, ram[0xE15F + 9]),
            ("thunder", names, ram[0xE15F + 4]),
            ("glacius", names, ram[0xE15F + 5]),
            ("cinder", names, ram[0xE15F + 7]),
            ("riptor", names, ram[0xE15F + 10]),
            ("spinal", names, ram[0xE15F + 3]),
            ("eyedol", names, ram[0xE15F + 11]),
        ]
    ):
        address = g + struct.unpack_from("<I", ram, g - BASE + 8 + index * 4)[0]
        f = decode(ram, address, 74)
        while len(blob) % 4:
            blob.append(0)
        off = len(blob)
        blob.extend(ram[address - BASE : address - BASE + f["raw_bytes"]])
        entries.append(
            {
                "name": kind,
                "offset": off,
                "bytes": f["raw_bytes"],
                "address": hex(address),
                "origin_x": f["origin_x"],
                "origin_y": f["origin_y"],
                "width": f["width"],
                "height": f["height"],
            }
        )
    blob[:16] = struct.pack(">4sIII", b"KIHU", 2, len(entries), len(blob))
    (ROOT / "assets/generated/hud.bin").write_bytes(blob)
    combo_header, combo_report = combo_bank(ram, ram_sha256)
    (ROOT / "core/generated").mkdir(parents=True, exist_ok=True)
    h = (
        [
            "/* Generated metadata only: tools/assets/extract_hud.py. Artwork stays private. */",
            "#ifndef KI_HUD_DATA_H",
            "#define KI_HUD_DATA_H",
            f"static const unsigned ki_hud_offsets[{len(entries)}]={{"
            + ",".join(str(x["offset"]) for x in entries)
            + "};",
            f"#define KI_HUD_GLYPHS {len(entries)}",
            "#define KI_HUD_VERSION 2",
            "static const unsigned ki_hud_character_name[11]={10,11,22,23,24,25,26,27,28,29,30};",
            f"#define KI_HUD_BYTES {len(blob)}",
        ]
        + combo_header
        + ["#endif"]
    )
    (ROOT / "core/generated/hud_data.h").write_text("\n".join(h) + "\n")
    report = {
        "source_ram": str(args.ram),
        "palette_address": "0x88094b00",
        "asset_root": hex(root),
        "name_group": hex(names),
        "bytes": len(blob),
        "sha256": hashlib.sha256(blob).hexdigest(),
        "entries": entries,
        "combo_bank": combo_report,
    }
    (verification_directory(ROOT) / "hud-assets.json").write_text(
        json.dumps(report, indent=2) + "\n"
    )
    print(
        json.dumps(
            {
                "hud_bytes": len(blob),
                "hud_sha256": report["sha256"],
                "combo_bytes": combo_report["bytes"],
                "combo_sha256": combo_report["sha256"],
                "combo_unique_streams": combo_report["unique_streams"],
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
