#!/usr/bin/env python3
"""Generate ki_logo3d_data.h for the real-time attract scene 85.

Inputs
  --mesh    JSON from blender_ki_mesh.py (the Killer Instinct logo)
  --frames  attract-frames.bin; scene 85 supplies the chrome's reflection
            map and the timing and colour of the burst of light.
The committed copy is in platform/n64/assets/opening/.

The motion is designed after the source's beats rather than fitted to it
(146 pictures, two ticks each):
  0..62   the camera starts at the K's chrome surface and pulls back to the
          final framing while the K and the I rock back and up to face it
          (TURN, read off the source)
  60..90  the K and I drift left to their places while ILLER and NSTINCT
          slide out of their right edges, left to right, as measured from
          the source (ENTRANCE)
  90..    the source's glow around the finished logo (baked_glow), with its
          burst of cyan light from 92 to 136
The final framing matches the source's last picture: the model is laid out
in its pixels, seen straight on at the distance where one model unit is one
pixel.
"""

import argparse
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_logo3d_data import pack_normal, vert_pairs, batches_for  # noqa: E402
from logo_frames import read_scene  # noqa: E402
from logo_raster import load  # noqa: E402

SCENE = 5  # attract scene index of source scene 85
PICTURES = 146
SCALE = 4
FOV_Y = 0.60  # radians
FINAL_DIST = 120.0 / np.tan(FOV_Y / 2)
FINAL_TARGET = (
    160.0,
    240.0 - 120.0,
)  # the screen centre, so the model lands on the source's pixels
START_DIST = 12.0  # right at the K's stem, which starts centred (see SLIDE)
STEM_MIDDLE_Y = 240.0 - 136.0  # the stem's middle (rows 118.6..153.6)
# The K and the I start near the middle and slide apart to their places as
# the camera pulls back (the source keeps both in view while they are big):
# world x offsets at the start, eased out with the pull-back.
SLIDE = {
    "K": (115.6, 0.7),
    "I": (60.0, 1.5),
}  # offset, falloff power (the K's stem starts centred under the camera)
PULL_END = 60
PULL_HOLD = 4
# How the K and the I turn, read off the source picture by picture: each
# rocks back about a horizontal axis through its middle (tip, degrees; 90 is
# edge-on) and back up to face the camera, leaning sideways as it goes (roll,
# degrees, counterclockwise positive). The K goes edge-on at picture 36; the
# I mostly leans clockwise, to lie nearly flat (75 degrees) around 40,
# tipping back only about 40. Both face the
# camera by 60..64. Pictures between are interpolated.
TURN = {
    "K": {
        "tip": {
            0: 0,
            16: 10,
            24: 30,
            28: 55,
            32: 72,
            36: 90,
            40: 78,
            44: 60,
            48: 45,
            52: 30,
            56: 15,
            60: 5,
            64: 0,
        },
        "roll": {0: 0, 16: 15, 24: 20, 32: 15, 40: 8, 48: -5, 56: -8, 64: 0},
    },
    "I": {
        "tip": {
            0: 0,
            20: 10,
            24: 15,
            28: 25,
            32: 30,
            36: 35,
            40: 40,
            44: 40,
            48: 35,
            52: 30,
            56: 20,
            60: 10,
            64: 0,
        },
        "roll": {
            0: 0,
            24: -10,
            28: -25,
            32: -45,
            36: -65,
            40: -75,
            44: -72,
            48: -55,
            52: -35,
            56: -25,
            60: -10,
            64: 0,
        },
    },
}


def table(points, p):
    keys = sorted(points)
    return float(np.interp(p, keys, [points[k] for k in keys]))


ENV = 64  # reflection sphere map size (I8, 4 KB)
CHROME_DARK, CHROME_LIGHT = (
    (6, 26, 150),
    (205, 232, 255),
)  # the map's black and white, as colours: deep blue to white
GLOW_FROM = 90  # the words are fully out
GLOW_W, GLOW_H = 40, 30  # the wide light, per picture
HUG_W, HUG_H = 128, 30  # the light hugging the letters, one TMEM load
HUG_BOX = (16, 100, 288, 72)  # its place on screen: x, y, width, height
GLOW_UNLIT, GLOW_LIT = 85.0, 232.0  # the letters' mean green with no heat and with full heat
GLOW_RGB = (80, 220, 245)
ORDER_FIXED = ["K", "I"]


