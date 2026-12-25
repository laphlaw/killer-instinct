#!/usr/bin/env python3
"""Generate nintendo_logo3d_data.h for the real-time attract scene 76 logo.

Inputs
  --mesh    JSON written by blender_logo_mesh.py (extruded ring and letters)
  --poses   JSON written by fit_logo_poses.py (one pose per source picture)
  --frames  attract-frames.bin (KIVF); scene 76 supplies the chrome reflection
            map, the PRESENTS mask and the per-picture PRESENTS colors.
The committed copy is in platform/n64/assets/opening/.
"""

import argparse
import json
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from logo_frames import read_scene  # noqa: E402
from logo_raster import ORDER as FIT_ORDER, load, pivots, camera, project  # noqa: E402

# The registered mark (reg) is not fitted separately: it is part of the ring
# (same pivot, same per-picture offset, hidden with it), drawn after the rest.
ORDER = FIT_ORDER + ["reg"]
FOLLOWS = {"reg": "ring"}

SCALE = 8  # int16 vertex units per model unit
BATCH_VERTS = 68  # tiny3d vertex cache is 70; keep batches even
CHROME_W, CHROME_H = 64, 32
PRESENTS_W, PRESENTS_H = 128, 16
# The HD remake's framing of the same motion: deeper solids, a closer camera,
# and a view from slightly below that shows the ring's inner top wall.
DEPTH_SCALE = float(__import__("os").environ.get("LOGO3D_DEPTH", "1.6"))
DOLLY = float(__import__("os").environ.get("LOGO3D_DOLLY", "0.86"))
TILT = float(__import__("os").environ.get("LOGO3D_TILT", "-0.09"))
PRESENTS_FONT_INDEX = 0  # Avenir Next Bold
REFLECT_WHITE = float(__import__("os").environ.get("LOGO3D_REFLECT_WHITE", "0.40"))


def pack_normal(n):
    n = np.asarray(n, float)
    n = n / max(1e-9, np.linalg.norm(n))
    x = int(np.clip(round(n[0] * 15.5), -16, 15)) & 31
    y = int(np.clip(round(n[1] * 31.5), -32, 31)) & 63
    z = int(np.clip(round(n[2] * 15.5), -16, 15)) & 31
    return x << 11 | y << 5 | z


def vert_pairs(verts):
    """verts: list of (pos int16 x3, normal u16, rgba u32, st int16 x2)."""
    if len(verts) & 1:
        verts = verts + [verts[-1]]
    out = []
    for a, b in zip(verts[0::2], verts[1::2]):
        out.append(
            "{{%d,%d,%d},0x%04x,{%d,%d,%d},0x%04x,0x%08x,0x%08x,{%d,%d},{%d,%d}}"
            % (*a[0], a[1], *b[0], b[1], a[2], b[2], *a[3], *b[3])
        )
    return out


def batches_for(P, N, T):
    """Greedy split into vertex batches that fit the tiny3d cache."""
    result = []
    current = {}
    tris = []

    def flush():
        if tris:
            result.append((list(current), tris[:]))
        current.clear()
        tris.clear()

    for tri in T:
        new = [v for v in tri if v not in current]
        if len(current) + len(new) > BATCH_VERTS:
            flush()
            new = list(dict.fromkeys(tri))
        for v in new:
            current[v] = len(current)
        tris.append([current[v] for v in tri])
    flush()
    return result


def chrome_map(frames):
    """A clean brushed-steel sky for the logo's sloped sides, as RGBA16: soft
    vertical streaks of light, in the blues of the arcade movie's logo."""
    rng = np.random.default_rng(76)
    x = np.arange(CHROME_W)[None, :] / CHROME_W
    y = np.arange(CHROME_H)[:, None] / CHROME_H
    v = 0.34 + 0.16 * np.sin(2 * np.pi * y)
    for _ in range(4):
        c, w, a = rng.uniform(0, 1), rng.uniform(0.05, 0.11), rng.uniform(0.25, 0.55)
        d = (x - c + 0.5) % 1 - 0.5
        v = v + a * np.exp(-0.5 * (d / w) ** 2) * (
            0.65 + 0.35 * np.cos(2 * np.pi * (y - rng.uniform(0, 1)))
        )
    v = np.clip(v, 0, 1)
    stops = np.array([0, 0.38, 0.72, 1.0])
    colour = np.array(
        [(56, 89, 122), (100, 142, 198), (167, 220, 241), (222, 254, 246)], float
    )  # the arcade logo's blues
    out = np.stack([np.interp(v, stops, colour[:, k]) for k in range(3)], -1)
    r, g, b = ((out[..., k] * 31 / 255).round().astype(int) for k in range(3))
    return (r << 11 | g << 6 | b << 1 | 1).ravel()


