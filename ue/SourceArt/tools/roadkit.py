"""Mumbai-style expressway road kit for Unreal (spline-mesh modules).

Run inside Blender:  KIT_DIR='<repo>/ue/SourceArt'; exec(open(KIT_DIR + '/tools/roadkit.py').read())
Every module runs along +X from x=0 (Unreal spline-mesh forward axis), road surface at z=0, metres.
UV0 is world-scaled (1 UV unit = 1 m) so tiling asphalt/concrete materials line up across modules;
on the road surface V is the lateral offset from the centreline, which the UE material uses to paint lane lines.
"""
import bpy, bmesh, math, os

KIT_DIR = globals().get('KIT_DIR')
EXPORT = globals().get('EXPORT', True)
OUT = os.path.join(KIT_DIR, 'RoadKit') if KIT_DIR else None

# ------------------------------------------------------------ cross-section (IRC-style, 3 lanes each way)
LANE, LANES = 3.5, 3
MEDIAN = 0.6          # double New Jersey barrier base
IN_SH, OUT_SH = 0.6, 1.5  # inner / outer paved shoulder
PARAPET = 0.45        # edge barrier base width
CARRIAGE = IN_SH + LANES * LANE + OUT_SH
HALF = MEDIAN / 2 + CARRIAGE + PARAPET   # half deck width (13.35 m)

for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
for blk in (bpy.data.meshes, bpy.data.materials):
    for b in list(blk): blk.remove(b)
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'; scene.unit_settings.scale_length = 1.0


def mat(name, col, rough=0.8, metal=0.0, emit=None):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    b = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    b.inputs['Base Color'].default_value = (*col, 1); b.inputs['Roughness'].default_value = rough
    b.inputs['Metallic'].default_value = metal
    if emit:
        b.inputs['Emission Color'].default_value = (*emit, 1); b.inputs['Emission Strength'].default_value = 8
    return m

MATS = {
    'M_Asphalt': mat('M_Asphalt', (0.05, 0.05, 0.052), 0.85),
    'M_Concrete': mat('M_Concrete', (0.42, 0.41, 0.38), 0.9),
    'M_BarrierPaint': mat('M_BarrierPaint', (0.55, 0.55, 0.52), 0.7),
    'M_Steel': mat('M_Steel', (0.45, 0.46, 0.48), 0.4, 1.0),
    'M_LampGlass': mat('M_LampGlass', (1, 0.95, 0.85), 0.2, 0, (1.0, 0.9, 0.75)),
    'M_SignGreen': mat('M_SignGreen', (0.0, 0.25, 0.1), 0.5),
}


def new_obj(name, bm, mats):
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    for m in mats: me.materials.append(MATS[m])
    ob = bpy.data.objects.new(name, me); scene.collection.objects.link(ob)
    return ob


def sweep(bm, uv, profile, length, segs, mi, closed=False, x0=0.0):
    """Extrude a cross-section [(y, z), ...] along +X. UV: u = x, v = running distance along the profile."""
    pts = profile + ([profile[0]] if closed else [])
    dist = [0.0]
    for a, b in zip(pts, pts[1:]): dist.append(dist[-1] + math.dist(a, b))
    rows = [[bm.verts.new((x0 + length * i / segs, y, z)) for y, z in pts] for i in range(segs + 1)]
    for i in range(segs):
        for j in range(len(pts) - 1):
            f = bm.faces.new((rows[i][j], rows[i + 1][j], rows[i + 1][j + 1], rows[i][j + 1]))
            f.material_index = mi
            xs = (rows[i][0].co.x, rows[i + 1][0].co.x)
            for loop, (xu, d) in zip(f.loops, ((xs[0], dist[j]), (xs[1], dist[j]), (xs[1], dist[j + 1]), (xs[0], dist[j + 1]))):
                loop[uv].uv = (xu, d)
    return rows


def finish(ob, smooth_angle=30):
    me = ob.data
    for p in me.polygons: p.use_smooth = True
    me.set_sharp_from_angle(angle=math.radians(smooth_angle))
    bm = bmesh.new(); bm.from_mesh(me)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me); bm.free()
    return ob


def nj_profile(base, height=0.9):
    """New Jersey barrier face, from the road side at y=0 into the barrier (+y)."""
    return [(0, 0), (0, 0.075), (0.18, 0.33), (0.225, height)]


