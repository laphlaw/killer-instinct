#!/usr/bin/env python3
"""Independent original sprite/shadow replay against the restored MAME screenshot.
The screenshot precedes the callback actor snapshot by one update.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "assets"))
from verification_paths import verification_directory
import sys, struct
from arcade_inputs import REFERENCE_DIR
from pathlib import Path

sys.path.insert(0, str(REFERENCE_DIR))
import extract_glacius as bg

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "assets"))
from decode_fighters import *
import numpy as np
from PIL import Image

ram = (LAB / "ram.bin").read_bytes()
b = bg.fractional(241).copy()
writes = []


def shadow(a, screenx, screeny, worldx, face):
    p = a - BASE
    ox, oy, w, h = struct.unpack_from("<hhhh", ram, p)
    p += 8
    yy = ((screeny >> 8) << 4) + 2048 + (((oy - 4) * 2048) >> 12) * 2048
    shear = ((worldx >> 8) - 400) * 256
    xx = ((screenx >> 8) << 4) + 2048 - face * ox * 4096 + (((yy & 4095) * shear) >> 16)
    phase = (yy & 4095) ^ 4095
    y = yy >> 12
    source = 0
    xfrac = xx & 4095
    xacc = xx << 4
    phase += 4096
    while source < h:
        phase -= 4096
        while phase <= 4095:
            if source >= h:
                return
            row = ram[p : p + ram[p]]
            p += ram[p]
            source += 1
            phase += 1024
        q = 1
        x = xacc >> 16
        while q < len(row):
            f, skip, raw_n = row[q : q + 3]
            n = raw_n
            x += face * skip
            if face < 0 and x >= 320 and x - n < 320:
                n = 320 - (x - n)
                x = 319
            for dx, c in [(-1, 1)] + [(i, 2) for i in range(n)] + [(n, 1)]:
                sx = x + face * dx
                if 0 <= sx < 320 and 0 <= y < 240:
                    v = int(b[y, sx])
                    b[y, sx] = (v & 0x7BDE) >> 1 if c == 2 else v - ((v & 0x739C) >> 2)
                    writes.append((sx, y))
            x += face * n
            q += 3 + raw_n
        y -= 1
        xacc += shear


shadow(0x880B38AC, 0x3BDDA2, 0xD6F497, 0xA800, 1)
shadow(0x88335188, 0x10206D0, 0xD6F497, 0x16800, -1)
# Composite sprites, same first-render frames, fully exact edge arithmetic.
for address, pal, sx, sy, face in [
    (0x880B38AC, 7, 0x3BDDA2, 0xD6F497, 1),
    (0x88335188, 32, 0x10206D0, 0xD6F497, -1),
]:
    f = decode(ram, address, pal)
    left = ((sx >> 8) + 128) // 256 - face * f["origin_x"]
    bottom = ((sy >> 8) + 128) // 256 + f["origin_y"]
    top = bottom - f["height"] + 1
    for yy in range(f["height"]):
        for xx in range(f["width"]):
            x = left + face * xx
            y = top + yy
            i = yy * f["width"] + xx
            a = f["coverage"][i]
            if a and 0 <= x < 320 and 0 <= y < 240:
                b[y, x] = blend(f["colors"][i], int(b[y, x]), a)
    for xx, yy, c, a in f["overlays"]:
        x = left + face * xx
        y = top + yy
        if 0 <= x < 320 and 0 <= y < 240:
            b[y, x] = blend(c, int(b[y, x]), a)
bg.save(b, LAB / "fighters/reconstructed.png")
ref = np.array(Image.open(LAB / "matchup.png").convert("RGB"))
ref16 = (
    (ref[:, :, 0] >> 3).astype("uint16")
    + ((ref[:, :, 1] >> 3).astype("uint16") << 5)
    + ((ref[:, :, 2] >> 3).astype("uint16") << 10)
)
equal = ref16 == b
print("shadow touched match", sum(equal[y, x] for x, y in set(writes)), len(set(writes)))
print("full lower", equal[45:].sum(), equal[45:].size)
Image.fromarray((~equal * 255).astype("uint8")).save(LAB / "fighters/reconstructed-diff.png")

report = {
    "source_screenshot": str(LAB / "matchup.png"),
    "ram_dump": str(LAB / "ram.bin"),
    "sprite_addresses": ["0x880b38ac", "0x88335188"],
    "shadow_touched_unique": len(set(writes)),
    "shadow_touched_matching": int(sum(equal[y, x] for x, y in set(writes))),
    "interior_rect": [6, 41, 313, 240],
    "interior_pixels": int(equal[41:240, 6:313].size),
    "interior_matching": int(equal[41:240, 6:313].sum()),
    "interior_mismatches": [
        [int(x), int(y), int(b[y, x]), int(ref16[y, x])]
        for y, x in zip(*np.where(~equal))
        if y > 40 and 5 < x < 313
    ],
    "limitations": [
        "One pixel discrepancy at x201,y200; investigate shadow run interaction.",
        "Source stage border handling remains approximate.",
        "Oracle covers restored screen only, not all animation frames or camera positions.",
        "HUD intentionally absent from standalone replay.",
    ],
}
(verification_directory(ROOT) / "fighters-verification.json").write_text(
    json.dumps(report, indent=2) + "\n"
)
