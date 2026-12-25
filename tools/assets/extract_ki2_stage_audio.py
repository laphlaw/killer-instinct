#!/usr/bin/env python3
"""Extract the owner's KI2 L1.4 stage cue table and DCS banks (private assets)."""

import argparse, hashlib, json, struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SLOTS = (0, 1, 3, 4, 5, 11, 12, 15, 6, 7, 8, 9, 10)
CHIPS = (10, 11, 12, 13, 33, 34, 35, 36)
# Original00c24..00c50 loads the ORIGINAL stage's quartet, then adds6000.
GUARDS = {
    0xC24: 0x3C048801,
    0xC28: 0x24846C00,
    0xC30: 0x8C640000,
    0xC38: 0xAC247A20,
    0xC40: 0xAC247A24,
    0xC48: 0x90847A20,
    0xC4C: 0x0E00171E,
    0xC50: 0x24841770,
    0x413C: 0x0E00171E,
    0x4140: 0x24841770,
    0x11AB4: 0x0E00171E,
    0x11AB8: 0x24C41770,
}


def extract(ram, rompath, output, report):
    image = ram.read_bytes()
    if len(image) != 0x800000:
        raise ValueError("Expected original8MiB KI2 L1.4 RAM")
    for offset, word in GUARDS.items():
        if struct.unpack_from("<I", image, offset)[0] != word:
            raise ValueError(f"Changed KI2 instruction at{offset:x}")
    rows = []
    for slot in SLOTS:
        raw = list(image[0x16C00 + 4 * slot : 0x16C04 + 4 * slot])
        commands = [6000 + x for x in raw]
        if not all(6000 < x <= 6046 for x in commands):
            raise ValueError("Unexpected stage music command")
        rows.append(
            dict(
                slot=slot,
                key=f"ki2-{slot}",
                table_address=hex(0x88016C00 + slot * 4),
                raw=raw,
                commands=commands,
            )
        )
    banks = []
    identities = []
    for chip in CHIPS:
        path = rompath / f"ki2_l1.u{chip}"
        data = path.read_bytes()
        if len(data) != 524288:
            raise ValueError(f"Invalid ROM size:{path}")
        banks.append(data)
        identities.append(
            dict(chip=chip, path=str(path.resolve()), sha256=hashlib.sha256(data).hexdigest())
        )
    # Fixed little-endian container: magic, row/chip/ROM sizes,13<slot,4commands> rows,8ROMs.
    payload = b"KI2AUD2\0" + struct.pack("<III", len(rows), len(banks), 524288)
    scenery = [
        dict(
            selector=i,
            command=4000 + struct.unpack_from("<H", image, 0x5B18 + i * 4)[0],
            priority_ticks=struct.unpack_from("<H", image, 0x5B1A + i * 4)[0],
        )
        for i in range(1, 20)
    ]
    payload += (
        b"".join(struct.pack("<5H", r["slot"], *r["commands"]) for r in rows)
        + image[0x5B18:0x5B68]
        + b"".join(banks)
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(payload)
    receipt = dict(
        source=str(ram.resolve()),
        source_sha256=hashlib.sha256(image).hexdigest(),
        guards={hex(k): hex(v) for k, v in GUARDS.items()},
        stages=rows,
        scenery_sounds=scenery,
        roms=identities,
        output=str(output.resolve()),
        output_sha256=hashlib.sha256(payload).hexdigest(),
        scope="Static original stage music mapping and complete original sound ROM extraction. Decoder/runtime/device and stage-event timing require separate verification.",
    )
    report.parent.mkdir(parents=True, exist_ok=True)
    report.write_text(json.dumps(receipt, indent=2) + "\n")
    return receipt


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ram", type=Path, required=True)
    p.add_argument("--rompath", type=Path, required=True)
    p.add_argument(
        "--output", type=Path, default=ROOT / "content/packs/stages/ki2/assets/stage-audio.bin"
    )
    p.add_argument("--report", type=Path, required=True)
    a = p.parse_args()
    r = extract(a.ram, a.rompath, a.output, a.report)
    print(json.dumps(dict(stages=len(r["stages"]), sha256=r["output_sha256"])))
