#!/usr/bin/env python3
"""Fit one logo pose per source picture of attract scene 76.

The source pictures are lined up against silhouettes of the extruded meshes
(blender_logo_mesh.py). The chrome mask is the blue-white part of each picture,
which excludes the yellow PRESENTS lettering.

  still   picture 120 seeds the camera from a coarse orbit guess
  hold    49..160 track the near-still camera (both directions from 120)
  dolly   161..209 track the accelerating push-in with velocity prediction
  dolly2  replaces dolly: angles held at the 150..160 pose, distance and
          offset fitted for 161..204, then one smooth push-in path that ends
          inside the eye of the "e" at 209 (the outline saturates there)
  flyin   48..0 also fits the ring swing and each letter's rise
  flyin2  structured fly-in: letter order/timing and ring ease, fitted jointly
  flyin3  keeps flyin2's letter timing; refits camera and ring per picture
          (48..0, warm start plus the flyin2 guess, ring hidden before 9)
Each stage writes the shared JSON so later stages can resume from it.
Scoring runs at 160x120 (half the source) with camera-facing triangles only.
"""

import argparse
import json
import sys
from pathlib import Path

import numpy as np
from scipy.ndimage import gaussian_filter
from scipy.optimize import minimize

sys.path.insert(0, str(Path(__file__).resolve().parent))
from logo_frames import read_scene  # noqa: E402
from logo_raster import ORDER, load, pivots, object_matrix, camera, silhouette_fast  # noqa: E402

LETTERS = ORDER[1:]


def chrome_mask(picture, threshold):
    a = picture.astype(int)
    return (a[..., 2] > threshold) & (a[..., 2] >= a[..., 0] - 10)


class Fitter:
    W, H = 160, 120

    def __init__(self, model, fov_x, threshold, frames):
        self.model = model
        self.focal = 160 / np.tan(np.radians(fov_x) / 2)
        self.piv = pivots(model)
        self.frames = frames
        self.threshold = threshold
        self.targets = {}

    def render(self, cam, objects=None, hidden=()):
        objs = []
        for name in ORDER:
            if name in hidden:
                continue
            off = (objects or {}).get(name, (0, 0, 0))
            objs.append((name, object_matrix(self.piv[name], np.asarray(off, float))))
        c = camera(cam, self.focal / 2)
        c["cx"], c["cy"] = 80, 60
        return silhouette_fast(self.model, objs, c, self.W, self.H)

    def target(self, i):
        if i not in self.targets:
            m = chrome_mask(self.frames[i], self.threshold).astype(float)
            self.targets[i] = m.reshape(self.H, 2, self.W, 2).mean((1, 3))
        return self.targets[i]

    @staticmethod
    def iou(m, t):
        t = t > 0.5
        return float((m & t).sum() / max(1, (m | t).sum()))

    def fit(self, i, x0, unpack, steps, sigmas=(2, 1, 0.5), iters=400, prior=None, weight=0.0):
        """prior/weight: penalise distance from a predicted pose, in units of
        steps, so weakly observed angles cannot drift between pictures."""
        t = self.target(i)
        scale = np.asarray(steps, float)
        prior = None if prior is None else np.asarray(prior, float)
        blurred = {s: gaussian_filter(t, s) for s in sigmas}
        x = np.asarray(x0, float)
        step = np.asarray(steps, float)
        for s in sigmas:

            def loss(q):
                cam, objs = unpack(q)
                m = self.render(cam, objs).astype(float)
                err = ((gaussian_filter(m, s) - blurred[s]) ** 2).mean()
                if prior is not None:
                    err += weight * (((q - prior) / scale) ** 2).sum()
                return err

            simplex = np.array([x] + [x + np.eye(len(x))[k] * step for k in range(len(x))])
            r = minimize(
                loss,
                x,
                method="Nelder-Mead",
                options=dict(maxiter=iters, initial_simplex=simplex, xatol=1e-6, fatol=1e-12),
            )
            x = r.x
            step = step * 0.45
        cam, objs = unpack(x)
        return x, self.iou(self.render(cam, objs), t)