def surface_colour(name, p, n, x0, x1):
    """Vertex colour: faces carry their own clean colour (alpha 0), sloped
    sides show the steel reflection (alpha 255). Colours read off the arcade
    movie's logo, allowing for the lighting's slight dimming."""
    if n[2] <= 0.75 * np.linalg.norm(n):
        return 0xFFFFFFFF
    if name in ("ring", "reg"):
        c = (183, 233, 255)
    else:
        t = np.clip(((p[0] - x0) / (x1 - x0) - 0.48) / 0.34, 0, 1)
        t = t * t * (3 - 2 * t)
        c = tuple(a + (b - a) * t for a, b in zip((150, 204, 249), (230, 255, 255)))
    r, g, b = (int(round(v)) for v in c)
    return r << 24 | g << 16 | b << 8


def presents_mask(frames, first=150, last=158):
    """Gold PRESENTS lettering while the camera is still: crop, mask, letter spans."""
    avg = frames[first : last + 1].astype(float).mean(0)
    region = avg[148:190]
    lum = region.max(-1)
    on = lum > 70
    ys, xs = np.nonzero(on)
    y0, y1, x0, x1 = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
    crop = lum[y0:y1, x0:x1]
    # The lettering is tightly spaced and blurred, so no column is empty.
    # Snap each even eighth to the darkest column mean within 3px.
    profile = crop.mean(0)
    width = crop.shape[1]
    cuts = []
    for k in range(1, 8):
        guess = int(round(k * width / 8))
        window = range(max(1, guess - 3), min(width - 1, guess + 4))
        cuts.append(min(window, key=lambda x: profile[x]))
    edges = [0] + sorted(cuts) + [crop.shape[1]]
    spans = list(zip(edges[:-1], edges[1:]))
    return crop, (x0, y0 + 148, x1, y1 + 148), spans