# The words' entrance, measured from the source picture by picture: the K's
# and the I's left edges (columns) as they drift left to their places, and
# the share of each word that has slid out of its capital's right edge (from
# NSTINCT's right end against the I's). Pictures between are interpolated;
# before 60 the capitals hold their picture-60 offsets on top of SLIDE.
ENTRANCE = {  # picture: (K left, I left, share out)
    60: (67, 168, 0.0),
    64: (71, 170, 0.0),
    68: (74, 169, 0.0),
    70: (75, 168, 0.0),
    72: (74, 166, 0.09),
    74: (71, 164, 0.13),
    76: (67, 163, 0.22),
    78: (62, 161, 0.35),
    80: (57, 159, 0.49),
    82: (53, 158, 0.64),
    84: (47, 156, 0.78),
    86: (43, 155, 0.89),
    88: (42, 155, 0.975),
    90: (41, 154, 1.0),
}
K_FINAL_LEFT, I_FINAL_LEFT = 41, 154  # the source's settled left edges
# A word comes out of its capital (the clip line, in final picture
# columns): ILLER out of the K, NSTINCT out of the I's right edge. Its right
# end starts at that line and travels to its final place.
WORD = {
    "iller": ("K", 49.4, 141.5),
    "nstinct": ("I", 165.5, 289.9),
}  # capital, clip edge, word's final right end
# ILLER is clipped at the K's stem, not its far edge: it sits behind the K,
# which hides it except through the notch, as in the source.


def entrance(p):
    keys = sorted(ENTRANCE)
    p = min(max(p, keys[0]), keys[-1])
    k1 = next(k for k in keys if k >= p)
    k0 = max(k for k in keys if k <= p)
    t = 0.0 if k1 == k0 else (p - k0) / (k1 - k0)
    a, b = np.array(ENTRANCE[k0], float), np.array(ENTRANCE[k1], float)
    kl, il, share = a + (b - a) * t
    return kl - K_FINAL_LEFT, il - I_FINAL_LEFT, share


def smooth(u):
    u = np.clip(u, 0, 1)
    return u * u * (3 - 2 * u)


def poses(names):
    """Per picture: camera (yaw, pitch, roll, distance, target x, y) and per
    object (tip, scale, x offset, roll)."""
    out = []
    letters = [n for n in names if n not in ORDER_FIXED]
    for p in range(PICTURES):
        # Held at the chrome's surface for the first pictures (the source's
        # screen stays filled until about picture 6), then pulling back.
        u = min(1.0, max(0.0, p - PULL_HOLD) / (PULL_END - PULL_HOLD))
        # Pull-back measured from the source's apparent size: about 30% of the
        # way out (geometrically) at picture 12, 56% at 24, 79% at 36, done by 60.
        e = 1 - (1 - u) ** 1.6
        dist = START_DIST * (FINAL_DIST / START_DIST) ** e
        # The camera starts aimed at the middle of the K's stem, so its chrome
        # fills the whole screen, and eases to the final framing as it pulls back.
        ty = FINAL_TARGET[1] + (STEM_MIDDLE_Y - FINAL_TARGET[1]) * (1 - e)
        cam = [0.0, 0.0, 0.0, dist, FINAL_TARGET[0], ty]
        objs = {}
        kdx, idx_, share = entrance(p)
        cap = {"K": kdx, "I": idx_}
        for n in ORDER_FIXED:
            off, power = SLIDE[n]
            # The measured entrance offsets fade in with the pull-back, so at
            # the start the camera is still right at the K's stem.
            objs[n] = (
                np.radians(table(TURN[n]["tip"], p)),
                1.0,
                off * (1 - e) ** power + cap[n] * e,
                np.radians(table(TURN[n]["roll"], p)),
            )
        # Each word slides out of its capital's right edge, left to right,
        # its right end leading (clipped at that edge by the renderer).
        clips = {}
        for word, (capital, edge, final_right) in WORD.items():
            right = edge + cap[capital] + share * (final_right - edge)
            clips[word] = edge + cap[capital]
            for n in letters:
                if n.startswith(word):
                    objs[n] = (0.0, 1.0 if share > 0 else 0.0, right - final_right, 0.0)
        out.append((cam, objs, clips))
    return out


