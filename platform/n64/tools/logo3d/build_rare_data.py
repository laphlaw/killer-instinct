#!/usr/bin/env python3
"""Recreate attract scene 77, the spinning Rareware badge, for the N64.

Every number here was measured on the source movie (attract-frames.bin,
scene index 1, 126 pictures); the header holds no source pixels.

  shape  --frames F --output shape.json
         The badge's proportions in picture 0, where it faces the camera:
         the slab, the rim, the panel, the R (lines and arcs fitted to the
         picture) and the box of the RAREWARE lettering.
  poses  --frames F --shape shape.json --output poses.json [--fov 0.55]
         The badge's pose in each picture, fitted to its silhouette, then
         smoothed; the flash's strength per picture; the source's gold and
         navy colour ramps; the rim's colour by the way it faces.
  data   --mesh mesh.json --shape shape.json --poses poses.json
         --output rare_logo3d_data.h
         The renderer's data: mesh batches, poses, reflection maps, the
         lettering and the glow.

The mesh comes from blender_rare_mesh.py, given shape.json.
"""

import argparse
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage as nd
from scipy.interpolate import UnivariateSpline
from scipy.optimize import minimize

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_logo3d_data import batches_for, pack_normal, vert_pairs  # noqa: E402
from logo_frames import read_scene  # noqa: E402

SCENE, PICTURES = 1, 126
TURNS = 100  # the fit's first guess: two turns in about this many pictures
SETTLE = 99  # the last picture before the flash; then the badge is at rest
SMALL = 60  # px tall: below this the outline no longer tells the angles
EASE = 2.0  # pictures: the spin and the flight brake evenly to a stop
MOMENTS = 16.0  # weight of the outline's moments when the badge is small
SCALE = 4  # int16 vertex units per model pixel
ENV = 32  # reflection maps, RGBA16
GLOW_W, GLOW_H, GLOW_INNER = 32, 40, 0.62
TEXT_W, TEXT_H = 128, 16
FONT = "/System/Library/Fonts/HelveticaNeue.ttc"
FONT_INDEX = 10  # Helvetica Neue Medium
SS = 3
# The renderer's lights: an ambient and a key from the right, above and in
# front (toward the light, view space). The rim's map is made for them.
AMBIENT = (122, 120, 118)
KEY = (182, 178, 172)
KEY_DIR = (0.60, 0.30, 0.74)
RIM_GAIN = 0.6  # rim map: texture offset from the centre per unit of normal


# ---------------------------------------------------------------- shape


def crossings(field, cx, cy, level, rmax, first, n=720):
    """Sub-pixel points where field crosses level along rays from (cx, cy):
    the first crossing outward (into the rim) or the last (the outline)."""
    rs = np.arange(0, rmax, 0.1)
    pts = []
    for t in np.linspace(0, 2 * np.pi, n, endpoint=False):
        xs, ys = cx + rs * np.cos(t), cy - rs * np.sin(t)
        v = nd.map_coordinates(field, [ys, xs], order=1)
        hits = np.nonzero((v[:-1] > level) != (v[1:] > level))[0]
        if not len(hits):
            continue
        k = hits[0] if first else hits[-1]
        r = rs[k] + (v[k] - level) / (v[k] - v[k + 1]) * 0.1
        pts.append((cx + r * np.cos(t), cy - r * np.sin(t)))
    return np.array(pts)


def fit_rounded(pts, p0):
    """Least-squares rounded rectangle (cx, cy, hw, hh, radius) through the
    points, by its signed distance."""

    def sdf(p):
        cx, cy, hw, hh, rad = p
        qx = np.abs(pts[:, 0] - cx) - (hw - rad)
        qy = np.abs(pts[:, 1] - cy) - (hh - rad)
        out = np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0)
        return out - rad

    p = minimize(
        lambda q: np.mean(sdf(q) ** 2),
        p0,
        method="Nelder-Mead",
        options=dict(maxiter=4000, xatol=1e-3, fatol=1e-6),
    ).x
    return p, float(np.sqrt(np.mean(sdf(p) ** 2)))


def arc(cx, cy, rx, ry, a0, a1, n):
    t = np.linspace(a0, a1, n)
    return list(zip(cx + rx * np.cos(t), cy + ry * np.sin(t)))


def r_outline(p, n=10):
    """The R in picture coordinates (y down): a top bar whose left end is cut
    by a half circle and whose right end is a half ellipse, and a slanted leg."""
    yt, ym, yf, xn, xb, rbx, xr, dx = p
    rn, cyn = (ym - yt) / 2, (yt + ym) / 2
    pts = [(xn, yt), (xb, yt)]
    pts += arc(xb, cyn, rbx, rn, -np.pi / 2, np.pi / 2, n)[1:]
    pts += [(xr, ym), (xr + dx, yf), (xn + dx, yf), (xn, ym)]
    pts += arc(xn, cyn, rn, rn, np.pi / 2, -np.pi / 2, n)[1:-1]
    return pts


def poly_mask(polys, shape=(240, 320)):
    im = Image.new("L", (shape[1] * 4, shape[0] * 4), 0)
    d = ImageDraw.Draw(im)
    for poly in polys:
        d.polygon([(x * 4, y * 4) for x, y in poly], fill=255)
    return np.asarray(im.resize((shape[1], shape[0]), Image.BOX), float) / 255