def back_project(cam, u, v):
    """Screen point to the z=0 logo plane."""
    d_cam = np.array([(u - cam["cx"]) / cam["f"], -(v - cam["cy"]) / cam["f"], -1.0])
    d = cam["R"].T @ d_cam
    t = -cam["t"][2] / d[2]
    return cam["t"] + t * d


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--mesh", type=Path, required=True)
    ap.add_argument("--poses", type=Path, required=True)
    ap.add_argument("--frames", type=Path, required=True)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--no-cull", action="store_true")
    a = ap.parse_args()

    model = load(a.mesh)
    pose = json.loads(a.poses.read_text())
    frames = read_scene(a.frames)
    assert len(frames) == 210 and len(pose["frames"]) == 210
    for part in model.values():
        part[0][:, 2] *= DEPTH_SCALE
    for f in pose["frames"]:
        f["cam"][1] += TILT
        f["cam"][3] *= DOLLY
    focal = 160 / np.tan(np.radians(pose["fov_x"]) / 2)
    fov_y = 2 * np.arctan(120 / focal)
    piv = pivots(model)
    for n, m in FOLLOWS.items():
        piv[n] = piv[m]

    lines = [
        "/* Generated by platform/n64/tools/logo3d/build_logo3d_data.py. Do not edit. */",
        "#pragma once",
        "#include <stdint.h>",
        "#include <t3d/t3d.h>",
        "",
    ]
    lines += [
        f"#define LOGO_SCALE {SCALE}.0f",
        f"#define LOGO_OBJECT_COUNT {len(ORDER)}",
        f"#define LOGO_FOV_Y {fov_y:.6f}f",
        "#define LOGO_NEAR 1.0f",
        "#define LOGO_FAR 6000.0f",
        "#define LOGO_AMBIENT 0xC8",
        "#define LOGO_KEY 0x70",
        "#define LOGO_KEY_DIR 0.25f,0.55f,0.80f",
        f"#define LOGO_CULL {'0' if a.no_cull else 'T3D_FLAG_CULL_BACK'}",
        f"#define LOGO_CHROME_W {CHROME_W}",
        f"#define LOGO_CHROME_H {CHROME_H}",
        f"#define LOGO_PRESENTS_W {PRESENTS_W}",
        f"#define LOGO_PRESENTS_H {PRESENTS_H}",
        "",
    ]
    lines += [
        "typedef struct { uint16_t pair, count, first_index, tri_count; } LogoBatch;",
        "typedef struct { uint16_t first_batch, batch_count; float pivot[3]; } LogoObject;",
        "typedef struct { float cam[6]; float object[LOGO_OBJECT_COUNT][3]; float scroll[2]; uint16_t hidden; } LogoPose;",
        "",
    ]

    verts, batches, indices, objects = [], [], [], []
    all_x = np.concatenate([model[n][0][:, 0] for n in ORDER])
    for name in ORDER:
        P, N, T = model[name]
        first = len(batches)
        for vlist, tris in batches_for(P, N, T):
            pair = len(verts) // 2
            for v in vlist:
                pos = tuple(int(round(c * SCALE)) for c in P[v])
                verts.append(
                    (
                        pos,
                        pack_normal(N[v]),
                        surface_colour(name, P[v], N[v], all_x.min(), all_x.max()),
                        (0, 0),
                    )
                )
            if len(verts) & 1:
                verts.append(verts[-1])
            batches.append((pair, len(vlist), len(indices), len(tris)))
            for t in tris:
                indices.extend(t)
        objects.append((first, len(batches) - first, piv[name]))
    lines.append(
        "static const T3DVertPacked logo_verts[] = {\n  " + ",\n  ".join(vert_pairs(verts)) + "\n};"
    )
    lines.append(
        "static const LogoBatch logo_batches[] = {"
        + ",".join("{%d,%d,%d,%d}" % b for b in batches)
        + "};"
    )
    lines.append("static const uint8_t logo_indices[] = {" + ",".join(map(str, indices)) + "};")
    lines.append(
        "static const LogoObject logo_objects[LOGO_OBJECT_COUNT] = {"
        + ",".join("{%d,%d,{%.4ff,%.4ff,%.4ff}}" % (f, c, *p) for f, c, p in objects)
        + "};"
    )

    poses = []
    for i in range(210):
        fr = pose["frames"][i]
        obj = [fr["objects"].get(FOLLOWS.get(n, n), [0, 0, 0]) for n in ORDER]
        scroll = fr.get("scroll", [0.0, 0.0])
        hidden = sum(
            1 << ORDER.index(n) for n in ORDER if FOLLOWS.get(n, n) in fr.get("hidden", [])
        )
        poses.append(
            "{{%s},{%s},{%.3ff,%.3ff},0x%x}"
            % (
                ",".join("%.6ff" % v for v in fr["cam"]),
                ",".join("{%.5ff,%.4ff,%.4ff}" % tuple(o) for o in obj),
                *scroll,
                hidden,
            )
        )
    lines.append("static const LogoPose logo_poses[210] = {\n  " + ",\n  ".join(poses) + "\n};")

    chrome = chrome_map(frames)
    # Faces that look at the camera reflect straight back and sample the map's
    # centre point. Centre on the 12x12 region whose share of near-white
    # texels is closest to REFLECT_WHITE. 0.40 measured best in Ares: the
    # still logo then shows 20% near-white chrome against the source's 23%.
    from scipy.ndimage import uniform_filter

    rgb = np.stack([(chrome >> 11) & 31, (chrome >> 6) & 31, (chrome >> 1) & 31], -1).reshape(
        CHROME_H, CHROME_W, 3
    )
    white = (rgb.min(-1) * 255 / 31 > 215).astype(float)
    share = uniform_filter(white, 12, mode="wrap")
    cy, cx = np.unravel_index(np.argmin(np.abs(share - REFLECT_WHITE)), share.shape)
    lines += [
        f"#define LOGO_REFLECT_S0 {cx + 0.5:.1f}f",
        f"#define LOGO_REFLECT_T0 {cy + 0.5:.1f}f",
    ]
    lines.append(
        "static const uint16_t logo_chrome[%d] __attribute__((aligned(16))) = {%s};"
        % (len(chrome), ",".join("0x%04x" % v for v in chrome))
    )

    # PRESENTS: texture, plane placement from the still camera, per-letter colors.
    crop, (x0, y0, x1, y1), spans = presents_mask(frames)
    from PIL import Image

    h, w = crop.shape
    tex = np.zeros((PRESENTS_H, PRESENTS_W))
    sx, sy = (PRESENTS_W - 2) / w, (PRESENTS_H - 2) / h
    # Clean lettering in a bold geometric face, fitted to the source's box.
    from PIL import ImageDraw, ImageFont

    font = ImageFont.truetype(
        "/System/Library/Fonts/Avenir Next.ttc", 120, index=PRESENTS_FONT_INDEX
    )
    big = Image.new("L", (1400, 220))
    ImageDraw.Draw(big).text((20, 20), "PRESENTS", font=font, fill=255)
    scaled = np.asarray(
        big.crop(big.getbbox()).resize((PRESENTS_W - 2, PRESENTS_H - 2), Image.LANCZOS)
    )
    tex[1:-1, 1:-1] = scaled
    lines.append(
        "static const uint8_t logo_presents[%d] __attribute__((aligned(16))) = {%s};"
        % (PRESENTS_W * PRESENTS_H, ",".join(str(int(v)) for v in tex.ravel()))
    )
    still = camera(pose["frames"][150]["cam"], focal)
    quads = []
    for s0, s1 in spans:
        u0, u1 = x0 + s0 - 0.5, x0 + s1 + 0.5
        corners = [(u0, y1 + 0.5), (u1, y1 + 0.5), (u1, y0 - 0.5), (u0, y0 - 0.5)]
        tc = [
            ((s0 - 0.5) * sx + 1, h * sy + 1),
            ((s1 + 0.5) * sx + 1, h * sy + 1),
            ((s1 + 0.5) * sx + 1, 1),
            ((s0 - 0.5) * sx + 1, 1),
        ]
        for (u, v), (s, t) in zip(corners, tc):
            p = back_project(still, u, v)
            quads.append(
                (
                    tuple(int(round(c * SCALE)) for c in p),
                    pack_normal((0, 0, 1)),
                    0xFFFFFFFF,
                    (int(round(s * 32)), int(round(t * 32))),
                )
            )
    letters = len(spans)
    lines.append(f"#define LOGO_PRESENTS_LETTERS {letters}")
    lines.append(
        "static const T3DVertPacked logo_presents_verts[] = {\n  "
        + ",\n  ".join(vert_pairs(quads))
        + "\n};"
    )

    levels = np.zeros((210, letters))
    for i in range(210):
        cam = camera(pose["frames"][i]["cam"], focal)
        for n in range(letters):
            q = np.array([[c / SCALE for c in quads[n * 4 + k][0]] for k in range(4)])
            uv, _ = project(q, cam)
            ua, ub = int(max(0, uv[:, 0].min())), int(min(320, np.ceil(uv[:, 0].max())))
            va, vb = int(max(0, uv[:, 1].min())), int(min(240, np.ceil(uv[:, 1].max())))
            px = (
                frames[i, va:vb, ua:ub].reshape(-1, 3).astype(float)
                if ub > ua and vb > va
                else np.zeros((0, 3))
            )
            # Yellow/green text: strongest pixels without the blue chrome.
            px = px[px[:, 2] < px[:, :2].max(1) + 20] if len(px) else px
            if len(px) < 4:
                continue
            top = px[np.argsort(px.max(1))[-max(4, len(px) // 6) :]].mean(0)
            r, g, b = top
            # PRESENTS is green, yellow, gold or white; reject chrome blue.
            if g < 40 or b > g + 10:
                continue
            levels[i, n] = min(1.0, max(r, g) / 150.0)
    # The source's letters come up one by one, then stay: keep that timing as
    # a clean rise to solid yellow.
    from scipy.ndimage import median_filter

    levels = np.maximum.accumulate(median_filter(levels, size=(5, 1), mode="nearest"), axis=0)
    colors = [
        "{"
        + ",".join("0x%08x" % (253 << 24 | 248 << 16 | 84 << 8 | int(v * 255)) for v in row)
        + "}"
        for row in levels
    ]
    lines.append(
        "static const uint32_t logo_presents_colors[210][LOGO_PRESENTS_LETTERS] = {\n  "
        + ",\n  ".join(colors)
        + "\n};"
    )
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text("\n".join(lines) + "\n")
    print(
        f"{a.output}: {len(verts)} verts, {len(indices) // 3} tris, {len(batches)} batches, {letters} PRESENTS letters"
    )


if __name__ == "__main__":
    main()
