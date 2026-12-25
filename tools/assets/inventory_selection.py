#!/usr/bin/env python3
"""Bounded original selection raw-art inventory; private output, no UI acceptance.

Source25108/25458 binds885a0000 bitmap table: first12 44x46 portraits/frames,
then25x32 and320x35 artwork. Later entries have other formats, intentionally open.
"""

import argparse, hashlib, json, struct
from pathlib import Path

import arcade_ram


def background(ram):
    """Source23808..23830 ->c598: count-minus-one, big-endian BGR words.

    Runs continue across scanlines. Do not reset the count at a row boundary.
    """
    address = struct.unpack_from("<I", ram, 0x5A00EC)[0]
    start = address - 0x88000000
    assert struct.unpack_from("<HH", ram, start) == (320, 240)
    p = start + 4
    pixels = []
    while len(pixels) < 320 * 240:
        count, hi, lo = ram[p : p + 3]
        p += 3
        pixels.extend([hi * 256 + lo] * (count + 1))
        assert len(pixels) <= 320 * 240
    next_address = struct.unpack_from("<I", ram, 0x5A00F0)[0]
    assert p == next_address - 0x88000000
    data = struct.pack("<76800H", *pixels)
    assert data == ram[0x3A0000:0x3C5800]  # Original predecoded selection cache.
    return data, dict(
        address=hex(address),
        width=320,
        height=240,
        source_bytes=p - start,
        sha256=hashlib.sha256(ram[start:p]).hexdigest(),
        decoded_sha256=hashlib.sha256(data).hexdigest(),
    )


def cache(ram, records):
    data, bg = background(ram)
    blob = bytearray(72) + data
    for index, record in enumerate(records):
        struct.pack_into("<I", blob, 16 + index * 4, len(blob))
        off = int(record["address"], 16) - 0x88000000
        blob.extend(ram[off : off + record["bytes"]])
    struct.pack_into("<4sIII", blob, 0, b"KISA", 1, len(blob), 72)
    return bytes(blob), bg


def ui_cache(ram):
    """Original data only: selection groups/fonts, palette phases and text metrics.

    Preserve the already understood source stream formats, including no-glow
    markers. Addresses below identify data within this bank, never executable code.
    """
    from decode_fighters import decode
    from build_fighter_stream import additive_frame_size

    arcade_ram.check_selection(ram)
    records = []
    names = []
    bank_start, bank_end = 0x5A0000, 0x79ADB8
    for actor in range(11):
        name_address = struct.unpack_from("<I", ram, 0x3C2EC + actor * 8 + 4)[0] - 0x88000000
        name = ram[name_address : ram.index(0, name_address)].decode("ascii")
        names.append(name)
        phase = struct.unpack_from("<I", ram, 0x3C3AC + actor * 4)[0] - 0x88000000
        assert all(0 < ram[phase + i * 2] < 67 and ram[phase + i * 2 + 1] < 14 for i in range(8))
        for kind in range(2):
            address = struct.unpack_from("<I", ram, 0x5A005C + actor * 8 + kind * 4)[0]
            off = address - 0x88000000
            count = struct.unpack_from("<H", ram, off + 2)[0]
            if not count:
                assert kind == 1 and ram[off : off + 4] == bytes(4)
                records.append(
                    dict(actor=actor, name=name, kind="no-glow", address=hex(address), frames=0)
                )
                continue
            size = struct.unpack_from("<I", ram, off + 4)[0]
            assert count == 20 and bank_start <= off and off + size <= bank_end
            for f in struct.unpack_from("<20I", ram, off + 8):
                assert 88 <= f < size
                n = (
                    additive_frame_size(ram, address + f)
                    if kind
                    else decode(ram, address + f, ram[phase])["raw_bytes"]
                )
                assert f + n <= size
            records.append(
                dict(
                    actor=actor,
                    name=name,
                    kind="glow" if kind else "body",
                    address=hex(address),
                    frames=count,
                    bytes=size,
                    sha256=hashlib.sha256(ram[off : off + size]).hexdigest(),
                )
            )
    # Player badges/frames use direct palettes; normal antialiased source streams.
    for pair in (0x38, 0x40, 0x48, 0x50):
        palette, address = struct.unpack_from("<II", ram, 0x5A0000 + pair)
        off = address - 0x88000000
        count = struct.unpack_from("<H", ram, off + 2)[0]
        size = struct.unpack_from("<I", ram, off + 4)[0]
        assert bank_start <= palette - 0x88000000 <= bank_end - 256 and off + size <= bank_end
        synthetic = bytearray(ram)
        synthetic[0x90100:0x90200] = ram[palette - 0x88000000 : palette - 0x88000000 + 256]
        for f in struct.unpack_from("<" + str(count) + "I", ram, off + 8):
            if f == size:
                continue  # Original last-table end markers remain intact.
            assert f + decode(synthetic, address + f, 0)["raw_bytes"] <= size
        records.append(
            dict(
                kind="widget", table_pair=hex(pair), address=hex(address), frames=count, bytes=size
            )
        )
    # The 67 palettes. The arcade changes colours of palette 0 while it runs, so
    # a snapshot holds whatever they were when it was taken. No selection pose
    # uses palette 0 (checked above), so it is zeroed and every snapshot gives
    # the same file.
    blob = bytearray(32) + bytes(256) + ram[0x90200:0x94400]
    meta = bytearray(1536)
    meta[:60] = ram[0x3BFB0:0x3BFEC]
    meta[60:120] = ram[0x3C139:0x3C175]
    meta[120:180] = ram[0x3C1A0:0x3C1DC]
    meta[180:188] = ram[0x3C172:0x3C17A]
    for actor, name in enumerate(names):
        phase = struct.unpack_from("<I", ram, 0x3C3AC + actor * 4)[0] - 0x88000000
        meta[188 + actor * 16 : 204 + actor * 16] = ram[phase : phase + 16]
        assert len(name) < 16
        meta[364 + actor * 16 : 364 + actor * 16 + len(name)] = name.encode()
    for i, address in enumerate(struct.unpack_from("<14I", ram, 0x34714)):
        off = address - 0x88000000
        meta[540 + i * 64 : 604 + i * 64] = ram[off : off + 64]
    meta_off = len(blob)
    blob += meta
    bank_off = len(blob)
    blob += ram[bank_start:bank_end]
    struct.pack_into(
        "<4s7I", blob, 0, b"KISU", 1, len(blob), 32, meta_off, bank_off, bank_end - bank_start, 0
    )
    assert blob[bank_off:] == ram[bank_start:bank_end]
    return bytes(blob), dict(
        names=names,
        records=records,
        bank_start=hex(0x88000000 + bank_start),
        bank_bytes=bank_end - bank_start,
        bytes=len(blob),
        sha256=hashlib.sha256(blob).hexdigest(),
        exclusions=[
            "Source stream availability is not native draw/layout/input acceptance",
            "Optional widget groups and hidden Eyedol art are not selection/progression acceptance",
        ],
    )