def shape_cmd(a):
    f = read_scene(a.frames, SCENE)[0].astype(float)
    r, b = f[..., 0], f[..., 2]
    gold = (((r - b) > 30) & (r > 60)) | (f.min(2) > 140)
    lum = f.max(2)
    badge = nd.binary_fill_holes(lum > 40)
    ys, xs = np.nonzero(badge)
    cx, cy = (xs.min() + xs.max()) / 2, (ys.min() + ys.max()) / 2
    # The slab: its outline, to a fraction of a pixel, and a rounded
    # rectangle fitted through it. The dark panel is filled in first.
    field = nd.gaussian_filter(np.where(badge, np.maximum(lum, 60), lum), 0.4)
    (cx, cy, hw, hh, rad), err = fit_rounded(
        crossings(field, cx, cy, 30, 120, False), [cx, cy, 65, 85, 20]
    )
    # The panel: inside the rim, the gold region joined to the outline.
    lab, n = nd.label(gold)
    outline = badge & ~nd.binary_erosion(badge)
    counts = np.bincount(lab[outline], minlength=n + 1)
    counts[0] = 0
    rim = nd.binary_closing(lab == counts.argmax(), iterations=1)
    hole = nd.binary_opening(badge & ~rim, iterations=1)
    lab2, n2 = nd.label(hole)
    panel = nd.binary_fill_holes(lab2 == 1 + np.argmax(nd.sum(hole, lab2, range(1, n2 + 1))))
    (_, pcy, phw, phh, prad), perr = fit_rounded(
        crossings(nd.gaussian_filter(rim.astype(float), 0.6), cx, cy, 0.5, 100, True),
        [cx, cy, hw - 10, hh - 9, 15],
    )
    # The R, fitted within the panel.
    win = (slice(40, 165), slice(104, 216))
    target = (((r - b) > 35) | (r > 150))[win].astype(float)
    p0 = np.array([51.6, 98.5, 159, 118.5, 168, 16, 166, 40])
    p = minimize(
        lambda q: np.abs(poly_mask([r_outline(q, 24)])[win] - target).sum(),
        p0,
        method="Nelder-Mead",
        options=dict(maxiter=4000, xatol=0.01, fatol=0.01),
    ).x
    # The lettering: bright gold below the R, well inside the panel.
    inner = nd.binary_erosion(panel, iterations=3)
    below = np.zeros_like(inner)
    below[int(p[2]) + 4 :] = True
    ty, tx = np.nonzero(gold & (r > 110) & inner & below)
    text = [int(tx.min()), int(ty.min()), int(tx.max()) + 1, int(ty.max()) + 1]

    def model(x, y):
        return [round(float(x - cx), 3), round(float(cy - y), 3)]

    outline_pts = [model(x, y) for x, y in r_outline(p)]
    # counter-clockwise in model space (y up)
    area = sum(
        x0 * y1 - x1 * y0
        for (x0, y0), (x1, y1) in zip(outline_pts, outline_pts[1:] + outline_pts[:1])
    )
    if area < 0:
        outline_pts.reverse()
    out = dict(
        hw=round(float(hw), 2),
        hh=round(float(hh), 2),
        rad=round(float(rad), 2),
        panel_hw=round(float(phw), 2),
        panel_hh=round(float(phh), 2),
        panel_rad=round(float(prad), 2),
        panel_dy=round(float(cy - pcy), 2),
        edge=3.0,
        half_thick=5.0,
        rim_out_z=2.6,
        rim_in_z=5.0,
        chamfer=0.3,
        panel_z=2.4,
        R=dict(outline=outline_pts, height=1.4, params=[round(float(v), 3) for v in p]),
        text=[*model(text[0], text[3]), *model(text[2], text[1])],
    )
    Path(a.output).write_text(json.dumps(out, indent=1) + "\n")
    print(f"rounded-rectangle fits: outline {err:.2f} px rms, panel {perr:.2f} px rms")
    print(
        f"{a.output}: badge {2 * hw:.1f} x {2 * hh:.1f} r {rad:.1f}, panel {2 * phw:.1f} x "
        f"{2 * phh:.1f} r {prad:.1f}, lettering {text}"
    )


# ---------------------------------------------------------------- poses


class Silhouette:
    """The slab's outline seen in perspective: a convex hull of its rings."""

    def __init__(self, shape, fov):
        self.F = 120 / np.tan(fov / 2)
        hw, hh, rad, e, ht = (shape[k] for k in ("hw", "hh", "rad", "edge", "half_thick"))
        c, dy = shape["chamfer"], shape["panel_dy"]
        # (half width, half height, corner radius, y offset, z), as the mesh
        outlines = [
            (hw, hh, rad, 0, -(ht - e)),
            (hw - 0.4 * e, hh - 0.4 * e, rad - 0.4 * e, 0, -(ht - 0.3 * e)),
            (hw - e, hh - e, rad - e, 0, -ht),
            (hw, hh, rad, 0, shape["rim_out_z"]),
            (
                shape["panel_hw"] + c,
                shape["panel_hh"] + c,
                shape["panel_rad"] + c,
                dy,
                shape["rim_in_z"],
            ),
        ]
        rings = []
        for ow, oh, orad, oy, z in outlines:
            for qx, qy, a0 in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)):
                for t in np.radians(np.linspace(a0, a0 + 90, 7)):
                    rings.append(
                        (
                            qx * (ow - orad) + orad * np.cos(t),
                            qy * (oh - orad) + oy + orad * np.sin(t),
                            z,
                        )
                    )
        self.model = np.array(rings)

    def project(self, p):
        x, y, z, yaw, pitch, roll = p
        w = self.model @ rotation(yaw, pitch, roll).T + np.array([x, y, z])
        depth = self.F - w[:, 2]
        return np.c_[160 + self.F * w[:, 0] / depth, 120 - self.F * w[:, 1] / depth]

    def raster(self, p, box):
        x0, y0, x1, y1 = box
        im = Image.new("L", ((x1 - x0) * SS, (y1 - y0) * SS), 0)
        ImageDraw.Draw(im).polygon(
            [((u - x0) * SS, (v - y0) * SS) for u, v in hull(self.project(p))], fill=255
        )
        return np.asarray(im.resize((x1 - x0, y1 - y0), Image.BOX), float) / 255