def burst(frames):
    """Per picture: strength 0..255 of the burst of light, from how much
    brighter the source is than its settled last picture."""
    base = frames[-1].max(2).astype(float)
    g = np.array([np.clip(f.max(2) - base, 0, None).mean() for f in frames.astype(float)])
    g[:88] = 0  # the flicker before the burst is the letters arriving
    return np.clip(g / 112.9 * 255, 0, 255)


def env_map(frames):
    """The chrome's reflection map: a 64x64 greyscale sphere map (I8) of the
    sky the source's chrome reflects. The renderer works out a reflection
    direction per vertex and looks it up here, and the combiner turns the
    grey into the source's deep blue through white.

    The sky is the source's own first picture (the camera right against the
    chrome, its whole screen the reflected clouds), wrapped round the viewer
    once as a panorama, brightened above the horizon (white sky) and darkened
    below (deep blue), and streaked along the horizontal like the source's
    reflections."""
    from scipy.ndimage import gaussian_filter

    sky = frames[0].astype(float).mean(2) / 255.0
    sky = gaussian_filter(sky, (2, 10))  # horizontal streaks
    sky = (sky - sky.min()) / (sky.max() - sky.min() + 1e-6)
    n = ENV
    t, s = np.mgrid[0:n, 0:n] + 0.5
    hs, ht = (s - n / 2) / (n / 2), (t - n / 2) / (n / 2)  # sphere-map coordinates, -1..1
    # Beyond the sphere's rim, continue its edge colours outward (the
    # renderer magnifies reflections, so lookups can land outside the disc).
    rad = np.hypot(hs, ht)
    over = rad > 0.995
    hs = np.where(over, hs / rad * 0.995, hs)
    ht = np.where(over, ht / rad * 0.995, ht)
    inside = np.ones_like(hs, bool)
    hz = np.sqrt(np.clip(1 - hs**2 - ht**2, 0, 1))
    h = np.stack([hs, -ht, hz], -1)  # half vector between the reflection and the view axis
    r = 2 * hz[..., None] * h - np.array(
        [0, 0, 1.0]
    )  # reflection direction (world, +z toward the viewer)
    az = np.arctan2(r[..., 0], r[..., 2])  # 0: straight back toward the viewer
    el = np.arcsin(np.clip(r[..., 1], -1, 1))
    x = np.clip(
        (az / np.pi * 0.5 + 0.5) * 319, 0, 319
    )  # the picture wrapped once round, centred straight ahead
    y = np.clip((0.75 - el / (np.pi / 2) * 0.75) / 1.5 * 239, 0, 239)
    clouds = sky[y.astype(int), x.astype(int)]
    v = np.clip(0.5 + 0.3 * np.tanh(2.2 * r[..., 1]) + 1.1 * (clouds - 0.5), 0, 1)
    v = np.where(inside, v, 0.2)
    return (v * 255).astype(np.uint8).ravel()


