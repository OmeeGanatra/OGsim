"""Builds the OGSIM prototype racer in Blender and exports public/assets/car/car.glb.

Run inside Blender:  exec(open('<repo>/tools/build_car.py').read())
Game axes are used throughout (x right, y up, z back, nose at -z); B() converts to Blender (nose +Y, up +Z),
which the glTF exporter turns back into the game frame.
"""
import bpy, bmesh, math, os
from mathutils import Vector, Matrix

OUT = os.path.join(os.path.dirname(os.path.abspath(bpy.path.abspath(globals().get('SCRIPT_PATH', __file__ if '__file__' in globals() else '')))), '..', 'public', 'assets', 'car', 'car.glb') if globals().get('SCRIPT_PATH') else None
EXPORT = globals().get('EXPORT', True)

# ---------------------------------------------------------------- scene reset
for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
for blk in (bpy.data.meshes, bpy.data.materials, bpy.data.collections):
    for b in list(blk): blk.remove(b)
scene = bpy.context.scene
link = scene.collection.objects.link

def ss(a, b, x):
    t = min(1.0, max(0.0, (x - a) / (b - a))); return t * t * (3 - 2 * t)
lerp = lambda a, b, t: a + (b - a) * t
sgn = lambda v: 1 if v > 0 else -1 if v < 0 else 0
B = lambda x, y, z: Vector((x, -z, y))
R, ARCH, WZ, TRACK = 0.33, 0.41, (-1.5, 1.4), 0.84

# ---------------------------------------------------------------- materials
def mat(name, col, metal=0.0, rough=0.5, coat=0.0, emit=None, estr=0.0):
    m = bpy.data.materials.new(name); m.use_nodes = True
    b = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    b.inputs['Base Color'].default_value = (*col, 1)
    b.inputs['Metallic'].default_value = metal; b.inputs['Roughness'].default_value = rough
    if 'Coat Weight' in b.inputs:
        b.inputs['Coat Weight'].default_value = coat; b.inputs['Coat Roughness'].default_value = 0.03
    if emit:
        b.inputs['Emission Color'].default_value = (*emit, 1); b.inputs['Emission Strength'].default_value = estr
    return m
M = {
    'paint': mat('paint', (0.8, 0.8, 0.8), 0.5, 0.35, 1.0),
    'carbon': mat('carbon', (0.012, 0.013, 0.016), 0.5, 0.42),
    'matte': mat('matte', (0.004, 0.004, 0.005), 0.0, 0.95),
    'glass': mat('glass', (0.004, 0.006, 0.01), 1.0, 0.03, 1.0),
    'rubber': mat('rubber', (0.012, 0.012, 0.013), 0.0, 0.88),
    'alloy': mat('alloy', (0.035, 0.037, 0.043), 1.0, 0.28),
    'steel': mat('steel', (0.3, 0.31, 0.33), 1.0, 0.35),
    'caliper': mat('caliper', (0.5, 0.012, 0.012), 0.3, 0.4),
    'head': mat('head', (1, 1, 1), 0, 0.2, 0, (1, 0.96, 0.86), 6.0),
    'tail': mat('tail', (0.15, 0.01, 0.01), 0, 0.3, 0, (1, 0.06, 0.02), 2.0),
    'chrome': mat('chrome', (0.75, 0.76, 0.78), 1.0, 0.12),
}

# ---------------------------------------------------------------- body surface
def halfW(z):
    nose = 1 - 0.46 * (1 - ss(-2.32, -1.65, z)) ** 2
    tail = 1 - 0.07 * ss(1.5, 2.35, z)
    waist = 1 - 0.05 * math.exp(-(((z - 0.15) / 0.75) ** 2))
    return 0.97 * nose * tail * waist
def deck(z): return 0.33 + 0.25 * ss(-2.3, -0.85, z) + 0.07 * ss(-0.85, 1.2, z) - 0.07 * ss(1.6, 2.35, z)
def topY(x, z):
    fx = math.exp(-(((abs(x) - 0.8) / 0.3) ** 2))
    return deck(z) + 0.3 * math.exp(-(((z + 1.5) / 0.6) ** 2)) * fx + 0.2 * math.exp(-(((z - 1.4) / 0.72) ** 2)) * fx
def bottomY(z):
    for zw in WZ:
        dz = z - zw
        if abs(dz) < ARCH: return R + math.sqrt(ARCH * ARCH - dz * dz)
    return 0.15