def rotation(yaw, pitch, roll):
    """Rz(roll) Ry(yaw) Rx(pitch): the badge, tipped by pitch about its own x
    axis, spins about the vertical, and roll leans that axis in the picture."""
    cy, sy, cp, sp, cr, sr = (
        np.cos(yaw),
        np.sin(yaw),
        np.cos(pitch),
        np.sin(pitch),
        np.cos(roll),
        np.sin(roll),
    )
    Ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    Rx = np.array([[1, 0, 0], [0, cp, -sp], [0, sp, cp]])
    Rz = np.array([[cr, -sr, 0], [sr, cr, 0], [0, 0, 1]])
    return Rz @ Ry @ Rx


def hull(pts):
    pts = sorted(map(tuple, pts))

    def half(seq):
        out = []
        for p in seq:
            while (
                len(out) >= 2
                and (out[-1][0] - out[-2][0]) * (p[1] - out[-2][1])
                - (out[-1][1] - out[-2][1]) * (p[0] - out[-2][0])
                <= 0
            ):
                out.pop()
            out.append(p)
        return out

    lo, hi = half(pts), half(pts[::-1])
    return lo[:-1] + hi[:-1]


def brake(t, t0, t1, p0, v0, p1):
    """A channel at p0 moving at v0 at time t0 that comes to rest at p1 at
    time t1, smoothly (a cubic), and holds; its speed is capped so it never
    overshoots p1 and comes back. When p1 is where braking evenly would take
    it, it brakes evenly."""
    d = t1 - t0
    u = np.clip((np.asarray(t, float) - t0) / d, 0, 1)
    delta = p1 - p0
    m = np.clip(v0 * d, min(0, 3 * delta), max(0, 3 * delta))
    return p0 + m * (u**3 - 2 * u**2 + u) + delta * (3 * u**2 - 2 * u**3)


def outline_moments(c):
    """An outline's centre (x, y), width and height (of the rectangle with
    the same spread) and lean (radians, top to the left +), from the moments
    of its coverage."""
    ys, xs = np.mgrid[0 : c.shape[0], 0 : c.shape[1]] + 0.5
    m = c.sum()
    mx, my = (c * xs).sum() / m, (c * ys).sum() / m
    cxx = (c * (xs - mx) ** 2).sum() / m
    cyy = (c * (ys - my) ** 2).sum() / m
    cxy = (c * (xs - mx) * (ys - my)).sum() / m
    lean = 0.5 * np.arctan2(2 * cxy, cyy - cxx)
    return np.array([mx, my, np.sqrt(12 * cxx), np.sqrt(12 * cyy), lean])


