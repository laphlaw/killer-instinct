# Build extruded Nintendo racetrack logo meshes from the SVG and export JSON.
import bpy, sys, json, math
from mathutils import Vector

argv = sys.argv[sys.argv.index("--") + 1 :]
svg, out = argv[0], argv[1]
res = int(argv[2])
letter_depth = float(argv[3])
ring_depth = float(argv[4])
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_curve.svg(filepath=svg)
curves = [o for o in bpy.context.scene.objects if o.type == "CURVE"]
items = []
for o in curves:
    M = o.matrix_world
    for s in o.data.splines:
        pts = [
            (
                M @ p.co,
                M @ p.handle_left,
                M @ p.handle_right,
                p.handle_left_type,
                p.handle_right_type,
            )
            for p in s.bezier_points
        ]
        xs = [p[0].x for p in pts]
        ys = [p[0].y for p in pts]
        items.append(
            dict(pts=pts, cyc=s.use_cyclic_u, x0=min(xs), x1=max(xs), y0=min(ys), y1=max(ys))
        )
gx0 = min(i["x0"] for i in items)
gx1 = max(i["x1"] for i in items)
gy1 = max(i["y1"] for i in items)
W = gx1 - gx0
k = 600.0 / W  # back to SVG px
for i in items:
    i["nx0"] = (i["x0"] - gx0) / W
    i["nx1"] = (i["x1"] - gx0) / W
    i["cx"] = (i["nx0"] + i["nx1"]) / 2
items.sort(key=lambda i: -(i["x1"] - i["x0"]) * (i["y1"] - i["y0"]))
bg, outer, inner = items[0], items[1], items[2]
rest = items[3:]
letters = [
    ("N", 0.158, 0.262),
    ("i", 0.279, 0.309),
    ("n1", 0.325, 0.412),
    ("t", 0.412, 0.474),
    ("e", 0.470, 0.558),
    ("n2", 0.567, 0.654),
    ("d", 0.663, 0.747),
    ("o", 0.757, 0.844),
    ("reg", 0.830, 0.870),
]
groups = {"ring": [outer, inner]}
for it in rest:
    if it["nx0"] > 0.82 and it["nx1"] < 0.87 and it["y0"] > bg["y0"] + (bg["y1"] - bg["y0"]) * 0.55:
        name = "reg"
    else:
        name = min(letters[:-1], key=lambda L: abs((L[1] + L[2]) / 2 - it["cx"]))[0]
    groups.setdefault(name, []).append(it)
# centre: ring centre
cx = (outer["x0"] + outer["x1"]) / 2
cy = (outer["y0"] + outer["y1"]) / 2
result = {}
for name, its in groups.items():
    cu = bpy.data.curves.new(name, "CURVE")
    cu.dimensions = "2D"
    cu.fill_mode = "BOTH"
    cu.resolution_u = (
        max(1, res // 2) if name == "reg" else res
    )  # the registered mark is tiny: fewer curve steps
    for it in its:
        sp = cu.splines.new("BEZIER")
        sp.bezier_points.add(len(it["pts"]) - 1)
        sp.use_cyclic_u = it["cyc"]
        for bp, (co, hl, hr, tl, tr) in zip(sp.bezier_points, it["pts"]):
            f = lambda v: Vector(((v.x - cx) * k, (v.y - cy) * k, 0))
            bp.co = f(co)
            bp.handle_left = f(hl)
            bp.handle_right = f(hr)
            bp.handle_left_type = tl
            bp.handle_right_type = tr
    cu.extrude = (ring_depth if name == "ring" else letter_depth) / 2
    ob = bpy.data.objects.new(name, cu)
    bpy.context.scene.collection.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.convert(target="MESH")
    me = ob.data
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.remove_doubles(threshold=0.01)
    bpy.ops.mesh.dissolve_limited(angle_limit=math.radians(1))
    bpy.ops.mesh.quads_convert_to_tris(quad_method="BEAUTY", ngon_method="BEAUTY")
    bpy.ops.object.mode_set(mode="OBJECT")
    ob.select_set(False)
    me = ob.data
    # flat-ish shading: smooth sides where angle<40deg
    for p in me.polygons:
        p.use_smooth = True
    try:
        me.set_sharp_from_angle(angle=math.radians(40))
    except Exception as e:
        print("sharp", e)
    cn = me.corner_normals
    verts = []
    idx = []
    key = {}
    for p in me.polygons:
        tri = []
        for li in p.loop_indices:
            v = me.loops[li].vertex_index
            n = cn[li].vector
            kk = (v, round(n.x, 3), round(n.y, 3), round(n.z, 3))
            if kk not in key:
                key[kk] = len(verts)
                co = me.vertices[v].co
                verts.append([co.x, co.y, co.z, n.x, n.y, n.z])
            tri.append(key[kk])
        idx.append(tri)
    result[name] = dict(verts=verts, tris=idx)
    print("OBJ", name, len(verts), len(idx))
json.dump(result, open(out, "w"))