def bodySec(z, u):
    phi = (1 - abs(u)) * math.pi * 0.5; n = 4.5
    x = sgn(u) * halfW(z) * math.cos(phi) ** (2 / n)
    yb = bottomY(z); yt = max(topY(x, z), yb + 0.075)
    return x, yb + (yt - yb) * math.sin(phi) ** (2 / n)
def cabW(z): return 0.6 * (0.7 + 0.3 * ss(-1.0, -0.3, z)) * (1 - 0.6 * ss(0.5, 1.95, z))
def cabTop(z): return lerp(0.5, 1.05, ss(-1.05, -0.05, z) ** 0.8) if z < -0.05 else 1.05 - 0.44 * ss(0.3, 1.95, z)
def cabSec(z, u):
    phi = (1 - abs(u)) * math.pi * 0.5; n = 2.7
    return sgn(u) * cabW(z) * math.cos(phi) ** (2 / n), 0.42 + (cabTop(z) - 0.42) * math.sin(phi) ** (2 / n)
def cabMat(z, u):
    a = abs(u)
    if -0.97 < z < -0.17 and a < 0.47: return 1   # windscreen
    if -0.62 < z < 0.42 and 0.56 < a < 0.8: return 1  # side windows
    return 0

def rng(a, b, n, extra=()):
    return sorted([a + (b - a) * i / n for i in range(n + 1)] + [e for e in extra if a < e < b])

def new_obj(name, bm, mats):
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    ob = bpy.data.objects.new(name, me); link(ob)
    for m in mats: me.materials.append(M[m])
    return ob

def loft(name, zs, nt, sec, close_bottom, matfn, mats):
    bm = bmesh.new()
    rows = [[bm.verts.new(B(*sec(z, (c / nt) * 2 - 1), z)) for c in range(nt + 1)] for z in zs]
    def face(vs, mi):
        f = bm.faces.new(vs); f.material_index = mi; f.smooth = True
    for r in range(len(rows) - 1):
        zc = (zs[r] + zs[r + 1]) / 2
        for c in range(nt):
            face([rows[r][c], rows[r + 1][c], rows[r + 1][c + 1], rows[r][c + 1]], matfn(zc, ((c + 0.5) / nt) * 2 - 1))
        if close_bottom: face([rows[r][0], rows[r][nt], rows[r + 1][nt], rows[r + 1][0]], 1)
    for row, z0, zp in ((rows[0], zs[0], zs[0] - 0.05), (rows[-1], zs[-1], zs[-1] + 0.03)):
        p = bm.verts.new(B(0, (sec(z0, 0)[1] + sec(z0, 1)[1]) / 2, zp))
        for c in range(nt): face([row[c], row[c + 1], p], matfn(z0, 0))
        if close_bottom: face([row[nt], row[0], p], 1)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    if close_bottom and bm.calc_volume(signed=True) < 0: bmesh.ops.reverse_faces(bm, faces=bm.faces)
    return new_obj(name, bm, mats)

edges = [zw + s * ARCH + e for zw in WZ for s in (-1, 1) for e in (-0.002, 0.002)]
body = loft('car_body', rng(-2.3, 2.35, 200, edges), 96, bodySec, True, lambda z, u: 0, ['paint', 'matte'])
canopy = loft('canopy', rng(-1.02, 1.95, 90), 64, cabSec, False, cabMat, ['paint', 'glass'])

# ---------------------------------------------------------------- primitives
def cube(mat_name, c, size, rot=(0, 0, 0), name='part', coll=None):
    """c/size in game axes; rot = (pitch about x, yaw about up, roll about forward) in radians."""
    bm = bmesh.new(); bmesh.ops.create_cube(bm, size=1)
    ob = new_obj(name, bm, [mat_name])
    ob.location = B(*c); ob.scale = (size[0], size[2], size[1]); ob.rotation_euler = (rot[0], rot[2], rot[1])
    if coll is not None:
        scene.collection.objects.unlink(ob); coll.objects.link(ob)
    return ob

def prism(mat_name, profile, x0, x1, name='part'):
    """Side-view polygon [(z, y), ...] extruded across x0..x1."""
    bm = bmesh.new()
    a = [bm.verts.new(B(x0, y, z)) for z, y in profile]; b = [bm.verts.new(B(x1, y, z)) for z, y in profile]
    n = len(profile)
    bm.faces.new(a); bm.faces.new(list(reversed(b)))
    for i in range(n): bm.faces.new([a[i], b[i], b[(i + 1) % n], a[(i + 1) % n]])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return new_obj(name, bm, [mat_name])