def fit_poses(frames, sil):
    targets = []
    for f in frames:
        lum = f.max(2).astype(float)
        t = np.where(nd.binary_fill_holes(lum > 40), 1.0, np.clip((lum - 10) / 60, 0, 1))
        ys, xs = np.nonzero(t > 0.5)
        box = (
            max(xs.min() - 14, 0),
            max(ys.min() - 14, 0),
            min(xs.max() + 15, 320),
            min(ys.max() + 15, 240),
        )
        targets.append(
            (
                box,
                t[box[1] : box[3], box[0] : box[2]],
                (xs.min() + xs.max()) / 2,
                (ys.min() + ys.max()) / 2,
                ys.max() - ys.min() + 1,
            )
        )

    def loss(i, q):
        box, t = targets[i][:2]
        s = sil.raster(q, box)
        return 1 - np.minimum(s, t).sum() / np.maximum(s, t).sum()

    want = [outline_moments(t) for _, t, *_ in targets]

    def close_loss(i, q):
        """For a small badge: the overlap, plus how far the outline's centre,
        size and lean (from its moments) are from the source's. Small, the
        overlap hardly changes with a few degrees of lean or tip, which the
        eye still sees."""
        box, t = targets[i][:2]
        s = sil.raster(q, box)
        overlap = 1 - np.minimum(s, t).sum() / np.maximum(s, t).sum()
        a, b = outline_moments(s), want[i]
        miss = np.sum((a[:4] - b[:4]) ** 2) + (b[3] * (a[4] - b[4])) ** 2
        return overlap + MOMENTS * miss / b[3] ** 2

    def fit(i, p0, spread):
        lo, hi = p0 - spread, p0 + spread
        best = None
        for dp in (0.0, 0.12, -0.12):
            start = p0.copy()
            start[4] = np.clip(start[4] + dp, lo[4], hi[4])
            r = minimize(
                lambda q: loss(i, q),
                start,
                method="Powell",
                bounds=list(zip(lo, hi)),
                options=dict(maxiter=8000, xtol=1e-4, ftol=1e-7),
            )
            if best is None or r.fun < best.fun:
                best = r
        return best.x, best.fun

    def fit_near(i, q, near, free):
        """The free channels of pose q, within a few pixels and degrees of
        pose near; the others stay as in q."""
        spread = np.array([12, 12, 120, 0, np.radians(8), np.radians(8)])[free]
        lo, hi = near[free] - spread, near[free] + spread

        def f(v):
            pose = q.copy()
            pose[free] = v
            return close_loss(i, pose)

        r = minimize(
            f,
            np.clip(near[free], lo, hi),
            method="Powell",
            bounds=list(zip(lo, hi)),
            options=dict(maxiter=8000, xtol=1e-4, ftol=1e-7),
        )
        out = q.copy()
        out[free] = r.x
        return out, r.fun

    def fit_rest(i, q, near):
        """The position and lean at rest, with the spin and tip of pose q,
        fitted to picture i from a few distances and leans (the overlap is
        uneven at this size)."""
        free, step = [0, 1, 2, 5], np.array([5, 5, 50, 0.05])
        best = None
        for lean, back in [(lean, back) for lean in (-3, 0, 3) for back in (0, 50, 100)]:
            q0 = q.copy()
            # farther back, with x and y scaled to stay put in the picture
            k = (sil.F - near[2] + back) / (sil.F - near[2])
            q0[[0, 1, 2]] = near[0] * k, near[1] * k, near[2] - back
            q0[5] = np.radians(lean)

            def f(u):
                pose = q0.copy()
                pose[free] = q0[free] + u * step
                return close_loss(i, pose)

            r = minimize(
                f,
                np.zeros(4),
                method="Nelder-Mead",
                options=dict(
                    maxiter=3000,
                    xatol=1e-3,
                    fatol=1e-6,
                    initial_simplex=np.vstack([np.zeros(4), np.eye(4)]),
                ),
            )
            if best is None or r.fun < best[1]:
                pose = q0.copy()
                pose[free] = q0[free] + r.x * step
                best = (pose, r.fun)
        return best[0]

    def run(P0, spread):
        P, L = P0.copy(), np.zeros(PICTURES)
        for i in range(SETTLE + 1):
            P[i], L[i] = fit(i, P0[i], spread)
        return P, L

    def smooth(P, L, scales):
        out = P.copy()
        t = np.arange(SETTLE + 1)
        w = 1 / np.clip(L[: SETTLE + 1], 0.02, 0.5)
        for c, s in enumerate(scales):
            out[: SETTLE + 1, c] = UnivariateSpline(
                t, P[: SETTLE + 1, c], w=w / w.mean(), s=(SETTLE + 1) * s**2, k=3
            )(t)
        out[SETTLE + 1 :] = out[SETTLE]
        return out

    F = sil.F
    prior = np.zeros((PICTURES, 6))
    for i in range(PICTURES):
        _, _, cx, cy, h = targets[min(i, SETTLE)]
        depth = F * 2 * sil.model[:, 1].max() / h
        prior[i] = (
            (cx - 160) * depth / F,
            (120 - cy) * depth / F,
            F - depth,
            -np.radians(720) * min(i, TURNS) / TURNS,
            0,
            0,
        )
    deg = np.radians
    P1, L1 = run(prior, np.array([30, 30, 300, deg(14), deg(16), deg(14)]))
    S1 = smooth(P1, L1, (1.0, 1.0, 6.0, deg(1.2), deg(1.5), deg(1.2)))
    P2, L2 = run(S1, np.array([4, 4, 40, deg(4), deg(4), deg(3)]))
    S2 = smooth(P2, L2, (0.6, 0.6, 4.0, deg(0.8), deg(1.0), deg(0.8)))

    # The end. Small and near face-on, the badge's outline no longer tells
    # how far it has turned: its width hardly changes, and fitted freely the
    # last pictures turned back and forth and rocked. The source spins at one
    # steady rate to the end (its width against its height follows that rate
    # to face-on, picture 99.3), then everything stops within about two
    # pictures as the flash begins: the badge is 32.9 px tall in picture 99,
    # shrinking 1.6 px a picture, and 32.0 px at rest after the flash. Small,
    # a tip and a lean also trade off (both tilt the outline), so the tip
    # keeps the steady few degrees it has while the badge is large and
    # settles there. So: once the badge is small the spin goes on at the
    # rate fitted while it was large; the lean and the position are fitted
    # with that spin and tip, and smoothed toward the pose at rest, fitted to
    # the last picture; and everything brakes into the rest pose together as
    # the spin stops face-on.
    small = next(i for i in range(PICTURES) if targets[i][4] < SMALL)
    t = np.arange(small - 40, small)
    rate, start = np.polyfit(t, S2[t, 3], 1)
    stop = (-np.radians(720) - start) / rate + EASE / 2
    brake_from = stop - EASE
    assert small < brake_from <= SETTLE, (small, brake_from)
    tail = np.arange(small, PICTURES)
    P3, L3 = S2.copy(), L2.copy()
    P3[tail, 3] = np.where(
        tail < brake_from,
        start + rate * tail,
        brake(tail, brake_from, stop, start + rate * brake_from, rate, -np.radians(720)),
    )
    tip, tip_rate = S2[small - 1, 4], S2[small - 1, 4] - S2[small - 2, 4]
    P3[tail, 4] = brake(tail, small - 1, small + 5, tip, tip_rate, tip + 3 * tip_rate)
    rest = fit_rest(PICTURES - 1, P3[PICTURES - 1], S2[SETTLE])

    def settle(values, end, scale):
        """One value over the tail: a spline through its fitted values (the
        dozen smoothed pictures before the tail, then the tail) and its value
        at rest, end, when the spin stops, braking into end."""
        t = np.r_[np.arange(small - 12, SETTLE + 1), stop]
        v = np.r_[values[small - 12 : SETTLE + 1], end]
        w = np.r_[np.ones(len(t) - 1), 4.0]
        spline = UnivariateSpline(t, v, w=w, s=len(t) * scale**2, k=3)
        out = spline(tail)
        late = tail > brake_from
        p0, v0 = spline(brake_from), spline.derivative()(brake_from)
        out[late] = brake(tail[late], brake_from, stop, p0, v0, end)
        return out

    def on_screen(P):
        """Where the badge's centre is on screen (px from the middle) and its
        scale there (px a model unit): what the eye follows, and what the
        fit measures, so these are smoothed, not x, y and z (a step in z
        moves x and y on screen)."""
        k = F / (F - P[..., 2])
        return P[..., 0] * k, P[..., 1] * k, k

    for i in range(small, SETTLE + 1):
        P3[i], L3[i] = fit_near(i, P3[i], S2[i], [0, 1, 2, 5])
    S3 = P3.copy()
    tall = 2 * sil.model[:, 1].max()
    u, v, k = (
        settle(a, b, scale)
        for a, b, scale in zip(on_screen(P3), on_screen(rest), (0.5, 0.5, 0.3 / tall))
    )
    S3[tail, 0], S3[tail, 1], S3[tail, 2] = u / k, v / k, F - F / k
    S3[tail, 5] = settle(P3[:, 5], rest[5], deg(1.0))
    L4 = np.array([loss(i, S3[i]) for i in range(PICTURES) if i <= SETTLE or i == PICTURES - 1])
    print(
        f"silhouette fit: mean 1 - IoU {L1[: SETTLE + 1].mean():.3f} alone, "
        f"{L4[:-1].mean():.3f} smoothed, {L4[-1]:.3f} at rest; spin "
        f"{np.degrees(rate):.2f} deg a picture, stops face-on at {stop:.2f}"
    )
    return S3, L4[:-1]