def road_module(name, length=20.0, elevated=True, segs=20):
    bm = bmesh.new(); uv = bm.loops.layers.uv.new('UVMap')
    # road surface: lateral V = signed metres from the centreline (the material paints lanes from it)
    rows = [[bm.verts.new((length * i / segs, y, 0.0)) for y in (-HALF + PARAPET, -MEDIAN / 2, MEDIAN / 2, HALF - PARAPET)] for i in range(segs + 1)]
    for i in range(segs):
        for j in (0, 2):
            f = bm.faces.new((rows[i][j], rows[i][j + 1], rows[i + 1][j + 1], rows[i + 1][j])); f.material_index = 0
            for loop in f.loops: loop[uv].uv = (loop.vert.co.x, loop.vert.co.y)
    # median: double-sided New Jersey barrier
    half = nj_profile(MEDIAN)
    med = [(-MEDIAN / 2 + y, z) for y, z in half] + [(MEDIAN / 2 - y, z) for y, z in reversed(half)]
    sweep(bm, uv, med, length, segs, 2)
    # edge parapets: NJ face toward traffic, flat top, vertical back flush with the deck edge
    for s in (-1, 1):
        face = [(s * (HALF - PARAPET + y), z) for y, z in nj_profile(PARAPET)]
        prof = face + [(s * HALF, 0.9), (s * HALF, -0.3 if elevated else -0.6)]
        if s > 0: prof = list(reversed(prof))
        sweep(bm, uv, prof, length, segs, 2)
    if elevated:   # box-girder deck with cantilever wings
        under = [(HALF, -0.3), (HALF - 2.4, -0.55), (6.4, -2.2), (-6.4, -2.2), (-HALF + 2.4, -0.55), (-HALF, -0.3)]
        sweep(bm, uv, under, length, segs, 1)
    else:          # at-grade: kerb skirt down into the verge
        for s in (-1, 1):
            prof = [(s * HALF, -0.6), (s * (HALF + 0.5), -0.75)]
            if s < 0: prof.reverse()
            sweep(bm, uv, prof, length, segs, 1)
    return finish(new_obj(name, bm, ['M_Asphalt', 'M_Concrete', 'M_BarrierPaint']))


def lathe_bm(bm, uv, profile, segs, mi, center=(0, 0, 0), sx=1.0, sy=1.0):
    """Revolve [(r, z)] about the vertical axis (elliptical when sx != sy)."""
    rings = [[bm.verts.new((center[0] + r * sx * math.cos(2 * math.pi * k / segs), center[1] + r * sy * math.sin(2 * math.pi * k / segs), center[2] + z))
              for r, z in profile] for k in range(segs)]
    circ = 2 * math.pi * max(r for r, _ in profile)
    for k in range(segs):
        a, b = rings[k], rings[(k + 1) % segs]
        for j in range(len(profile) - 1):
            f = bm.faces.new((a[j], b[j], b[j + 1], a[j + 1])); f.material_index = mi
            for loop, (u, v) in zip(f.loops, ((k, j), (k + 1, j), (k + 1, j + 1), (k, j + 1))):
                loop[uv].uv = (u / segs * circ, profile[v][1])


def box(bm, uv, c, size, mi):
    r = bmesh.ops.create_cube(bm, size=1)
    for v in r['verts']:
        v.co = (c[0] + v.co.x * size[0], c[1] + v.co.y * size[1], c[2] + v.co.z * size[2])
    for f in {f for v in r['verts'] for f in v.link_faces}:
        f.material_index = mi
        n = f.normal
        for loop in f.loops:
            co = loop.vert.co
            loop[uv].uv = (co.y, co.z) if abs(n.x) > 0.5 else (co.x, co.z) if abs(n.y) > 0.5 else (co.x, co.y)