def ellipsoid(mat_name, c, radii, name='part'):
    bm = bmesh.new(); bmesh.ops.create_uvsphere(bm, u_segments=24, v_segments=14, radius=1)
    for f in bm.faces: f.smooth = True
    ob = new_obj(name, bm, [mat_name]); ob.location = B(*c); ob.scale = (radii[0], radii[2], radii[1])
    return ob

def cyl(mat_name, c, r, length, axis='z', name='part', segs=24):
    """Cylinder along a game axis ('x', 'y' up, 'z' fore-aft)."""
    bm = bmesh.new(); bmesh.ops.create_cone(bm, cap_ends=True, segments=segs, radius1=r, radius2=r, depth=length)
    for f in bm.faces: f.smooth = len(f.verts) == 4
    ob = new_obj(name, bm, [mat_name]); ob.location = B(*c)
    ob.rotation_euler = {'y': (0, 0, 0), 'x': (0, math.pi / 2, 0), 'z': (math.pi / 2, 0, 0)}[axis]
    return ob

# ---------------------------------------------------------------- cut-outs (exact boolean against a collection)
cutters = bpy.data.collections.new('cutters'); scene.collection.children.link(cutters)
cut = lambda c, size, yaw=0.0: cube('matte', c, size, (0, yaw, 0), 'cut', cutters)
cut((0, 0.225, -2.25), (0.92, 0.085, 0.5))                       # nose intake slit
cut((0, 0.37, 2.36), (1.5, 0.14, 0.3))                           # rear outlet
cut((0, 0.72, 1.0), (1.5, 0.5, 0.006))                           # engine-cover shut line
for s in (-1, 1):
    cut((s * 0.63, 0.43, -2.03), (0.27, 0.11, 0.36), s * math.radians(-22))  # headlight pocket
    cut((s * 0.97, 0.47, -0.70), (0.30, 0.20, 0.50))             # side vent behind the front wheel
    for k in range(5): cut((s * 0.80, 0.81, -1.74 + 0.1 * k), (0.30, 0.12, 0.035))  # fender louvres
    cut((s * 0.75, 0.55, -0.72), (0.6, 0.9, 0.006))              # door shut lines
    cut((s * 0.75, 0.55, 0.55), (0.6, 0.9, 0.006))
mod = body.modifiers.new('cut', 'BOOLEAN')
mod.operation = 'DIFFERENCE'; mod.operand_type = 'COLLECTION'; mod.collection = cutters; mod.solver = 'EXACT'
if hasattr(mod, 'material_mode'): mod.material_mode = 'TRANSFER'
bpy.context.view_layer.update()
dg = bpy.context.evaluated_depsgraph_get()
cut_mesh = bpy.data.meshes.new_from_object(body.evaluated_get(dg))
body.modifiers.remove(mod)
old = body.data; body.data = cut_mesh; bpy.data.meshes.remove(old)
for o in list(cutters.objects): bpy.data.objects.remove(o, do_unlink=True)
bpy.data.collections.remove(cutters)
assert len(body.data.polygons) > 1000, 'boolean removed the body'

# ---------------------------------------------------------------- bolt-on parts
parts = [canopy]
P = parts.append
P(cube('carbon', (0, 0.135, -2.2), (1.9, 0.02, 0.46)))                                  # splitter

# Wheel-well tubs: cylinders around each axle, clipped to a slightly shrunk copy of the body so they never show through the skin.
shrunk_bm = bmesh.new(); shrunk_bm.from_mesh(body.data); shrunk_bm.normal_update()
for v in shrunk_bm.verts: v.co -= v.normal * 0.015
shrunk = new_obj('shrunk', shrunk_bm, ['matte'])
for zw in WZ:
    for s in (-1, 1):
        tub = cyl('matte', (s * 0.72, R, zw), ARCH + 0.03, 0.56, 'x', name='tub', segs=40)
        m = tub.modifiers.new('clip', 'BOOLEAN'); m.operation = 'INTERSECT'; m.object = shrunk; m.solver = 'EXACT'
        bpy.context.view_layer.update()
        me = bpy.data.meshes.new_from_object(tub.evaluated_get(bpy.context.evaluated_depsgraph_get()))
        tub.modifiers.remove(m); old = tub.data; tub.data = me; bpy.data.meshes.remove(old)
        tub.data.materials.clear(); tub.data.materials.append(M['matte'])
        if len(tub.data.polygons): P(tub)
        else: bpy.data.objects.remove(tub, do_unlink=True)