def flash_strength(frames, poses, sil):
    """The glow per picture: light outside the badge's own outline."""
    out = np.zeros(PICTURES)
    for i in range(SETTLE, PICTURES):
        box = (0, 150, 90, 240)
        body = sil.raster(poses[i], box) > 0.3
        near = nd.binary_dilation(body, iterations=12) & ~nd.binary_dilation(body, iterations=1)
        lum = frames[i][150:240, 0:90].astype(float).mean(2)
        out[i] = lum[near].mean()
    out -= out[SETTLE]
    return np.clip(out / out.max(), 0, 1)


def colour_ramp(pixels, stops=12):
    """Mean colour at evenly spaced brightness quantiles."""
    lum = pixels @ np.array([0.3, 0.55, 0.15])
    order = np.argsort(lum)
    chunks = np.array_split(pixels[order], stops)
    return [[int(round(v)) for v in c.mean(0)] for c in chunks]


def rim_samples(frames, poses, flash, shape, F):
    """The rim's colour on each side it shows, and the way that side faces in
    view space, in every picture before the flash where the side is seen
    well: samples for the rim's colour map. Each side's straight run is
    projected with the fitted pose; only pixels wholly inside it count."""
    c, dy = shape["chamfer"], shape["panel_dy"]
    ow, oh, orad = shape["hw"], shape["hh"], shape["rad"]
    iw, ih, irad = shape["panel_hw"] + c, shape["panel_hh"] + c, shape["panel_rad"] + c
    zo, zi = shape["rim_out_z"], shape["rim_in_z"]
    k = 0.85  # of each straight run, clear of the corners
    runs = {
        "right": (
            [ow, -(oh - orad) * k],
            [ow, (oh - orad) * k],
            [iw, dy + (ih - irad) * k],
            [iw, dy - (ih - irad) * k],
        ),
        "top": (
            [(ow - orad) * k, oh],
            [-(ow - orad) * k, oh],
            [-(iw - irad) * k, dy + ih],
            [(iw - irad) * k, dy + ih],
        ),
        "left": (
            [-ow, (oh - orad) * k],
            [-ow, -(oh - orad) * k],
            [-iw, dy - (ih - irad) * k],
            [-iw, dy + (ih - irad) * k],
        ),
        "bottom": (
            [-(ow - orad) * k, -oh],
            [(ow - orad) * k, -oh],
            [(iw - irad) * k, dy - ih],
            [-(iw - irad) * k, dy - ih],
        ),
    }
    samples = []
    for i, (pose, f) in enumerate(zip(poses, flash)):
        if f > 0.02:
            continue
        R, T = rotation(*pose[3:]), np.array(pose[:3])
        for a, b, cc, d in runs.values():
            quad = np.array([[*a, zo], [*b, zo], [*cc, zi], [*d, zi]])
            n = np.cross(quad[1] - quad[0], quad[3] - quad[0])
            n = R @ (n / np.linalg.norm(n))
            w = quad @ R.T + T
            if n[2] < 0.3 or n @ (w.mean(0) - [0, 0, F]) > 0:
                continue
            uv = np.c_[160 + F * w[:, 0] / (F - w[:, 2]), 120 - F * w[:, 1] / (F - w[:, 2])]
            x0, y0 = np.floor(uv.min(0)).astype(int)
            x1, y1 = np.ceil(uv.max(0)).astype(int) + 1
            im = Image.new("L", ((x1 - x0) * SS, (y1 - y0) * SS), 0)
            ImageDraw.Draw(im).polygon([((u - x0) * SS, (v - y0) * SS) for u, v in uv], fill=255)
            cover = np.asarray(im.resize((x1 - x0, y1 - y0), Image.BOX), float) / 255
            full = cover > 0.99
            if full.sum() < 12 or x0 < 0 or y0 < 0 or x1 > 320 or y1 > 240:
                continue
            rgb = frames[i][y0:y1, x0:x1][full].astype(float).mean(0)
            samples.append([round(float(v), 4) for v in n] + [round(float(v), 1) for v in rgb])
    return samples