def fit_hidden(f, i, x0, unpack3, steps, prior=None, weight=0.0, sigmas=(3, 1.5, 0.75), iters=600):
    """Fitter.fit for unpack functions that also return hidden objects."""
    t = f.target(i)
    blurred = {s: gaussian_filter(t, s) for s in sigmas}
    x = np.asarray(x0, float)
    step = np.asarray(steps, float)
    scale = step.copy()
    prior = None if prior is None else np.asarray(prior, float)
    for s in sigmas:

        def loss(q):
            cam, objs, hid = unpack3(q)
            m = f.render(cam, objs, hid).astype(float)
            err = ((gaussian_filter(m, s) - blurred[s]) ** 2).mean()
            if prior is not None:
                err += weight * (((q - prior) / scale) ** 2).sum()
            return err

        simplex = np.array([x] + [x + np.eye(len(x))[k] * step for k in range(len(x))])
        r = minimize(
            loss,
            x,
            method="Nelder-Mead",
            options=dict(maxiter=iters, initial_simplex=simplex, xatol=1e-6, fatol=1e-12),
        )
        x = r.x
        step = step * 0.45
    cam, objs, hid = unpack3(x)
    return x, f.iou(f.render(cam, objs, hid), t)


def cam_unpack(q):
    yaw, pitch, roll, log_dist, tx, ty = q
    return [yaw, pitch, roll, float(np.exp(log_dist)), tx, ty], None


CAM_STEPS = [0.03, 0.03, 0.01, 0.06, 6, 6]
PRIOR_WEIGHT = 2e-4
RING_FIRST = 9  # the ring's near pass first fills the top of picture 9
EYE_ENTRY = 43.0  # camera z at picture 207: the eye's far opening spans ~60px
EYE_INSIDE = 2.0  # camera z at picture 209: inside the eye (letter faces at z=+-15)
SMOOTH = (0.002, 1.0, 1.0)  # spline residual per point: log distance, tx, ty


def track(f, out, order, seed):
    hist = [np.asarray(seed, float)]
    for i in order:
        guess = hist[-1] if len(hist) < 2 else hist[-1] + 0.5 * (hist[-1] - hist[-2])
        x, u = f.fit(i, guess, cam_unpack, CAM_STEPS, prior=guess, weight=PRIOR_WEIGHT)
        hist.append(x)
        out[i] = dict(q=x.tolist(), iou=u)
        print(f"{i} iou={u:.3f} q={np.round(x, 3).tolist()}", flush=True)


