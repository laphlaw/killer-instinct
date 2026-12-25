"""Structured fly-in (pictures 0..48) for attract scene 76.

Letters appear in order N i n t e n d o. Each is hidden until its start
picture, then eases from a start offset (dy0, dz0) into its slot. The ring
appears at r0 and swings/eases from (rx0, rdy0, rdz0) into place by r1. The
camera follows a spline through keys at pictures 0, 16 and 32 that ends at
the fitted hold pose at picture 49.
"""

import numpy as np
from scipy.interpolate import CubicSpline

LETTERS = ["N", "i", "n1", "t", "e", "n2", "d", "o"]
KEYS = (0, 16, 32)
SETTLED = 48  # everything is in place by this picture; 49 starts the hold
NAMES = (
    [f"k{k}_{c}" for k in KEYS for c in ("yaw", "pitch", "roll", "logd", "tx", "ty")]
    + [f"start_{n}" for n in LETTERS]
    + ["dur", "dy0", "dz0", "r0", "r1", "rx0", "rdy0", "rdz0"]
)


def initial(hold):
    hold = np.asarray(hold, float)
    starts = [-2.6 + k * 6.1 for k in range(len(LETTERS))]
    return np.concatenate([hold, hold, hold, starts, [6.5, -75, -157, 10, 44, -1.1, 150, 150]])


def steps():
    return np.array(
        [0.05, 0.05, 0.02, 0.15, 15, 15] * 3 + [1.5] * len(LETTERS) + [2, 20, 40, 2, 3, 0.2, 30, 50]
    )


def ease(p):
    p = np.clip(p, 0, 1)
    return 1 - (1 - p) ** 3


def pose(theta, hold, t):
    th = np.asarray(theta, float)
    keys = th[:18].reshape(3, 6)
    xs = list(KEYS) + [49]
    ys = np.vstack([keys, np.asarray(hold, float)])
    q = CubicSpline(xs, ys, bc_type="natural")(t)
    cam = [q[0], q[1], q[2], float(np.exp(q[3])), q[4], q[5]]
    starts = th[18 : 18 + len(LETTERS)]
    dur, dy0, dz0, r0, r1, rx0, rdy0, rdz0 = th[18 + len(LETTERS) :]
    r1 = min(r1, SETTLED)
    objects, hidden = {}, []
    for k, name in enumerate(LETTERS):
        start = min(starts[k], SETTLED - 1)
        span = max(1.0, min(dur, SETTLED - start))
        if t < start:
            hidden.append(name)
        e = ease((t - start) / span)
        objects[name] = (0.0, dy0 * (1 - e), dz0 * (1 - e))
    if t < r0:
        hidden.append("ring")
    e = ease((t - r0) / max(1.0, r1 - r0))
    objects["ring"] = (rx0 * (1 - e), rdy0 * (1 - e), rdz0 * (1 - e))
    return cam, objects, hidden