bpy.data.objects.remove(shrunk, do_unlink=True)
P(cube('carbon', (0, 0.24, 2.2), (1.6, 0.012, 0.46), (math.radians(14), 0, 0)))         # diffuser ramp
for k in range(7): P(cube('carbon', (-0.66 + 0.22 * k, 0.21, 2.24), (0.012, 0.15, 0.4)))  # diffuser strakes
P(cube('tail', (0, 0.5, 2.36), (1.46, 0.035, 0.05)))                                     # light bar
P(cube('tail', (0, 0.2, 2.44), (0.07, 0.09, 0.03)))                                      # rain light
P(ellipsoid('paint', (0, 1.065, 0.42), (0.17, 0.075, 0.42)))                             # roof intake
P(cube('matte', (0, 1.075, 0.03), (0.2, 0.06, 0.03)))
P(prism('paint', [(0.95, 0.82), (2.12, 0.6), (2.12, 1.0), (1.45, 0.985)], -0.011, 0.011))  # shark fin
P(cyl('carbon', (0.16, 1.14, 0.75), 0.006, 0.26, 'y', segs=8))                           # antenna
P(cyl('caliper', (0.34, 0.3, -2.36), 0.03, 0.02, 'z', segs=16))                          # tow eye
for s in (-1, 1):
    P(cube('carbon', (s * 0.985, 0.165, -0.05), (0.035, 0.07, 1.86)))                    # side skirt
    P(cube('carbon', (s * 0.93, 0.34, -1.98), (0.2, 0.012, 0.3), (math.radians(-12), 0, s * math.radians(-18))))  # dive plane
    for k in range(3): P(cyl('head', (s * (0.56 + 0.055 * k), 0.425, -2.1 + 0.03 * k), 0.022, 0.05, 'z', segs=12))  # LEDs
    P(ellipsoid('paint', (s * 0.76, 0.865, -0.6), (0.085, 0.05, 0.07)))                  # mirror
    P(cube('carbon', (s * 0.66, 0.83, -0.6), (0.16, 0.018, 0.04)))
    P(cyl('chrome', (s * 0.26, 0.37, 2.33), 0.05, 0.14, 'z'))                            # exhaust
    P(prism('paint', [(1.92, 0.86), (2.56, 0.86), (2.56, 1.24), (2.32, 1.27), (1.92, 1.1)], s * 0.9 - 0.008, s * 0.9 + 0.008))  # endplate
    P(prism('carbon', [(1.82, 0.6), (2.0, 0.6), (2.3, 1.16), (2.06, 1.2), (1.9, 0.95)], s * 0.36 - 0.012, s * 0.36 + 0.012))   # swan neck

def airfoil(chord, thick, x0, x1, c, aoa):
    pts = []
    for i in range(15):
        t = i / 14; x = 0.5 * (1 - math.cos(math.pi * t))
        yt = 5 * thick * (0.2969 * math.sqrt(x) - 0.126 * x - 0.3516 * x * x + 0.2843 * x ** 3 - 0.1036 * x ** 4)
        pts.append((x, yt - 0.06 * math.sin(math.pi * x)))
    lower = [(x, -yt * 0.35 - 0.06 * math.sin(math.pi * x)) for x, yt in ((p[0], p[1] + 0.06 * math.sin(math.pi * p[0])) for p in pts)]
    loop = pts + list(reversed(lower[1:-1]))
    ca, sa = math.cos(aoa), math.sin(aoa)
    prof = [(c[2] + (x - 0.5) * chord * ca + y * chord * sa, c[1] - (x - 0.5) * chord * sa + y * chord * ca) for x, y in loop]
    ob = prism('carbon', prof, x0, x1)
    for p in ob.data.polygons: p.use_smooth = len(p.vertices) == 4
    return ob
P(airfoil(0.44, 0.1, -0.892, 0.892, (0, 1.1, 2.18), math.radians(9)))
P(airfoil(0.17, 0.1, -0.892, 0.892, (0, 1.17, 2.44), math.radians(32)))

# join every static part into the body
bpy.ops.object.select_all(action='DESELECT')
for o in parts: o.select_set(True)
body.select_set(True); bpy.context.view_layer.objects.active = body
bpy.ops.object.join()
for p in body.data.polygons: p.use_smooth = True
body.data.set_sharp_from_angle(angle=math.radians(36))

# Livery UVs: top view in the lower half of the atlas, right and left flanks in two strips above it.
uv = body.data.uv_layers.new(name='livery')
for poly in body.data.polygons:
    n = poly.normal
    for li in poly.loop_indices:
        co = body.data.vertices[body.data.loops[li].vertex_index].co
        f = (co.y + 2.45) / 4.9; h = min(1.0, max(0.0, co.z / 1.3))
        if n.z > 0.5: uv.data[li].uv = ((co.x + 1.05) / 2.1, f * 0.5)
        elif n.x >= 0: uv.data[li].uv = (f, 0.5 + h * 0.25)
        else: uv.data[li].uv = (1 - f, 0.75 + h * 0.25)

