"""Build the Killer Instinct logo for attract scene 85 and export JSON.

A clean redraw of the 1994 logo, laid out over the source's final frame:
the swooping K and I traced from a clean reference picture, and ILLER and
NSTINCT set in a squared sans (DIN Alternate Bold, stretched wide and
tightly spaced) close to
the source's lettering. Each letter of the two words is its own part so the
renderer can grow them in one by one.

Coordinates are source pixels of the final frame, x right, y up
(y = 240 - row), z toward the camera:
  I            the blade, rows 119..157, a 1.6 px sheet with chamfered edges
  iller_N      I L L E R, columns 74.3..141.5 (close beside the K's arm), rows 131..140
  nstinct_N    N S T I N C T, columns 170.5..288.5 (clear of the I's right
               edge, as in the source), rows 130..140 (the words are 1.2 px sheets)
Run: blender -b --factory-startup --python blender_ki_mesh.py -- <out.json>
"""

import bpy, bmesh, sys, json, math
import numpy as np

argv = sys.argv[sys.argv.index("--") + 1 :]
out = argv[0]
FONT = "/System/Library/Fonts/Supplemental/DIN Alternate Bold.ttf"
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
result = {}


def Y(row):
    return 240.0 - row


def bez(p0, p1, p2, n=10):
    t = np.linspace(0, 1, n)[:, None]
    p0, p1, p2 = map(np.array, (p0, p1, p2))
    return ((1 - t) ** 2 * p0 + 2 * (1 - t) * t * p1 + t**2 * p2).tolist()


def band(p0, p1, p2, w0, w1, n=12, round_end=False):
    """Outline (x, row) of a stroke along a quadratic Bezier whose width runs
    from w0 to w1, with a square start and a square or round end."""
    p0, p1, p2 = map(np.array, (p0, p1, p2))
    left, right = [], []
    for k in range(n):
        t = k / (n - 1)
        c = (1 - t) ** 2 * p0 + 2 * (1 - t) * t * p1 + t**2 * p2
        d = 2 * (1 - t) * (p1 - p0) + 2 * t * (p2 - p1)
        nrm = np.array([-d[1], d[0]]) / np.linalg.norm(d)
        w = (w0 + (w1 - w0) * t) / 2
        left.append(tuple(c + nrm * w))
        right.append(tuple(c - nrm * w))
    cap = []
    if round_end:
        # Half circle around the end, from the left side over the tip to the right.
        base = np.arctan2(nrm[1], nrm[0])
        r = w1 / 2
        cap = [
            tuple(p2 + r * np.array([np.cos(base - a), np.sin(base - a)]))
            for a in np.linspace(0, np.pi, 9)[1:-1]
        ]
    return left + cap + right[::-1]


# The K and I, traced from a clean reference picture and fitted to the logo's
# layout (trace_ki_letters.py). Points are (column, row).
OUTLINES = json.load(open(__file__.rsplit("/", 1)[0] + "/ki_letter_outlines.json"))


def finish(ob):
    bpy.ops.object.select_all(action="DESELECT")
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.convert(target="MESH")
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.remove_doubles(threshold=0.01)
    bpy.ops.mesh.dissolve_degenerate(threshold=0.02)  # slivers left by filling font curves
    bpy.ops.mesh.quads_convert_to_tris(quad_method="BEAUTY", ngon_method="BEAUTY")
    bpy.ops.object.mode_set(mode="OBJECT")
    return ob


def prism(name, pts_rows, depth, bevel, chamfer=False):
    """The outline extruded depth deep with bevelled edges: rounded, or with
    chamfer a single flat slope; with a chamfer the outline is pulled in by
    the bevel so the silhouette stays where it was drawn."""
    cu = bpy.data.curves.new(name, "CURVE")
    cu.dimensions = "2D"
    cu.fill_mode = "BOTH"
    sp = cu.splines.new("POLY")
    sp.points.add(len(pts_rows) - 1)
    sp.use_cyclic_u = True
    for p, (x, r) in zip(sp.points, pts_rows):
        p.co = (x, Y(r), 0, 1)
    cu.extrude = depth / 2 - bevel
    cu.bevel_depth = bevel
    cu.bevel_resolution = 0 if chamfer else 1
    if chamfer:
        cu.offset = -bevel
    ob = bpy.data.objects.new(name, cu)
    scene.collection.objects.link(ob)
    ob.location.z = depth / 2
    return finish(ob)


def fit_box(ob, x0, x1, row0, row1, z0):
    bpy.context.view_layer.update()
    pts = [ob.matrix_world @ __import__("mathutils").Vector(c) for c in ob.bound_box]
    lo = [min(p[i] for p in pts) for i in range(3)]
    hi = [max(p[i] for p in pts) for i in range(3)]
    sx = (x1 - x0) / (hi[0] - lo[0])
    sy = (Y(row0) - Y(row1)) / (hi[1] - lo[1])
    ob.scale = (ob.scale.x * sx, ob.scale.y * sy, ob.scale.z * sy)
    bpy.context.view_layer.update()
    pts = [ob.matrix_world @ __import__("mathutils").Vector(c) for c in ob.bound_box]
    ob.location.x += x0 - min(p.x for p in pts)
    ob.location.y += Y(row1) - min(p.y for p in pts)
    ob.location.z += z0 - min(p.z for p in pts)
    bpy.context.view_layer.update()