def poses_cmd(a):
    frames = read_scene(a.frames, SCENE)
    assert len(frames) == PICTURES
    shape = json.loads(Path(a.shape).read_text())
    sil = Silhouette(shape, a.fov)
    poses, loss = fit_poses(frames.astype(float), sil)
    flash = flash_strength(frames, poses, sil)
    # Colours: the back while it faces the camera, and the panel and R in the
    # face-on pictures (picture 0's middle, where the reflections are calm).
    back = frames[20:28, 60:200, 70:190].reshape(-1, 3).astype(float)
    back = back[back.max(1) > 60]
    front = frames[0].astype(float)
    r, b = front[..., 0], front[..., 2]
    panel_px = front[45:165, 108:212][(b - r)[45:165, 108:212] > 0]
    gold_px = front[45:165, 108:212][((r - b) > 35)[45:165, 108:212]]
    flash_rgb = frames[110:118, 170:235, 0:60].reshape(-1, 3).astype(float)
    flash_rgb = flash_rgb[flash_rgb.max(1) > 200].mean(0)
    out = dict(
        fov=a.fov,
        poses=[[round(float(v), 4) for v in p] for p in poses],
        loss=[round(float(v), 4) for v in loss],
        flash=[round(float(v), 4) for v in flash],
        gold_back=colour_ramp(back),
        gold_front=colour_ramp(gold_px),
        navy=colour_ramp(panel_px),
        flash_rgb=[int(round(v)) for v in flash_rgb],
    )
    # measured with the poses as stored, which the renderer will use
    out["rim"] = rim_samples(frames, out["poses"], out["flash"], shape, sil.F)
    Path(a.output).write_text(json.dumps(out) + "\n")
    print(
        f"{a.output}: {PICTURES} poses, flash peak at picture {int(np.argmax(flash))}, "
        f"flash colour {out['flash_rgb']}, {len(out['rim'])} rim samples"
    )


# ---------------------------------------------------------------- data


def rgba16(rgb):
    r, g, b = (np.clip(np.round(rgb[..., k] * 31 / 255), 0, 31).astype(int) for k in range(3))
    return (r << 11 | g << 6 | b << 1 | 1).ravel()


def sky(seed, bands=2.6, warp=0.22):
    """Wavy horizontal streaks of light, as a reflection map: 0 dark .. 1
    bright, spread evenly over the range (quantile-normalised)."""
    rng = np.random.default_rng(seed)
    v, u = np.mgrid[0 : 1 : ENV * 1j, 0 : 1 : ENV * 1j]
    wobble = nd.gaussian_filter(rng.normal(size=(ENV, ENV)), (2.5, 4.0), mode="wrap")
    wobble /= np.abs(wobble).max()
    detail = nd.gaussian_filter(rng.normal(size=(ENV, ENV)), (0.9, 3.5), mode="wrap")
    detail /= np.abs(detail).max()
    g = (
        np.sin(2 * np.pi * (bands * v + warp * wobble + 0.15 * np.sin(2 * np.pi * u)))
        + 0.35 * detail
    )
    order = np.argsort(g.ravel())
    out = np.empty(g.size)
    out[order] = np.linspace(0, 1, g.size)
    return out.reshape(g.shape) ** 1.15


def ramp_map(g, ramp, lift=1.0):
    ramp = np.array(ramp, float) * lift
    stops = np.linspace(0, 1, len(ramp))
    return np.stack([np.interp(g, stops, ramp[:, k]) for k in range(3)], -1)


def lit(n):
    """The renderer's light on a normal, per channel, 0..1 (it saturates)."""
    d = np.array(KEY_DIR) / np.linalg.norm(KEY_DIR)
    k = np.maximum(0.0, n @ d)[..., None]
    return np.minimum(1.0, (np.array(AMBIENT) + np.array(KEY) * k) / 255)


def rim_map(samples, spread=0.06):
    """The rim's colour by the way it faces, looked up by its view-space
    normal. Each side of the source's rim has one even shade: bright facing
    up or sideways, dark facing down, as polished metal under a bright sky
    over a dark floor. Each texel blends the samples nearest its direction;
    their colours are divided by the light the renderer adds, so once lit
    they come back to the source's."""
    samples = np.array(samples, float)
    n, rgb = samples[:, :3], samples[:, 3:]
    unlit = np.clip(rgb / lit(n), 0, 255)
    t = ((np.arange(ENV) + 0.5) / ENV - 0.5) / RIM_GAIN
    n0, n1 = np.meshgrid(t, -t)
    d2 = (n0[..., None] - n[:, 0]) ** 2 + (n1[..., None] - n[:, 1]) ** 2
    logw = -d2 / (2 * spread**2)
    w = np.exp(logw - logw.max(-1, keepdims=True))  # far from all: the nearest
    return (w @ unlit) / w.sum(-1, keepdims=True)