def baked_glow(frames):
    """The source's glow once the words are out, pictures GLOW_FROM on. The
    letters no longer move, so its shape can be taken from the source: a soft
    picture per source picture for the wide light, and one sharper picture of
    the light hugging the letters, with a strength per picture. Each picture
    also gets two colours: the glow's colour where faint and where bright."""
    from scipy.ndimage import binary_dilation, distance_transform_edt, gaussian_filter, zoom

    letters = binary_dilation(frames[-1].max(2) > 120, iterations=1)
    near = distance_transform_edt(letters, return_distances=False, return_indices=True)
    pics = frames[GLOW_FROM:].astype(float)
    filled = np.stack([np.stack([f[..., c][near[0], near[1]] for c in range(3)], -1) for f in pics])
    green = (
        filled.max(-1) / 255.0
    )  # the brightest channel, so no colour needs more than full strength
    wide, residual = [], []
    for g in green:
        soft = gaussian_filter(g, 3.5)
        small = zoom(soft, (GLOW_H / 240.0, GLOW_W / 320.0), order=1)
        wide.append(np.clip(small, 0, 1))
        back = zoom(small, (240.0 / GLOW_H, 320.0 / GLOW_W), order=1)[:240, :320]
        residual.append(np.clip(g - back, 0, 1))
    wide, residual = np.array(wide), np.array(residual)
    x0, y0 = HUG_BOX[0], HUG_BOX[1]
    crop = residual[:, y0 : y0 + HUG_BOX[3], x0 : x0 + HUG_BOX[2]]
    template = gaussian_filter(crop.mean(0), 0.8)
    template /= max(template.max(), 1e-3)
    strength = np.clip((crop * template).sum((1, 2)) / (template * template).sum(), 0, 1)
    hug = zoom(template, (HUG_H / HUG_BOX[3], HUG_W / HUG_BOX[2]), order=1)
    colours = []
    outside = ~letters
    for f, g in zip(pics, green):
        t = g[outside]
        A = np.c_[t, t * t]
        row = []
        for c in range(3):
            a, b = np.linalg.lstsq(A, f[..., c][outside], rcond=None)[0]
            row += [a, a + b]
        colours.append(row)
    colours = np.clip(np.array(colours), 0, 255)
    # How lit the letters themselves are: the glow runs over them in the source.
    inside = frames[-1].max(2) > 120
    heat = np.clip((pics[..., 1][:, inside].mean(1) - GLOW_UNLIT) / (GLOW_LIT - GLOW_UNLIT), 0, 1)
    return (
        (wide * 255).astype(np.uint8),
        (np.clip(hug, 0, 1) * 255).astype(np.uint8),
        (strength * 255).astype(np.uint8),
        colours.astype(np.uint8),
        (heat * 255).astype(np.uint8),
    )


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--mesh", type=Path, required=True)
    ap.add_argument("--frames", type=Path, required=True)
    ap.add_argument("--output", type=Path, required=True)
    a = ap.parse_args()
    model = load(a.mesh)
    frames = read_scene(a.frames, SCENE)
    assert len(frames) == PICTURES
    names = ORDER_FIXED + sorted(n for n in model if n not in ORDER_FIXED)
    pivots = {n: (model[n][0].min(0) + model[n][0].max(0)) / 2 for n in names}

    lines = [
        "/* Generated by platform/n64/tools/logo3d/build_ki_data.py. Do not edit. */",
        "#pragma once",
        "#include <stdint.h>",
        "#include <t3d/t3d.h>",
        "",
        f"#define KI_SCALE {SCALE}.0f",
        f"#define KI_OBJECT_COUNT {len(names)}",
        f"#define KI_FOV_Y {FOV_Y:.6f}f",
        "#define KI_NEAR 2.0f",
        "#define KI_FAR 1500.0f",
        f"#define KI_ENV {ENV}",
        "#define KI_GLOW_RGB %d, %d, %d" % GLOW_RGB,
        "#define KI_ILLER_FIRST %d  /* objects of ILLER, then NSTINCT (KI_WORD_LEN each) */"
        % names.index("iller_0"),
        "#define KI_NSTINCT_FIRST %d" % names.index("nstinct_0"),
        "",
        "typedef struct { uint16_t pair, count, first_index, tri_count; } KiBatch;",
        "typedef struct { uint16_t first_batch, batch_count; float pivot[3]; } KiObject;",
        "typedef struct { float cam[6]; float tip[KI_OBJECT_COUNT]; float roll[KI_OBJECT_COUNT]; float scale[KI_OBJECT_COUNT]; float dx[KI_OBJECT_COUNT]; float clip[2]; uint8_t burst; } KiPose;  /* clip: ILLER, NSTINCT left edges (final-picture columns) */",
        "",
    ]
    verts, batches, indices, objects = [], [], [], []
    for n in names:
        P, N, T = model[n]
        T = (
            T[N[T][:, :, 2].mean(1) > -0.95] if n not in ORDER_FIXED else T
        )  # letters never show their backs
        first = len(batches)
        for vlist, tris in batches_for(P, N, T):
            pair = len(verts) // 2
            for v in vlist:
                pos = tuple(int(round(c * SCALE)) for c in P[v])
                verts.append((pos, pack_normal(N[v]), 0xFFFFFFFF, (0, 0)))
            if len(verts) & 1:
                verts.append(verts[-1])
            batches.append((pair, len(vlist), len(indices), len(tris)))
            for t in tris:
                indices.extend(t)
        objects.append((first, len(batches) - first, pivots[n] * SCALE))
    lines.append(
        "static const T3DVertPacked ki_verts[] = {\n  " + ",\n  ".join(vert_pairs(verts)) + "\n};"
    )
    lines.append(
        "static const KiBatch ki_batches[] = {"
        + ",".join("{%d,%d,%d,%d}" % b for b in batches)
        + "};"
    )
    lines.append("static const uint8_t ki_indices[] = {" + ",".join(map(str, indices)) + "};")
    lines.append(
        "static const KiObject ki_objects[KI_OBJECT_COUNT] = {"
        + ",".join("{%d,%d,{%.2ff,%.2ff,%.2ff}}" % (f, c, *p) for f, c, p in objects)
        + "};"
    )
    b = burst(frames)
    rows = []
    for p, (cam, objs, clips) in enumerate(poses(names)):
        rows.append(
            "{{%s},{%s},{%s},{%s},{%s},{%.2ff,%.2ff},%d}"
            % (
                ",".join("%.5ff" % v for v in cam),
                ",".join("%.4ff" % objs[n][0] for n in names),
                ",".join("%.4ff" % objs[n][3] for n in names),
                ",".join("%.4ff" % objs[n][1] for n in names),
                ",".join("%.2ff" % objs[n][2] for n in names),
                clips["iller"],
                clips["nstinct"],
                int(b[p]),
            )
        )
    lines.append("static const KiPose ki_poses[%d] = {\n  %s\n};" % (PICTURES, ",\n  ".join(rows)))
    lines.append("#define KI_CHROME_DARK %d, %d, %d" % CHROME_DARK)
    lines.append("#define KI_CHROME_LIGHT %d, %d, %d" % CHROME_LIGHT)
    lines.append(
        "static const uint8_t ki_env[%d] __attribute__((aligned(16))) = {%s};"
        % (ENV * ENV, ",".join(map(str, env_map(frames))))
    )
    wide, hug, strength, colours, heat = baked_glow(frames)
    lines.append(
        "#define KI_GLOW_FROM %d\n#define KI_GLOW_COUNT %d\n#define KI_GLOW_W %d\n#define KI_GLOW_H %d"
        % (GLOW_FROM, len(wide), GLOW_W, GLOW_H)
    )
    lines.append(
        "#define KI_HUG_W %d\n#define KI_HUG_H %d\n#define KI_HUG_X %d\n#define KI_HUG_Y %d\n#define KI_HUG_SCALE_X %.4ff\n#define KI_HUG_SCALE_Y %.4ff"
        % (HUG_W, HUG_H, HUG_BOX[0], HUG_BOX[1], HUG_BOX[2] / HUG_W, HUG_BOX[3] / HUG_H)
    )
    lines.append(
        "static const uint8_t ki_glow_wide[KI_GLOW_COUNT][KI_GLOW_W * KI_GLOW_H] __attribute__((aligned(16))) = {%s};"
        % ",".join("{" + ",".join(map(str, w.ravel())) + "}" for w in wide)
    )
    lines.append(
        "static const uint8_t ki_glow_hug[KI_HUG_W * KI_HUG_H] __attribute__((aligned(16))) = {%s};"
        % ",".join(map(str, hug.ravel()))
    )
    lines.append(
        "static const uint8_t ki_glow_strength[KI_GLOW_COUNT] = {%s};"
        % ",".join(map(str, strength))
    )
    lines.append(
        "static const uint8_t ki_glow_heat[KI_GLOW_COUNT] = {%s};" % ",".join(map(str, heat))
    )
    lines.append(
        "static const uint8_t ki_glow_colour[KI_GLOW_COUNT][6] = {%s};  /* faint r, bright r, faint g, bright g, faint b, bright b */"
        % ",".join("{" + ",".join(map(str, c)) + "}" for c in colours)
    )
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text("\n".join(lines) + "\n")
    print(
        f"{a.output}: {len(verts)} verts, {len(indices) // 3} tris, {len(batches)} batches, {len(names)} objects"
    )


if __name__ == "__main__":
    main()