# ---------------------------------------------------------------- wheels
def lathe(profile, steps=56):
    """Revolve [(radius, offset along axle)] around the axle (Blender X)."""
    bm = bmesh.new(); rings = []
    for k in range(steps):
        a = 2 * math.pi * k / steps
        rings.append([bm.verts.new((w, r * math.cos(a), r * math.sin(a))) for r, w in profile])
    for k in range(steps):
        r0, r1 = rings[k], rings[(k + 1) % steps]
        for i in range(len(profile) - 1): bm.faces.new([r0[i], r0[i + 1], r1[i + 1], r1[i]]).smooth = True
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return bm

TYRE = [(0.214, -0.165), (0.262, -0.174), (0.3, -0.168), (0.322, -0.14), (0.33, -0.105), (0.33, 0.105), (0.322, 0.14), (0.3, 0.168), (0.262, 0.174), (0.214, 0.165)]
BARREL = [(0.214, -0.165), (0.224, -0.158), (0.224, -0.146), (0.204, -0.125), (0.198, 0.0), (0.2, 0.118), (0.224, 0.146), (0.224, 0.158), (0.214, 0.165)]

def wheel(name, x, zg, outer):
    """outer = +1 for a right-hand wheel (face points to +X)."""
    obs = [new_obj('t', lathe(TYRE), ['rubber']), new_obj('b', lathe(BARREL, 40), ['alloy'])]
    face = outer * 0.105
    for k in range(10):   # ten spokes in five pairs
        a = 2 * math.pi * (k // 2) / 5 + (0.17 if k % 2 else -0.17)
        bm = bmesh.new(); bmesh.ops.create_cube(bm, size=1)
        bmesh.ops.scale(bm, vec=(0.03, 0.03, 0.15), verts=bm.verts)
        bmesh.ops.translate(bm, vec=(face - outer * 0.012, 0, 0.128), verts=bm.verts)
        bmesh.ops.rotate(bm, cent=(0, 0, 0), matrix=Matrix.Rotation(a, 3, 'X'), verts=bm.verts)
        obs.append(new_obj('s', bm, ['alloy']))
    for mname, r, ln, off in (('alloy', 0.062, 0.05, face - outer * 0.01), ('chrome', 0.028, 0.03, face + outer * 0.02), ('steel', 0.172, 0.028, -outer * 0.03)):
        bm = bmesh.new(); bmesh.ops.create_cone(bm, cap_ends=True, segments=28, radius1=r, radius2=r, depth=ln)
        bmesh.ops.rotate(bm, cent=(0, 0, 0), matrix=Matrix.Rotation(math.pi / 2, 3, 'Y'), verts=bm.verts)
        bmesh.ops.translate(bm, vec=(off, 0, 0), verts=bm.verts)
        for f in bm.faces: f.smooth = len(f.verts) == 4
        obs.append(new_obj('h', bm, [mname]))
    bpy.ops.object.select_all(action='DESELECT')
    for o in obs: o.select_set(True)
    bpy.context.view_layer.objects.active = obs[0]; bpy.ops.object.join()
    w = bpy.context.active_object; w.name = name; w.location = B(x, R, zg)
    for p in w.data.polygons: p.use_smooth = True
    w.data.set_sharp_from_angle(angle=math.radians(35))
    hub = cube('caliper', (x - outer * 0.03, R + 0.03, zg + 0.15), (0.07, 0.1, 0.17), name='hub' + name[5:])
    return w, hub

extras = []
for name, x, zg in (('wheel_fl', -TRACK, WZ[0]), ('wheel_fr', TRACK, WZ[0]), ('wheel_rl', -TRACK, WZ[1]), ('wheel_rr', TRACK, WZ[1])):
    extras += wheel(name, x, zg, sgn(x))

print('car_body', len(body.data.polygons), 'faces;', 'total tris ~', sum(len(o.data.loop_triangles) or (o.data.calc_loop_triangles() or len(o.data.loop_triangles)) for o in [body] + extras))

if EXPORT and OUT:
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.object.select_all(action='DESELECT')
    for o in [body] + extras: o.select_set(True)
    bpy.ops.export_scene.gltf(filepath=OUT, use_selection=True, export_format='GLB', export_apply=True, export_yup=True)
    print('exported', os.path.normpath(OUT), os.path.getsize(OUT) // 1024, 'KB')
