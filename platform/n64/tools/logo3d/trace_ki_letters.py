#!/usr/bin/env python3
"""Trace the K and I from a clean reference picture into ki_letter_outlines.json.

Each letter's edge is followed at sub-pixel precision, split at its real
corners (kept sharp), and each run between corners is smoothed so compression
noise cannot show as kinks when the opening zooms right into the letter. The
result is fitted to the logo's layout with one uniform scale per letter, so
the traced proportions are kept. Points are (column, row) in source pixels.
"""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import binary_fill_holes, gaussian_filter, gaussian_filter1d, label
from skimage import measure

LEVEL = 85.0
# left column, top row, bottom row of each letter in the logo
FIT = {"K": (38.4, 118.6, 153.6), "I": (154.5, 119.0, 157.0)}


def resample(p, step):
    closed = np.vstack([p, p[:1]])
    t = np.r_[0, np.cumsum(np.hypot(*np.diff(closed, axis=0).T))]
    u = np.arange(0, t[-1], step)
    return np.c_[np.interp(u, t, closed[:, 0]), np.interp(u, t, closed[:, 1])]


def corners(p, reach=7, threshold=32.0):
    """Indices where the edge really turns: peaks of the angle between the
    directions reach samples behind and ahead."""
    a, b = p - np.roll(p, reach, 0), np.roll(p, -reach, 0) - p
    turn = np.abs(np.degrees(np.arctan2(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0], (a * b).sum(1))))
    found = []
    for i in np.argsort(-turn):
        if turn[i] < threshold:
            break
        if all(min(abs(i - j), len(p) - abs(i - j)) > reach for j in found):
            found.append(int(i))
    return sorted(found)


def smooth_run(run, sigma):
    n = len(run)
    if n < 5:
        return run
    pad = min(n - 1, int(4 * sigma))
    head, tail = 2 * run[0] - run[pad:0:-1], 2 * run[-1] - run[-2 : -pad - 2 : -1]
    s = gaussian_filter1d(np.vstack([head, run, tail]), sigma, axis=0, mode="nearest")[
        pad : pad + n
    ]
    s[0], s[-1] = run[0], run[-1]
    return s


def trace(mask_source, component):
    field = gaussian_filter(np.where(component, mask_source, 0.0), 0.6)
    p = max(measure.find_contours(field, LEVEL), key=len)[:-1][:, ::-1]
    p = resample(p, 0.5)
    c = corners(p)
    out = []
    for a, b in zip(c, c[1:] + [c[0] + len(p)]):
        run = p[np.arange(a, b + 1) % len(p)]
        s = smooth_run(run, 7.0)
        keep = measure.approximate_polygon(s, 0.22)
        out.extend(keep[:-1].tolist())
    return np.array(out), p[c]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--overlay", type=Path)
    a = ap.parse_args()
    rgb = np.asarray(Image.open(a.image).convert("RGB")).astype(float)
    bright = rgb.max(2)
    labels, count = label(binary_fill_holes(bright > LEVEL))
    sizes = np.bincount(labels.ravel())[1:]
    two = np.argsort(sizes)[-2:] + 1
    two = sorted(two, key=lambda t: np.nonzero(labels == t)[1].mean())
    result = {}
    overlay = Image.fromarray(rgb.astype(np.uint8))
    from PIL import ImageDraw

    draw = ImageDraw.Draw(overlay)
    for name, t in zip("KI", two):
        region = binary_fill_holes(labels == t)
        pts, cs = trace(
            np.where(region, np.maximum(bright, LEVEL + 40), bright),
            np.pad(region, 0) | (gaussian_filter(region.astype(float), 2) > 0.02),
        )
        left, top, bottom = FIT[name]
        k = (bottom - top) / (pts[:, 1].max() - pts[:, 1].min())
        fitted = np.c_[
            left + (pts[:, 0] - pts[:, 0].min()) * k, top + (pts[:, 1] - pts[:, 1].min()) * k
        ]
        area = np.sum(
            fitted[:, 0] * np.roll(fitted[:, 1], -1) - np.roll(fitted[:, 0], -1) * fitted[:, 1]
        )
        if area < 0:
            fitted = fitted[::-1]  # one winding for the bevel's inset
        result[name] = fitted.round(3).tolist()
        draw.line([tuple(q) for q in pts] + [tuple(pts[0])], fill=(255, 40, 40), width=1)
        print(
            name,
            len(fitted),
            "points,",
            len(cs),
            "corners, scale %.4f" % k,
            "columns %.1f..%.1f" % (fitted[:, 0].min(), fitted[:, 0].max()),
        )
    a.output.write_text(json.dumps(result, separators=(",", ":")) + "\n")
    if a.overlay:
        overlay.save(a.overlay)


if __name__ == "__main__":
    main()