def flyin_unpack_factory(names):
    def unpack(q):
        cam, _ = cam_unpack(q[:6])
        objs = {"ring": (q[6], q[7], q[8])}
        for k, n in enumerate(names):
            objs[n] = (0.0, q[9 + 2 * k], q[10 + 2 * k])
        return cam, objs

    return unpack


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--mesh", type=Path, required=True)
    ap.add_argument("--frames", type=Path, required=True)
    ap.add_argument(
        "--state", type=Path, required=True, help="JSON read and updated by every stage"
    )
    ap.add_argument(
        "--stage",
        choices=("still", "hold", "dolly", "dolly2", "flyin", "flyin2", "flyin3", "export"),
        required=True,
    )
    ap.add_argument("--fov", type=float, default=50)
    ap.add_argument("--threshold", type=int, default=140)
    ap.add_argument("--poses", type=Path, help="export: C generator pose JSON")
    a = ap.parse_args()

    state = json.loads(a.state.read_text()) if a.state.exists() else {}
    state.setdefault("fov_x", a.fov)
    state.setdefault("frames", {})
    fr = {int(k): v for k, v in state["frames"].items()}
    f = Fitter(load(a.mesh), state["fov_x"], a.threshold, read_scene(a.frames))

    if a.stage == "still":
        dist = f.focal * 512 / 251
        best = None
        for yaw in (-0.05, 0.03):
            for pitch in (-0.15, -0.05):
                x, u = f.fit(
                    120,
                    [yaw, pitch, 0, np.log(dist), 0, 0],
                    cam_unpack,
                    [0.04, 0.04, 0.02, 0.1, 10, 10],
                    sigmas=(4, 2, 1, 0.5),
                    iters=800,
                )
                if best is None or u > best[1]:
                    best = (x, u)
        fr[120] = dict(q=best[0].tolist(), iou=best[1])
        print("still", best[1], np.round(best[0], 4).tolist())
    elif a.stage == "hold":
        track(f, fr, range(121, 161), fr[120]["q"])
        track(f, fr, range(119, 48, -1), fr[120]["q"])
    elif a.stage == "dolly":
        track(f, fr, range(161, 210), fr[160]["q"])
    elif a.stage == "dolly2":
        rot = np.mean([fr[i]["q"][:3] for i in range(150, 161)], 0)

        def unpack3(q):
            return [rot[0], rot[1], rot[2], float(np.exp(q[0])), q[1], q[2]], None

        seed = np.mean([np.asarray(fr[i]["q"])[[3, 4, 5]] for i in range(150, 161)], 0)
        hist = [seed]
        fitted = {}
        for i in range(161, 205):
            guess = hist[-1] if len(hist) < 2 else hist[-1] + 0.7 * (hist[-1] - hist[-2])
            x, u = f.fit(i, guess, unpack3, [0.04, 6, 6], prior=guess, weight=PRIOR_WEIGHT)
            hist.append(x)
            fitted[i] = x
            print(f"{i} iou={u:.3f} q={np.round(x, 3).tolist()}", flush=True)
        # Smooth path through the fitted pictures. The outline saturates once
        # the camera reaches the e, so the end is anchored: at 207 the camera
        # is at the eye's front opening, at 209 just inside the eye.
        from scipy.interpolate import UnivariateSpline

        eye = np.array([8.9, 1.8])
        anchors = {
            207: [np.log(EYE_ENTRY), eye[0], eye[1]],
            209: [np.log(EYE_INSIDE), eye[0], eye[1]],
        }
        xs = np.array([160] + list(fitted) + list(anchors), float)
        ys = np.array([seed] + [fitted[i] for i in fitted] + list(anchors.values()))
        w = np.ones(len(xs))
        w[0] = 20
        w[-2:] = 20
        splines = [
            UnivariateSpline(xs, ys[:, k], w=w, k=3, s=len(xs) * SMOOTH[k]) for k in range(3)
        ]
        for i in range(161, 210):
            q3 = [float(sp(i)) for sp in splines]
            cam, _ = unpack3(q3)
            u = f.iou(f.render(cam), f.target(i))
            fr[i] = dict(q=[rot[0], rot[1], rot[2], q3[0], q3[1], q3[2]], iou=u)
            print(
                f"smooth {i} iou={u:.3f} dist={np.exp(q3[0]):.1f} tx={q3[1]:.1f} ty={q3[2]:.1f}",
                flush=True,
            )
    elif a.stage == "flyin":
        # Coordinate descent: camera and ring together, then each letter's
        # (dy, dz) on its own, then a final camera/ring pass.
        names = LETTERS
        unpack = flyin_unpack_factory(names)
        x = np.concatenate([fr[49]["q"], [0, 0, 0], np.zeros(2 * len(names))])
        prev = x.copy()

        def sub(idx, base):
            def u(q):
                full = base.copy()
                full[idx] = q
                return unpack(full)

            return u

        for i in range(48, -1, -1):
            x = x + (x - prev) * 0.5
            prev_i = x.copy()
            head = list(range(9))
            q, _ = f.fit(i, x[head], sub(head, x), CAM_STEPS + [0.08, 10, 10], iters=500)
            x[head] = q
            for k in range(len(names)):
                idx = [9 + 2 * k, 10 + 2 * k]
                q, _ = f.fit(i, x[idx], sub(idx, x), [12, 12], sigmas=(1, 0.5), iters=120)
                x[idx] = q
            q, u = f.fit(
                i,
                x[head],
                sub(head, x),
                [0.01, 0.01, 0.005, 0.02, 2, 2, 0.02, 3, 3],
                sigmas=(1, 0.5),
                iters=300,
            )
            x[head] = q
            prev = prev_i if i < 48 else x.copy()
            fr[i] = dict(q=x.tolist(), iou=u, flyin=True)
            print(f"{i} iou={u:.3f} q={np.round(x, 2).tolist()}", flush=True)
            state["frames"] = {str(k): v for k, v in sorted(fr.items())}
            a.state.write_text(json.dumps(state))
    elif a.stage == "flyin2":
        import flyin_model as fm

        hold = fr[49]["q"]
        theta = fm.initial(hold)

        def total(th, pictures, sig):
            err = 0.0
            for i in pictures:
                cam, objs, hid = fm.pose(th, hold, i)
                m = f.render(cam, objs, hid).astype(float)
                err += ((gaussian_filter(m, sig) - blurred[sig][i]) ** 2).mean()
            return err / len(pictures)

        blurred = {
            s: {i: gaussian_filter(f.target(i), s) for i in range(49)} for s in (3, 1.5, 0.75)
        }
        step = fm.steps()
        for sig, pictures, iters in (
            (3, range(0, 49, 2), 2500),
            (1.5, range(0, 49, 2), 2500),
            (0.75, range(49), 2000),
        ):
            simplex = np.array(
                [theta] + [theta + np.eye(len(theta))[k] * step for k in range(len(theta))]
            )
            r = minimize(
                lambda th: total(th, list(pictures), sig),
                theta,
                method="Nelder-Mead",
                options=dict(maxiter=iters, initial_simplex=simplex, xatol=1e-6, fatol=1e-12),
            )
            theta = r.x
            step = step * 0.5
            state["flyin_theta"] = theta.tolist()
            print(
                f"sigma {sig}: loss {r.fun:.5f}",
                dict(zip(fm.NAMES[18:], np.round(theta[18:], 2).tolist())),
                flush=True,
            )
            a.state.write_text(
                json.dumps({**state, "frames": {str(k): v for k, v in sorted(fr.items())}})
            )
        for i in range(49):
            cam, objs, hid = fm.pose(theta, hold, i)
            u = f.iou(f.render(cam, objs, hid), f.target(i))
            fr[i] = dict(
                pose=dict(cam=cam, objects={k: list(v) for k, v in objs.items()}, hidden=hid), iou=u
            )
            print(f"{i} iou={u:.3f} hidden={hid}", flush=True)
    elif a.stage == "flyin3":
        import flyin_model as fm
        from scipy.signal import savgol_filter

        hold = fr[49]["q"]
        theta = np.asarray(state["flyin_theta"], float)

        def model_x(i):
            cam, objs, _ = fm.pose(theta, hold, i)
            return np.array([cam[0], cam[1], cam[2], np.log(cam[3]), cam[4], cam[5], *objs["ring"]])

        def unpack_for(i):
            _, objs, hid = fm.pose(theta, hold, i)
            hid = [h for h in hid if h != "ring"] + (["ring"] if i < RING_FIRST else [])

            def unpack(x):
                cam, _ = cam_unpack(x[:6])
                o = dict(objs)
                o["ring"] = (x[6], x[7], x[8])
                return cam, (o, hid)

            return unpack

        def render_for(unpack):
            def go(x):
                cam, (o, hid) = unpack(x)
                return cam, o, hid

            return go

        # Fitter.fit expects unpack -> (cam, objects); hide via a wrapper.
        steps = CAM_STEPS + [0.08, 12, 25]
        results = {}
        x = model_x(48)
        x[:6] = hold
        for i in range(48, -1, -1):
            unpack = unpack_for(i)

            def wrapped(q, unpack=unpack):
                cam, (o, hid) = unpack(q)
                return cam, {k: v for k, v in o.items()}, hid

            best = None
            for start in (x, model_x(i)):
                q, u = fit_hidden(f, i, start, wrapped, steps, prior=x, weight=PRIOR_WEIGHT * 0.5)
                if best is None or u > best[1]:
                    best = (q, u)
            x = best[0]
            results[i] = x
            print(
                f"{i} iou={best[1]:.3f} ring={np.round(x[6:], 2).tolist()} cam={np.round(x[:6], 3).tolist()}",
                flush=True,
            )
        xs = np.array([results[i] for i in range(49)])
        xs = savgol_filter(xs, 5, 2, axis=0)
        for i in range(49):
            cam, (o, hid) = unpack_for(i)(xs[i])
            u = f.iou(f.render(cam, o, hid), f.target(i))
            fr[i] = dict(
                pose=dict(
                    cam=cam, objects={k: list(map(float, v)) for k, v in o.items()}, hidden=hid
                ),
                iou=u,
            )
            print(f"smooth {i} iou={u:.3f}", flush=True)
    elif a.stage == "export":
        frames = []
        unpack = flyin_unpack_factory(LETTERS)
        for i in range(210):
            if "pose" in fr[i]:
                frames.append(dict(fr[i]["pose"], iou=fr[i]["iou"]))
                continue
            q = np.asarray(fr[i]["q"])
            cam, objs = unpack(q) if fr[i].get("flyin") else cam_unpack(q)
            frames.append(
                dict(
                    cam=cam, objects={k: list(v) for k, v in (objs or {}).items()}, iou=fr[i]["iou"]
                )
            )
        a.poses.write_text(json.dumps(dict(fov_x=state["fov_x"], frames=frames)))
        print("mean iou", np.mean([x["iou"] for x in frames]))
    state["frames"] = {str(k): v for k, v in sorted(fr.items())}
    a.state.write_text(json.dumps(state))


if __name__ == "__main__":
    main()