def word(name, body, box, depth, bevel):
    """The word fitted to its box as one mesh per letter, left to right.
    Each letter is set on its own and placed where the whole word's spacing
    puts it (its right edge where the word's prefix up to it ends), so no
    letter has to be cut out of the word's mesh."""
    from mathutils import Vector

    font = bpy.data.fonts.load(FONT, check_existing=True)

    def text(body_):
        cu = bpy.data.curves.new(name, "FONT")
        cu.body = body_
        cu.font = font
        cu.space_character = 0.82
        cu.resolution_u = 3
        ob = bpy.data.objects.new(name, cu)
        scene.collection.objects.link(ob)
        bpy.context.view_layer.update()
        return ob

    def xspan(ob):
        pts = [ob.matrix_world @ Vector(c) for c in ob.bound_box]
        return (
            min(p.x for p in pts),
            max(p.x for p in pts),
            min(p.y for p in pts),
            max(p.y for p in pts),
        )

    rights = []
    for k in range(len(body)):
        t = text(body[: k + 1])
        rights.append(xspan(t)[1])
        bpy.data.objects.remove(t)
    letters = []
    for k, ch in enumerate(body):
        ob = text(ch)
        ob.location.x += rights[k] - xspan(ob)[1]
        bpy.context.view_layer.update()
        letters.append(ob)
    spans = [xspan(o) for o in letters]
    lo_x, hi_x = min(s[0] for s in spans), max(s[1] for s in spans)
    lo_y, hi_y = min(s[2] for s in spans), max(s[3] for s in spans)
    x0, x1, row0, row1 = box
    sx = (x1 - x0) / (hi_x - lo_x)
    sy = (Y(row0) - Y(row1)) / (hi_y - lo_y)
    for ob in letters:
        cu = ob.data
        cu.extrude = (depth / 2 - bevel) / sy
        cu.bevel_depth = bevel / sy
        cu.bevel_resolution = 1
        ob.location.x = x0 + (ob.location.x - lo_x) * sx
        ob.location.y = Y(row1) + (ob.location.y - lo_y) * sy
        ob.location.z = depth / 2
        ob.scale = (sx, sy, sy)
    bpy.context.view_layer.update()
    return [finish(o) for o in letters]


def union(name, obs):
    """Boolean union of solids into the first, triangulated."""
    base = obs[0]
    base.name = name
    for other in obs[1:]:
        bpy.ops.object.select_all(action="DESELECT")
        bpy.context.view_layer.objects.active = base
        base.select_set(True)
        mod = base.modifiers.new("u", "BOOLEAN")
        mod.operation = "UNION"
        mod.object = other
        mod.solver = "EXACT"
        bpy.ops.object.modifier_apply(modifier=mod.name)
        bpy.data.objects.remove(other)
    bm = bmesh.new()
    bm.from_mesh(base.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.005)
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    bm.to_mesh(base.data)
    bm.free()
    return base


def subdivide(ob, cell=8.0):
    """Slice the letter's front and back faces on a cell-px grid, so they get
    interior vertices: the renderer computes chrome reflections per vertex,
    and a face with only its corners would reflect one flat colour. The
    thin side walls and chamfers are left as they are (their edges shared
    with the faces are split too, so there are no cracks)."""
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    xs = [v.co.x for v in bm.verts]
    ys = [v.co.y for v in bm.verts]
    for axis, lo, hi in ((0, min(xs), max(xs)), (1, min(ys), max(ys))):
        for k in range(int(math.floor(lo / cell)) + 1, int(math.ceil(hi / cell))):
            faces = [f for f in bm.faces if abs(f.normal.z) > 0.9]
            edges = list({e for f in faces for e in f.edges})
            verts = list({v for f in faces for v in f.verts})
            co = (k * cell, 0, 0) if axis == 0 else (0, k * cell, 0)
            no = (1, 0, 0) if axis == 0 else (0, 1, 0)
            bmesh.ops.bisect_plane(bm, geom=verts + edges + faces, plane_co=co, plane_no=no)
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    bm.to_mesh(ob.data)
    bm.free()


def export(name, ob, sharp=35):
    bpy.context.view_layer.update()
    subdivide(ob)
    me = ob.data
    for p in me.polygons:
        p.use_smooth = True
    me.set_sharp_from_angle(angle=math.radians(sharp))
    M = ob.matrix_world
    R = M.to_3x3()
    cn = me.corner_normals
    verts, tris, key = [], [], {}
    for p in me.polygons:
        tri = []
        for li in p.loop_indices:
            v = me.loops[li].vertex_index
            n = (R @ cn[li].vector).normalized()
            k = (v, round(n.x, 3), round(n.y, 3), round(n.z, 3))
            if k not in key:
                co = M @ me.vertices[v].co
                key[k] = len(verts)
                verts.append([co.x, co.y, co.z, n.x, n.y, n.z])
            tri.append(key[k])
        for j in range(1, len(tri) - 1):
            tris.append([tri[0], tri[j], tri[j + 1]])
    result[name] = dict(verts=verts, tris=tris)
    print("OBJ", name, len(verts), len(tris))


# Thin as blades, as in the source: 1.6 px sheets (1.2 px for the words) with
# flat chamfers, so edge-on they read as a thin bright line.
export("K", prism("K", OUTLINES["K"], 1.6, 0.7, chamfer=True))
export("I", prism("I", OUTLINES["I"], 1.6, 0.7, chamfer=True))
for k, ob in enumerate(word("iller", "ILLER", (74.3, 141.5, 131, 140.5), 1.2, 0.3)):
    export("iller_%d" % k, ob)
for k, ob in enumerate(word("nstinct", "NSTINCT", (170.5, 288.5, 130, 140.5), 1.2, 0.3)):
    export("nstinct_%d" % k, ob)
json.dump(result, open(out, "w"))
