#!/usr/bin/env python3
"""Bake recovered Chicago Rooftop surfaces onto a compact rooftop mesh."""

import argparse, json, math
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument(
    "--source",
    type=Path,
    required=True,
    help="JSON with mesh and palette from the recovered rooftop export",
)
p.add_argument("--output", type=Path, required=True)
a = p.parse_args()
data = json.loads(a.source.read_text())
mesh = data["mesh"]
palette = data["palette"]
vertices = mesh["vertices"]
textures = [[int(t[i : i + 4], 16) for i in range(0, len(t), 4)] for t in mesh["textures"]]


def bake(faces, axes, box, size):
    triangles = []
    for f in faces:
        for order in ([0, 1, 2], [0, 3, 2]):
            points = [vertices[f[2][i]] for i in order]
            triangles.append((f, order, [(v[axes[0]], v[axes[1]]) for v in points]))
    out = []
    for y in range(size):
        py = box[2] + (y + 0.5) / size * (box[3] - box[2])
        for x in range(size):
            px = box[0] + (x + 0.5) / size * (box[1] - box[0])
            word = 3171
            for f, order, points in triangles:
                (ax, ay), (bx, by), (cx, cy) = points
                det = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay)
                if abs(det) < 1e-9:
                    continue
                b = ((px - ax) * (cy - ay) - (cx - ax) * (py - ay)) / det
                c = ((bx - ax) * (py - ay) - (px - ax) * (by - ay)) / det
                weights = [1 - b - c, b, c]
                if min(weights) < -1e-6:
                    continue
                if f[0] == 1:
                    uv = [
                        math.floor(sum(weights[j] * f[3][order[j]][k] for j in range(3))) & 63
                        for k in range(2)
                    ]
                    word = textures[f[1]][uv[1] * 64 + uv[0]]
                elif f[0] == 2:
                    shade = math.floor(sum(weights[j] * f[4][order[j]] for j in range(3)))
                    word = palette[max(0, min(len(palette) - 1, 16 + 128 * f[1] + shade))]
                else:
                    word = f[1]
            out.append(word & 32767)
    return out


tiles = []
front = lambda depth: [
    f
    for f in mesh["faces"]
    if f[0] == 1 and all(abs(vertices[i][2] - depth) < 0.0001 for i in f[2])
]
tiles.append(bake(front(-2.4), (0, 1), (0.4, 2, 11, 14), 32))
tiles.append(bake(front(-2.8), (0, 1), (-0.4, 0.4, 11, 14), 32))
tiles.append(
    [palette[16 + 128 * 5 + round(15 - x * 14 / 31)] for y in range(32) for x in range(32)]
)
tiles.append([palette[16 + 128 * 6 + round(4 + y * 10 / 31)] for y in range(32) for x in range(32)])
tiles.append([palette[16 + 128 * 4 + round(12 - y * 8 / 31)] for y in range(32) for x in range(32)])
tiles.append([3171] * 1024)
quads = []


def quad(points, material):
    quads.append((points, material))


profile = [
    (-2.8, -2.8),
    (-2, -2.8),
    (-2, -2.4),
    (-0.4, -2.4),
    (-0.4, -2.8),
    (0.4, -2.8),
    (0.4, -2.4),
    (2, -2.4),
    (2, -2.8),
    (2.8, -2.8),
]


def upper(x, z):
    return [
        {-2.8: -2.48, -2: -2.32, -0.4: -0.08, 0.4: 0.08, 2: 2.32, 2.8: 2.48}[x],
        14.32,
        -2.48 if z == -2.8 else -2.4,
    ]


for side in range(4):

    def wall(points, material):
        for turn in range(side):
            points = [[-z, y, x] for x, y, z in points]
        quad(points, material)

    wall([[-2.8, 3, -2.8], [2.8, 3, -2.8], [2.8, 11, -2.8], [-2.8, 11, -2.8]], 9)
    for i, ((x, z), (xx, zz)) in enumerate(zip(profile, profile[1:])):
        material = 6 if x == xx else 5 if z == -2.8 else 4
        wall([[x, 11, z], [xx, 11, zz], [xx, 14, zz], [x, 14, z]], material)
        wall([[x, 14, z], [xx, 14, zz], upper(xx, zz), upper(x, z)], 7)
        if x != xx and z == -2.8:
            left, right = upper(x, z), upper(xx, zz)
            wall([left, right, [right[0], 14.32, -2.4], [left[0], 14.32, -2.4]], 9)
    wall([[-2.4, 14.32, -2.4], [2.4, 14.32, -2.4], [2.16, 14.4, -2.16], [-2.16, 14.4, -2.16]], 8)
# Preserve the original animated red strip outlines; the 32-color ramp is tiny.
for f in mesh["faces"]:
    if f[0] == 2 and f[1] == 20:
        order = [0, 1, 2, 3] if f[4][0] == 0 else [1, 0, 3, 2]
        quad([[round(v, 6) for v in vertices[f[2][i]]] for i in order], 10)
lines = [
    "#pragma once",
    "#include <stdint.h>",
    "/* Chicago Rooftop quads and 32x32 BGR555 wall tiles. Made once by",
    " * platform/n64/tools/build_chicago_rooftop_mesh.py and committed; the build",
    " * does not remake this file. */",
    "typedef struct {float point[4][3];unsigned tile;} KiChicagoRooftopQuad;",
    "static const KiChicagoRooftopQuad chicago_rooftop_mesh[] = {",
]
for points, tile in quads:
    lines.append(
        "    {{"
        + ",".join("{" + ",".join(f"{v:.6f}f" for v in p) + "}" for p in points)
        + "},"
        + str(tile)
        + "},"
    )
lines += ["};", "static const uint16_t chicago_rooftop_wall_tiles[6][1024] = {"]


def emit_tiles(textures, size):
    for tile in textures:
        lines.append("    {")
        for row in range(size):
            lines.append(
                "        " + ",".join(str(v) for v in tile[row * size : (row + 1) * size]) + ","
            )
        lines.append("    },")


emit_tiles(tiles, 32)
lines += ["};", ""]
a.output.write_text("\n".join(lines))
print("quads", len(quads), "triangles", len(quads) * 2, "texture_bytes", 2 * len(tiles) * 1024)
