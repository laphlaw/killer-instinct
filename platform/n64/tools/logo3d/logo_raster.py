import json, numpy as np
from PIL import Image, ImageDraw

ORDER = ["ring", "N", "i", "n1", "t", "e", "n2", "d", "o"]


def load(path):
    j = json.load(open(path))
    out = {}
    for k, v in j.items():
        a = np.array(v["verts"], float)
        out[k] = (a[:, :3], a[:, 3:], np.array(v["tris"], int))
    return out


def rot(yaw, pitch, roll):
    cy, sy = np.cos(yaw), np.sin(yaw)
    cp, sp = np.cos(pitch), np.sin(pitch)
    cr, sr = np.cos(roll), np.sin(roll)
    Ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    Rx = np.array([[1, 0, 0], [0, cp, -sp], [0, sp, cp]])
    Rz = np.array([[cr, -sr, 0], [sr, cr, 0], [0, 0, 1]])
    return Rz @ Rx @ Ry


def project(P, cam):
    # cam: dict R (world->cam rot), t (cam pos), f (focal px), cx, cy ; camera looks down -z
    q = (P - cam["t"]) @ cam["R"].T
    z = -q[:, 2]
    z = np.maximum(z, 1e-3)
    return np.stack(
        [cam["cx"] + cam["f"] * q[:, 0] / z, cam["cy"] - cam["f"] * q[:, 1] / z], -1
    ), -q[:, 2]


def silhouette(model, objs, cam, W=320, H=240):
    im = Image.new("L", (W, H), 0)
    d = ImageDraw.Draw(im)
    for name, M in objs:
        P, N, T = model[name]
        P = P @ M[:3, :3].T + M[:3, 3]
        uv, z = project(P, cam)
        if (z < 1).any():
            keep = (z[T] > 1).all(1)
            T = T[keep]
        for t in T:
            d.polygon([tuple(uv[i]) for i in t], fill=255)
    return np.asarray(im) > 0


def shade(model, objs, cam, W=320, H=240, light=(0.3, 0.5, 1)):
    L = np.array(light, float)
    L /= np.linalg.norm(L)
    polys = []
    for name, M in objs:
        P, N, T = model[name]
        P = P @ M[:3, :3].T + M[:3, 3]
        N = N @ M[:3, :3].T
        uv, z = project(P, cam)
        for t in T:
            if (z[t] < 1).any():
                continue
            n = N[t].mean(0)
            c = int(40 + 200 * max(0, n @ L))
            polys.append((z[t].mean(), [tuple(uv[i]) for i in t], c))
    im = Image.new("RGB", (W, H))
    d = ImageDraw.Draw(im)
    for _, p, c in sorted(polys, key=lambda x: -x[0]):
        d.polygon(p, fill=(c, c, min(255, c + 30)))
    return im


def pivots(model):
    """Object pivots (bounding-box centres) in model units; matches the C data."""
    return {k: (P.min(0) + P.max(0)) / 2 for k, (P, _, _) in model.items()}


def object_matrix(pivot, offset):
    """Same as build_model() in nintendo_logo3d.c (without the int16 scale):
    T(pivot + (0, dy, dz)) Rx(rx) T(-pivot)."""
    rx, dy, dz = offset
    c, s = np.cos(rx), np.sin(rx)
    R = np.array([[1, 0, 0], [0, c, -s], [0, s, c]])
    M = np.eye(4)
    M[:3, :3] = R
    M[:3, 3] = pivot + np.array([0, dy, dz]) - R @ pivot
    return M


def camera(p, focal):
    """p = yaw, pitch, roll, distance, tx, ty (the C LogoPose.cam layout)."""
    yaw, pitch, roll, dist, tx, ty = p
    R = rot(yaw, pitch, roll)
    pos = np.array([tx, ty, 0.0]) + R.T @ np.array([0, 0, dist])
    return dict(R=R, t=pos, f=focal, cx=160, cy=120)


def silhouette_fast(model, objs, cam, W=160, H=120):
    """Outline mask using only camera-facing triangles (same union for closed
    meshes, about half the draw calls). cam must already match W x H."""
    im = Image.new("L", (W, H), 0)
    d = ImageDraw.Draw(im)
    for name, M in objs:
        P, N, T = model[name]
        Pw = P @ M[:3, :3].T + M[:3, 3]
        FN = N[T].mean(1) @ M[:3, :3].T
        centre = Pw[T].mean(1)
        facing = ((cam["t"] - centre) * FN).sum(1) > 0
        uv, z = project(Pw, cam)
        T = T[facing & (z[T] > 1).all(1)]
        for t in uv[T]:
            d.polygon([tuple(t[0]), tuple(t[1]), tuple(t[2])], fill=255)
    return np.asarray(im) > 0
