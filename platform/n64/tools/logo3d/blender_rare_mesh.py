"""Build the solid Rareware badge of attract scene 77 and export JSON.

A gold slab: a flat bevelled rim with sharp edges round a recessed navy panel,
the raised gold R on the panel, and a plain gold back with a rounded edge. The RAREWARE
lettering is a decal the renderer draws on the panel. The proportions were
measured on the source's first picture, where the badge faces the camera
(build_rare_data.py); the R is made of lines and arcs fitted there.

Units are screen pixels at that size, x right, y up, z toward the camera,
centred on the badge. Output: {"gold": ..., "navy": ..., "r": ..., "rim": ...}, each
{verts, tris}, each vertex x, y, z, nx, ny, nz.
Run: blender -b --factory-startup --python blender_rare_mesh.py -- <shape.json> <out.json>
"""

import bmesh
import bpy
import json
import math
import sys

argv = sys.argv[sys.argv.index("--") + 1 :]
shape, out = json.load(open(argv[0])), argv[1]
CELL = 14.0  # cap faces are sliced on this grid: reflections are per vertex
CORNER = 8  # segments per rounded corner
SIDES = (3, 4)  # segments along the straight top/bottom and left/right sides

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene


def rounded(hw, hh, rad, dy=0.0):
    """Points round a rounded rectangle, counter-clockwise from the right side;
    every ring has the same count, so rings join with quads."""
    pts = []
    corners = (
        (hw - rad, hh - rad, 0),
        (-(hw - rad), hh - rad, 90),
        (-(hw - rad), -(hh - rad), 180),
        (hw - rad, -(hh - rad), 270),
    )
    for k, (cx, cy, a0) in enumerate(corners):
        for j in range(CORNER + 1):
            t = math.radians(a0 + 90.0 * j / CORNER)
            pts.append((cx + rad * math.cos(t), cy + dy + rad * math.sin(t)))
        nx, ny, _ = corners[(k + 1) % 4]
        segments = SIDES[0] if k % 2 == 0 else SIDES[1]
        # from this corner's end to the next corner's start
        x0, y0 = pts[-1]
        a1 = math.radians(a0 + 90)
        x1, y1 = nx + rad * math.cos(a1), ny + dy + rad * math.sin(a1)
        for s in range(1, segments):
            pts.append((x0 + (x1 - x0) * s / segments, y0 + (y1 - y0) * s / segments))
    return pts


def ring_lerp(a, b, u):
    return tuple(p + (q - p) * u for p, q in zip(a, b))


s = shape
outer = (s["hw"], s["hh"], s["rad"])
c, dy = s["chamfer"], s["panel_dy"]
panel = (s["panel_hw"], s["panel_hh"], s["panel_rad"], dy)
rim_in = (panel[0] + c, panel[1] + c, panel[2] + c, dy)
E, HT, PZ = s["edge"], s["half_thick"], s["panel_z"]


def inset(d):
    return (outer[0] - d, outer[1] - d, outer[2] - d)


# The profile from the back cap's edge round to the panel's edge: (ring, z).
# The back's edge is rounded; the front's is sharp, and the rim is one flat
# bevel from it to the panel, so each side of it takes one even shade, as in
# the source.
profile = [(inset(E), -HT)]
for deg in (30, 60):
    t = math.radians(deg)
    profile.append((inset(E * (1 - math.sin(t))), -(HT - E) - E * math.cos(t)))
profile += [
    (inset(0), -(HT - E)),
    (inset(0), s["rim_out_z"]),
    (rim_in, s["rim_in_z"]),
    (panel, PZ),
]
RIM = 4  # the profile step that is the rim's face

bm = bmesh.new()
# Materials: 0 the gold slab, 1 the navy panel, 2 the R, 3 the rim's face.
layer = bm.faces.layers.int.new("mat")
rings = [[bm.verts.new((x, y, z)) for x, y in rounded(*r)] for r, z in profile]
rim_faces = []
for k, (a, b) in enumerate(zip(rings, rings[1:])):
    n = len(a)
    for i in range(n):
        f = bm.faces.new((a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]))
        if k == RIM:
            rim_faces.append(f)
bm.faces.new(list(reversed(rings[0])))
navy = bm.faces.new(rings[-1])
bm.normal_update()


def cap_faces(bm, z):
    bm.normal_update()
    return [
        f
        for f in bm.faces
        if abs(f.normal.z) > 0.98 and all(abs(v.co.z - z) < 1e-4 for v in f.verts)
    ]


def slice_cap(bm, z):
    """Slice the flat faces at height z on the CELL grid."""
    faces = cap_faces(bm, z)
    xs = [v.co.x for f in faces for v in f.verts]
    ys = [v.co.y for f in faces for v in f.verts]
    for axis, lo, hi in ((0, min(xs), max(xs)), (1, min(ys), max(ys))):
        for k in range(int(math.floor(lo / CELL)) + 1, int(math.ceil(hi / CELL))):
            faces = cap_faces(bm, z)
            geom = (
                list({e for f in faces for e in f.edges})
                + list({v for f in faces for v in f.verts})
                + faces
            )
            co = (k * CELL, 0, z) if axis == 0 else (0, k * CELL, z)
            no = (1, 0, 0) if axis == 0 else (0, 1, 0)
            bmesh.ops.bisect_plane(bm, geom=geom, plane_co=co, plane_no=no)


def finish(bm, name):
    me = bpy.data.meshes.new(name)
    bmesh.ops.triangulate(bm, faces=bm.faces[:], quad_method="BEAUTY", ngon_method="BEAUTY")
    bm.to_mesh(me)
    bm.free()
    for p in me.polygons:
        p.use_smooth = True
    me.set_sharp_from_angle(angle=math.radians(34))
    return me


for f in bm.faces:
    f[layer] = 0
navy[layer] = 1
for f in rim_faces:
    f[layer] = 3
slice_cap(bm, -HT)
slice_cap(bm, PZ)

# The raised R, from its outline (counter-clockwise), on the panel.
r = s["R"]
pts = [tuple(p) for p in r["outline"]]
top = [bm.verts.new((x, y, PZ + r["height"])) for x, y in pts]
low = [bm.verts.new((x, y, PZ)) for x, y in pts]
rface = bm.faces.new(top)
rface[layer] = 2
n = len(pts)
for i in range(n):
    f = bm.faces.new((low[i], low[(i + 1) % n], top[(i + 1) % n], top[i]))
    f[layer] = 2
bm.normal_update()
if rface.normal.z < 0:
    rface.normal_flip()
slice_cap(bm, PZ + r["height"])
bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
bm.normal_update()

me = finish(bm, "badge")
mat = me.attributes["mat"].data
cn = me.corner_normals
result = {}
for name, want in (("gold", 0), ("navy", 1), ("r", 2), ("rim", 3)):
    verts, tris, key = [], [], {}
    for p in me.polygons:
        if mat[p.index].value != want:
            continue
        tri = []
        for li in p.loop_indices:
            v = me.loops[li].vertex_index
            nn = cn[li].vector.normalized()
            k = (v, round(nn.x, 3), round(nn.y, 3), round(nn.z, 3))
            if k not in key:
                co = me.vertices[v].co
                key[k] = len(verts)
                verts.append([co.x, co.y, co.z, nn.x, nn.y, nn.z])
            tri.append(key[k])
        tris.append(tri)
    result[name] = dict(verts=verts, tris=tris)
    print("OBJ", name, len(verts), len(tris))
json.dump(result, open(out, "w"))