def pier(name, height=12.0):
    """Single oval column with a hammerhead cap. Top of cap = underside of the box girder (z=-2.2)."""
    bm = bmesh.new(); uv = bm.loops.layers.uv.new('UVMap')
    top = -2.2
    lathe_bm(bm, uv, [(0.0, -height), (1.0, -height), (1.0, top - 1.6), (0.0, top - 1.6)], 32, 0, sx=1.0, sy=1.6)
    # hammerhead: tapered cap built as a swept trapezoid across the road
    cap = [(-7.5, top), (7.5, top), (7.5, top - 0.6), (2.0, top - 2.0), (-2.0, top - 2.0), (-7.5, top - 0.6)]
    sweep(bm, uv, cap, 2.2, 1, 0, closed=True, x0=-1.1)
    for s in (-1, 1):  # bearings
        box(bm, uv, (0, s * 5.5, top + 0.1), (0.8, 0.8, 0.2), 0)
    ob = new_obj(name, bm, ['M_Concrete'])
    bm = bmesh.new(); bm.from_mesh(ob.data)
    # cap ends
    bmesh.ops.holes_fill(bm, edges=bm.edges, sides=8)
    bm.to_mesh(ob.data); bm.free()
    return finish(ob, 40)


def median_light(name):
    """12 m twin-arm LED pole for the median barrier, as on Mumbai flyovers."""
    bm = bmesh.new(); uv = bm.loops.layers.uv.new('UVMap')
    lathe_bm(bm, uv, [(0.0, 0.0), (0.16, 0.0), (0.16, 0.9), (0.11, 1.2), (0.07, 11.6), (0.0, 11.6)], 16, 0, center=(0, 0, 0.81))
    for s in (-1, 1):
        # arm: shallow up-sweep out to the lamp head
        for k in range(6):
            t0, t1 = k / 6, (k + 1) / 6
            y0, y1 = s * 2.4 * t0, s * 2.4 * t1
            z0, z1 = 12.0 + 0.5 * math.sin(t0 * math.pi / 2), 12.0 + 0.5 * math.sin(t1 * math.pi / 2)
            box(bm, uv, (0, (y0 + y1) / 2, (z0 + z1) / 2), (0.08, abs(y1 - y0) + 0.02, 0.08), 0)
        box(bm, uv, (0, s * 2.75, 12.48), (0.32, 0.8, 0.1), 0)          # LED housing
        box(bm, uv, (0, s * 2.75, 12.42), (0.26, 0.7, 0.02), 1)         # emitter
    return finish(new_obj(name, bm, ['M_Steel', 'M_LampGlass']), 40)


def sign_gantry(name):
    """Full-width overhead sign gantry (green IRC direction signs go on the board)."""
    bm = bmesh.new(); uv = bm.loops.layers.uv.new('UVMap')
    span = HALF - 0.2
    for s in (-1, 1):
        lathe_bm(bm, uv, [(0, 0.9), (0.25, 0.9), (0.25, 7.2), (0, 7.2)], 16, 0, center=(0, s * span, 0))
    for z in (6.4, 7.4):  # truss chords
        box(bm, uv, (0, 0, z), (0.18, span * 2, 0.18), 0)
    for k in range(-12, 13):  # diagonals
        box(bm, uv, (0, k * span / 12.5, 6.9), (0.08, 0.08, 1.0), 0)
    for s in (-1, 1):
        box(bm, uv, (-0.25, s * (MEDIAN / 2 + CARRIAGE / 2), 6.9), (0.08, CARRIAGE - 1.5, 2.6), 1)
    return finish(new_obj(name, bm, ['M_Steel', 'M_SignGreen']), 40)


modules = [
    road_module('SM_Road_Elevated_3x3_20m', elevated=True),
    road_module('SM_Road_Grade_3x3_20m', elevated=False),
    pier('SM_Pier_Hammerhead_12m'),
    median_light('SM_Light_Median_12m'),
    sign_gantry('SM_Gantry_Sign'),
]

# preview layout: modules spread out so the whole kit can be inspected
for i, ob in enumerate(modules):
    ob.location = (0, i * 40.0, 0)

if EXPORT and OUT:
    os.makedirs(OUT, exist_ok=True)
    for ob in modules:
        loc = ob.location.copy(); ob.location = (0, 0, 0)
        bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
        bpy.ops.export_scene.fbx(filepath=os.path.join(OUT, ob.name + '.fbx'), use_selection=True, apply_unit_scale=True,
                                 apply_scale_options='FBX_SCALE_UNITS', axis_forward='X', axis_up='Z', mesh_smooth_type='FACE',
                                 use_tspace=True, bake_space_transform=True, add_leaf_bones=False)
        ob.location = loc
    print('exported', len(modules), 'modules to', OUT)

print({o.name: (len(o.data.polygons), tuple(round(d, 2) for d in o.dimensions)) for o in modules})
