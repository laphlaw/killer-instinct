#!/usr/bin/env python3
"""Compare optimized rooftop clipping with the retained scalar clipper."""

import argparse
import subprocess
from pathlib import Path

from workspace import ROOT

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--output", type=Path, required=True)
a = p.parse_args()
out = a.output.resolve()
out.mkdir(parents=True, exist_ok=False)
source = (ROOT / "platform/n64/src/arenas/projected/projected_rdp.c").read_text()
start = source.index("typedef struct {\n    float x, y, z, u, v;\n} DesertRooftopFloorVertex;")
end = source.index("static DesertRooftopCamera desert_rooftop_camera(", start)
(out / "rooftop-clip-candidate.h").write_text(source[start:end])
subprocess.run(
    [
        "cc",
        "-O2",
        "-g",
        "-fno-fast-math",
        "-frounding-math",
        "-ffp-contract=off",
        "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all",
        "-I" + str(out),
        "-I" + str(ROOT),
        str(ROOT / "platform/n64/tests/host/rooftop_clip.c"),
        "-o",
        str(out / "check"),
    ],
    check=True,
)
subprocess.run([str(out / "check")], check=True)