def lettering(shape):
    """RAREWARE, white on clear, to fill the texture: I8 intensity."""
    x0, y0, x1, y1 = shape["text"]
    font = ImageFont.truetype(FONT, 64, index=FONT_INDEX)
    left, top, right, bottom = font.getbbox("RAREWARE")
    im = Image.new("L", (right - left + 8, bottom - top + 8), 0)
    ImageDraw.Draw(im).text((4 - left, 4 - top), "RAREWARE", font=font, fill=255)
    im = im.crop(im.getbbox())
    pad = 2  # texels of clear border, so the edges filter to nothing
    im = im.resize((TEXT_W - 2 * pad, TEXT_H - 2 * pad), Image.LANCZOS)
    out = Image.new("L", (TEXT_W, TEXT_H), 0)
    out.paste(im, (pad, pad))
    # the quad covers the lettering box plus the same border, in model px
    sx, sy = (x1 - x0) / (TEXT_W - 2 * pad), (y1 - y0) / (TEXT_H - 2 * pad)
    quad = (x0 - pad * sx, y0 - pad * sy, x1 + pad * sx, y1 + pad * sy)
    return np.asarray(out, np.uint8), quad


def glow(shape):
    """The badge's outline, blurred: the inner GLOW_INNER of the texture is
    the badge, the rest the soft fall-off around it."""
    im = Image.new("L", (GLOW_W * 8, GLOW_H * 8), 0)
    iw, ih = GLOW_W * GLOW_INNER * 4, GLOW_H * GLOW_INNER * 4
    rad = shape["rad"] / shape["hw"] * iw
    ImageDraw.Draw(im).rounded_rectangle(
        [GLOW_W * 4 - iw, GLOW_H * 4 - ih, GLOW_W * 4 + iw, GLOW_H * 4 + ih], radius=rad, fill=255
    )
    a = np.asarray(im.resize((GLOW_W, GLOW_H), Image.BOX), float)
    a = nd.gaussian_filter(a, GLOW_W * 0.09, mode="constant")
    return np.clip(a / a.max() * 255, 0, 255).astype(np.uint8)


def local_order(P, T):
    """Triangles in Z-order of their centres, so each vertex batch holds
    neighbours and fewer vertices are loaded twice."""
    c = P[T].mean(1)
    q = ((c - c.min(0)) / max(np.ptp(c, 0).max(), 1e-6) * 1023).astype(np.int64)

    def spread(x):
        out = np.zeros_like(x)
        for bit in range(10):
            out |= ((x >> bit) & 1) << (3 * bit)
        return out

    key = spread(q[:, 0]) | spread(q[:, 1]) << 1 | spread(q[:, 2]) << 2
    return T[np.argsort(key, kind="stable")]


def mesh_arrays(P, N, T):
    verts, batches, indices = [], [], []
    for vlist, tris in batches_for(P, N, T):
        pair = len(verts) // 2
        for v in vlist:
            verts.append(
                (tuple(int(round(c * SCALE)) for c in P[v]), pack_normal(N[v]), 0xFFFFFFFF, (0, 0))
            )
        if len(verts) & 1:
            verts.append(verts[-1])
        batches.append((pair, len(vlist), len(indices), len(tris)))
        for t in tris:
            indices.extend(t)
    return verts, batches, indices