def inventory(ram):
    arcade_ram.check_selection(ram)
    records = []
    for index in range(14):
        address = struct.unpack_from("<I", ram, 0x5A0000 + index * 4)[0]
        offset = address - 0x88000000
        assert 0 <= offset <= len(ram) - 8
        w, h, zero = struct.unpack_from("<HHI", ram, offset)
        assert (w, h, zero) == (
            (44, 46, 0) if index < 12 else (25, 32, 0) if index == 12 else (320, 35, 0)
        )
        size = 8 + w * h * 2
        assert offset + size <= len(ram)
        if index < 13:
            assert address + size == struct.unpack_from("<I", ram, 0x5A0000 + (index + 1) * 4)[0]
        raw = ram[offset : offset + size]
        records.append(
            dict(
                index=index,
                address=hex(address),
                width=w,
                height=h,
                bytes=size,
                sha256=hashlib.sha256(raw).hexdigest(),
            )
        )
    return records


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", type=Path, default=arcade_ram.SELECTION)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument(
        "--ui",
        action="store_true",
        help="Also validate/package original animation, widget and font streams",
    )
    a = parser.parse_args()
    ram = a.ram.read_bytes()
    records = inventory(ram)
    a.output.mkdir(parents=True, exist_ok=False)
    from PIL import Image

    sheet = Image.new("RGB", (6 * 48, 2 * 50), (20, 20, 20))
    for record in records:
        offset = int(record["address"], 16) - 0x88000000
        raw = ram[offset : offset + record["bytes"]]
        (a.output / f"raw-{record['index']:02d}.bin").write_bytes(raw)
        pixels = struct.unpack_from("<" + "H" * (record["width"] * record["height"]), raw, 8)
        image = Image.new("RGB", (record["width"], record["height"]))
        image.putdata(
            [tuple(((v >> shift) & 31) * 255 // 31 for shift in (0, 5, 10)) for v in pixels]
        )
        image.save(a.output / f"raw-{record['index']:02d}.png")
        if record["index"] < 12:
            sheet.paste(image, ((record["index"] % 6) * 48, (record["index"] // 6) * 50))
    sheet.save(a.output / "portraits.png")
    blob, bg = cache(ram, records)
    (a.output / "selection-art.bin").write_bytes(blob)
    backdrop = Image.new("RGB", (320, 240))
    backdrop.putdata(
        [
            tuple(((v >> s) & 31) * 255 // 31 for s in (0, 5, 10))
            for v in struct.unpack_from("<76800H", blob, 72)
        ]
    )
    backdrop.save(a.output / "background.png")
    report = dict(
        passed=True,
        scope="First14source-bound raw bitmap entries only; no native UI/layout/navigation/selection acceptance",
        ram=str(a.ram.resolve()),
        ram_sha256=hashlib.sha256(ram).hexdigest(),
        tool_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        table="0x885a0000",
        records=records,
        exclusions=[
            "12portrait-sized entries are not12fighters; frame identity/mapping still open",
            "Large animated fighters, background/labels/borders/layout/input/feedback and later bitmap/compressed entries remain",
            "Decoded artwork bytes alone do not verify native screen composition or full-game fidelity",
        ],
    )
    report.update(
        background=bg,
        cache=dict(format="KISA-v1", bytes=len(blob), sha256=hashlib.sha256(blob).hexdigest()),
        scope="14source-bound raw entries and source23808 selection background decode/package; runtime drawing verified separately",
    )
    report["exclusions"][1] = (
        "Large animations, labels/borders, layout/input/feedback and later entries remain; background runtime comparison is separate"
    )
    if a.ui:
        ui, details = ui_cache(ram)
        (a.output / "selection-ui.bin").write_bytes(ui)
        report["ui"] = details
    (a.output / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            dict(passed=True, raw_entries=len(records), cache_bytes=len(blob), output=str(a.output))
        )
    )


if __name__ == "__main__":
    main()
