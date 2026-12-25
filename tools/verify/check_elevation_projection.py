#!/usr/bin/env python3
"""Original 0x88019f44 floating projection against MAME Q16 telemetry."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from arcade_inputs import REFERENCE_DIR
from pathlib import Path
import csv, json, struct
import numpy as np

f = np.float32
RAM = REFERENCE_DIR / "native-milestone/ram.bin"
b = RAM.read_bytes()
get = lambda a: f(struct.unpack_from("<f", b, a)[0])
co, si = get(0x35E44), get(0x35E48)
cy, cz = get(0x35E34), get(0x35E38)


def project(x, y, cam):
    xx = f(f(x) * f(0.0000152)) - f(f(cam) * f(1 / 65536))
    yy = f(f(f(y) * f(0.0000152)) + f(3)) - cy
    zz = f(f(68608) * f(0.0000152)) - cz
    ycam = f(f(zz * si) + f(yy * co))
    depth = f(f(zz * co) - f(yy * si))
    scale = f(f(f(30) / depth) * f(65536))
    sx = f(f(f(xx * scale) * f(8)) + f(10485760))
    sy = f(f(8388608) - f(f(ycam * scale) * f(8)))
    return sx, sy


if __name__ == "__main__":
    summary = []
    for path in (REFERENCE_DIR / "native-milestone2/movement").glob("*jump*.csv"):
        if "actors" in path.name:
            continue
        n = 0
        maxerr = 0
        bad = 0
        examples = []
        for row in csv.DictReader(path.open()):
            for p in (1, 2):
                v = {k: int(v) for k, v in row.items()}
                sx, sy = project(v[f"p{p}_x"], v[f"p{p}_y"], v["cam_x"])
                dx = float(sx) - v[f"p{p}_sx"]
                dy = float(sy) - v[f"p{p}_sy"]
                maxerr = max(maxerr, abs(dx), abs(dy))
                n += 1
                if abs(dx) > 0.5 or abs(dy) > 0.5:
                    bad += 1
                    if len(examples) < 2:
                        examples.append([v["tick"], p, dx, dy, float(sx), float(sy)])
        summary.append(
            {
                "trial": path.name,
                "samples": n,
                "max_q16_error": maxerr,
                "bad": bad,
                "examples": examples,
            }
        )
    print(json.dumps(summary, indent=2))