def data_cmd(a):
    mesh = json.loads(Path(a.mesh).read_text())
    shape = json.loads(Path(a.shape).read_text())
    fit = json.loads(Path(a.poses).read_text())
    F = 120 / np.tan(fit["fov"] / 2)
    verts, batches, indices, groups = [], [], [], []
    for name in ("gold", "navy", "r", "rim"):
        m = np.array(mesh[name]["verts"], float)
        v, bt, ix = mesh_arrays(
            m[:, :3], m[:, 3:], local_order(m[:, :3], np.array(mesh[name]["tris"], int))
        )
        base_pair, base_index = len(verts) // 2, len(indices)
        groups.append((len(batches), len(bt), base_pair * 2, base_pair * 2 + len(v)))
        verts += v
        batches += [(p + base_pair, c, fi + base_index, tc) for p, c, fi, tc in bt]
        indices += ix
    text, quad = lettering(shape)
    pz = shape["panel_z"]
    rows = []
    for (x, y, z, yaw, pitch, roll), flash in zip(fit["poses"], fit["flash"]):
        rows.append(
            "{%.3ff,%.3ff,%.3ff,%.5ff,%.5ff,%.5ff,%.3ff}" % (x, y, z, yaw, pitch, roll, flash)
        )
    gold = rgba16(ramp_map(sky(77), fit["gold_back"]))
    rgold = rgba16(ramp_map(sky(79), fit["gold_front"]))
    navy = rgba16(ramp_map(sky(78), fit["navy"], lift=1.25))
    rim = rgba16(rim_map(fit["rim"]))
    fr, fg, fb = fit["flash_rgb"]
    n_tris = len(indices) // 3
    reach = np.hypot(shape["hw"], shape["hh"]) + shape["half_thick"]
    depths = [F - p[2] for p in fit["poses"]]
    near, far = max(min(depths) - reach - 20, 20), max(depths) + reach + 100
    lines = [
        "/* Generated by platform/n64/tools/logo3d/build_rare_data.py. Do not edit. */",
        "#pragma once",
        "#include <stdint.h>",
        "#include <t3d/t3d.h>",
        "",
        f"#define RARE_SCALE {SCALE}.0f",
        f"#define RARE_FOV_Y {fit['fov']:.6f}f",
        f"#define RARE_DISTANCE {F:.3f}f",
        f"#define RARE_NEAR {near:.1f}f",
        f"#define RARE_FAR {far:.1f}f",
        f"#define RARE_ENV {ENV}",
        f"#define RARE_GLOW_W {GLOW_W}",
        f"#define RARE_GLOW_H {GLOW_H}",
        f"#define RARE_GLOW_INNER {GLOW_INNER}f",
        f"#define RARE_TEXT_W {TEXT_W}",
        f"#define RARE_TEXT_H {TEXT_H}",
        f"#define RARE_HALF_W {shape['hw']:.2f}f",
        f"#define RARE_HALF_H {shape['hh']:.2f}f",
        f"#define RARE_GOLD_FIRST {groups[0][0]}",
        f"#define RARE_GOLD_BATCHES {groups[0][1]}",
        f"#define RARE_NAVY_FIRST {groups[1][0]}",
        f"#define RARE_NAVY_BATCHES {groups[1][1]}",
        f"#define RARE_R_FIRST {groups[2][0]}",
        f"#define RARE_R_BATCHES {groups[2][1]}",
        f"#define RARE_RIM_FIRST {groups[3][0]}",
        f"#define RARE_RIM_BATCHES {groups[3][1]}",
        "/* the rim's vertices, which look up their colour by normal */",
        f"#define RARE_RIM_VERT_FIRST {groups[3][2]}",
        f"#define RARE_RIM_VERT_END {groups[3][3]}",
        f"#define RARE_RIM_GAIN {RIM_GAIN:.3f}f",
        "#define RARE_AMBIENT {%d, %d, %d, 0xFF}" % AMBIENT,
        "#define RARE_KEY {%d, %d, %d, 0xFF}" % KEY,
        "#define RARE_KEY_DIR {{%.2ff, %.2ff, %.2ff}}" % KEY_DIR,
        f"#define RARE_FLASH_R {fr}",
        f"#define RARE_FLASH_G {fg}",
        f"#define RARE_FLASH_B {fb}",
        f"/* {len(verts)} vertices, {n_tris} triangles */",
        "typedef struct { uint16_t pair, count, first_index, tri_count; } RareBatch;",
        "typedef struct { float x, y, z, yaw, pitch, roll, flash; } RarePose;",
        "static const T3DVertPacked rare_verts[] = {\n  "
        + ",\n  ".join(vert_pairs(verts))
        + "\n};",
        "static const RareBatch rare_batches[] = {"
        + ",".join("{%d,%d,%d,%d}" % b for b in batches)
        + "};",
        "static const uint8_t rare_indices[] = {" + ",".join(map(str, indices)) + "};",
        "static const RarePose rare_poses[%d] = {\n  %s\n};" % (PICTURES, ",\n  ".join(rows)),
        "/* The lettering's quad on the panel: x0, y0, x1, y1, z (model px). */",
        "static const float rare_text_quad[5] = {%.3ff,%.3ff,%.3ff,%.3ff,%.3ff};" % (*quad, pz),
        "static const uint16_t rare_gold_env[%d] __attribute__((aligned(16))) = {%s};"
        % (ENV * ENV, ",".join(map(str, gold))),
        "static const uint16_t rare_navy_env[%d] __attribute__((aligned(16))) = {%s};"
        % (ENV * ENV, ",".join(map(str, navy))),
        "static const uint16_t rare_r_env[%d] __attribute__((aligned(16))) = {%s};"
        % (ENV * ENV, ",".join(map(str, rgold))),
        "static const uint16_t rare_rim_env[%d] __attribute__((aligned(16))) = {%s};"
        % (ENV * ENV, ",".join(map(str, rim))),
        "static const uint8_t rare_text[%d] __attribute__((aligned(16))) = {%s};"
        % (TEXT_W * TEXT_H, ",".join(map(str, text.ravel()))),
        "static const uint8_t rare_glow[%d] __attribute__((aligned(16))) = {%s};"
        % (GLOW_W * GLOW_H, ",".join(map(str, glow(shape).ravel()))),
    ]
    Path(a.output).parent.mkdir(parents=True, exist_ok=True)
    Path(a.output).write_text("\n".join(lines) + "\n")
    print(f"{a.output}: {len(verts)} verts, {n_tris} tris, {len(batches)} batches")


def main():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("shape")
    s.add_argument("--frames", type=Path, required=True)
    s.add_argument("--output", type=Path, required=True)
    s.set_defaults(fn=shape_cmd)
    p = sub.add_parser("poses")
    p.add_argument("--frames", type=Path, required=True)
    p.add_argument("--shape", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--fov", type=float, default=0.55)
    p.set_defaults(fn=poses_cmd)
    d = sub.add_parser("data")
    d.add_argument("--mesh", type=Path, required=True)
    d.add_argument("--shape", type=Path, required=True)
    d.add_argument("--poses", type=Path, required=True)
    d.add_argument("--output", type=Path, required=True)
    d.set_defaults(fn=data_cmd)
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
