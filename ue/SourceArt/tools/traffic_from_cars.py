"""Traffic versions of the converted player cars (run inside Blender: blender -b -P traffic_from_cars.py -- <car_id> <TypeName> ...).

Takes a car's converted body + wheels (SourceArt/Cars/<id>), keeps only what can be seen from outside, paints every
face with a flat vertex colour chosen from its material, and decimates the lot into one light static mesh:
SourceArt/Traffic/SM_<TypeName>.fbx, centimetres, +X forward, origin at the bounding-box centre (the traffic code places
vehicles by their box centre). Vertex colour RGB = albedo, A = 1 where the per-vehicle paint colour applies.
Material slots: 0 body (M_TrafficBody), 1 glass (M_TrafficGlass), 2 lights (M_TrafficLights).
Unreal builds the lower LODs on import (Scripts/import_traffic.py).
"""
import bpy, bmesh, json, math, os, sys
from mathutils import Vector
from mathutils.bvhtree import BVHTree

ART = os.environ.get('OG_SOURCEART') or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = ART + '/Traffic'
TARGET = int(os.environ.get('OG_TRAFFIC_TRIS', '16000'))
os.makedirs(OUT, exist_ok=True)

PAINT = (0.8, 0.8, 0.8, 1.0)
TYRE = (0.015, 0.015, 0.015, 0.0)
RIM = (0.6, 0.6, 0.62, 0.0)
HEAD = (1.0, 0.95, 0.85, 0.0)
TAIL = (0.55, 0.02, 0.01, 0.0)
PLATE = (0.8, 0.8, 0.78, 0.0)
DARK = (0.03, 0.03, 0.032, 0.0)
INTERIOR = ('interior', 'seat', 'leather', 'cloth', 'headliner', 'stitch', 'stich', 'belt', 'gauge', 'lcd', 'display', 'rollcage', 'cage', 'dop_',
            'pedal', 'carpet', 'dash', 'mirrormiddle', 'steer', 'cockpit', 'alcantara', 'clacantara', 'speaker', 'button', 'driver', 'needle', 'mechanic', 'engine')


def classify(name, info, stats, lights):
    """-> (slot, rgba) for a material, or None to drop its faces."""
    n = name.split('__')[-1].lower()
    full = name.lower()
    if n.startswith('int_') or '_int_' in n or any(k in n for k in INTERIOR): return None
    w = n.replace('detail', '').replace('lightblue', '')          # 'detail' hides 'tail', and a colour name is not a lamp
    if full in lights.get('brake_l', ()) or any(k in w for k in ('tail', 'brake_light', 'stop', 'glass_red', 'red_glass', 'rear_light')): return 2, TAIL
    if full in lights.get('head_l', ()) or any(k in w for k in ('head_light', 'headlight', 'xenon', 'drl', 'angel')): return 2, HEAD
    if 'glass_clear' in w or 'reverse' in w or 'reflector' in w: return 2, (0.6, 0.6, 0.6, 0.0)
    if 'light' in w and 'glass' not in w: return 2, HEAD if 'front' in w or 'head' in w else (0.6, 0.6, 0.6, 0.0)
    if any(k in n for k in ('glass', 'window', 'vetro', 'windscreen', 'windshield')): return 1, (0.02, 0.03, 0.035, 0.0)
    paint = (('paint' in n or 'chassis' in n or n == 'body' or n.startswith('body_') or 'carrosserie' in n)
             and not any(k in n for k in ('glass', 'metal', 'black'))) or full in lights.get('paint_l', ())
    if paint and full not in lights.get('exclude_l', ()): return 0, PAINT
    if 'plate' in n or 'targa' in n: return 0, PLATE
    if any(k in n for k in ('tyre', 'tire', 'gomma', 'pneu')): return 0, TYRE
    if 'chrome' in n or 'mirror' in n: return 0, RIM
    if any(k in n for k in ('rubber', 'plastic', 'black', 'carbon', 'under', 'grill', 'trim', 'frame')): return 0, DARK
    # Anything else: the average colour of its texture, darkened the way the game it came from does.
    tex = (info or {}).get('textures', {}).get('txDiffuse')
    if (info or {}).get('blend') == 1 or (info or {}).get('alpha_tested'):
        # stickers, demister lines, mesh grilles: see-through textures. Bright ones are decals (drop), dark ones stay as dark trim.
        lum = sum(stats[tex][:3]) / 3 if tex in stats else 0.0
        return None if (lum > 0.3 or (info or {}).get('blend') == 1) else (0, DARK)
    props = (info or {}).get('props', {})
    k = min(1.0, props.get('ksAmbient', {}).get('v', 0.4) + props.get('ksDiffuse', {}).get('v', 0.4))
    if tex and tex in stats:
        r, g, b = stats[tex][:3]
        return 0, (min(r * k, 0.7), min(g * k, 0.7), min(b * k, 0.7), 0.0)
    return 0, (0.12 * k, 0.12 * k, 0.125 * k, 0.0)


def load_json(path):
    try:
        with open(path) as f: return json.load(f)
    except Exception: return {}


def imported(path):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=path)
    return [o for o in bpy.data.objects if o not in before and o.type == 'MESH']


def colour_object(ob, mats, stats, lights, wheel_r=None):
    """Bakes the material choice into face colours / slots. Returns a bmesh in world space."""
    bm = bmesh.new(); bm.from_mesh(ob.data); bm.transform(ob.matrix_world)
    col = bm.loops.layers.color.new('Col')
    names = [m.name if m else '' for m in ob.data.materials]
    choice = [classify(n, mats.get(n), stats, lights) for n in names]
    if os.environ.get('OG_TRAFFIC_DEBUG'):
        cnt = [0] * len(names)
        for f in bm.faces: cnt[f.material_index] += 1
        for n, c, k in sorted(zip(names, choice, cnt), key=lambda t: -t[2])[:40]: print('MAT', k, n.split('__')[-1], 'DROP' if c is None else (c[0], [round(v, 2) for v in c[1]]), (mats.get(n) or {}).get('blend'), (mats.get(n) or {}).get('alpha_tested'), (mats.get(n) or {}).get('textures', {}).get('txDiffuse'))
    dead = []
    for f in bm.faces:
        c = choice[f.material_index] if f.material_index < len(choice) else (0, DARK)
        if c is None: dead.append(f); continue
        slot, rgba = c
        if wheel_r:
            # A wheel: rubber outside 72% of the radius, metal inside, whatever the mod called its materials.
            p = f.calc_center_median()
            rgba = TYRE if math.hypot(p.x, p.z) > wheel_r * 0.72 else RIM; slot = 0
        f.material_index = slot
        for l in f.loops: l[col] = rgba
    bmesh.ops.delete(bm, geom=dead, context='FACES')
    return bm


def decimate_bm(bm, tris):
    me = bpy.data.meshes.new('tmp'); bm.to_mesh(me); bm.free()
    ob = bpy.data.objects.new('tmp', me); bpy.context.scene.collection.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    n = sum(len(p.vertices) - 2 for p in me.polygons)
    if n > tris:
        mod = ob.modifiers.new('d', 'DECIMATE'); mod.ratio = tris / n
        bpy.ops.object.modifier_apply(modifier=mod.name)
    out = bmesh.new(); out.from_mesh(ob.data)
    bpy.data.objects.remove(ob, do_unlink=True)
    return out


def build(car, name):
    for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
    d = f'{ART}/Cars/{car}'
    mats = load_json(f'{d}/{car}_materials.json'); stats = load_json(f'{d}/{car}_texstats.json'); meta = load_json(f'{d}/{car}.json')
    lj = load_json(f'{d}/{car}_lights.json')
    lights = {'brake_l': [s.lower() for s in lj.get('brake', [])], 'head_l': [s.lower() for s in lj.get('head', [])],
              'paint_l': [s.lower() for s in lj.get('paint', [])], 'exclude_l': [s.lower() for s in lj.get('paint_exclude', [])]}
    whole = bmesh.new(); col = whole.loops.layers.color.new('Col')

    def add(bm):
        me = bpy.data.meshes.new('part'); bm.to_mesh(me); bm.free(); whole.from_mesh(me); bpy.data.meshes.remove(me)

    for ob in imported(f'{d}/SK_{car}.fbx'): add(colour_object(ob, mats, stats, lights))
    for part, rgba in (('brake', TAIL), ('head', HEAD)):
        p = f'{d}/SM_{car}_{part}.fbx'
        if os.path.exists(p):
            for ob in imported(p):
                bm = bmesh.new(); bm.from_mesh(ob.data); bm.transform(ob.matrix_world)
                c = bm.loops.layers.color.new('Col')
                for f in bm.faces:
                    f.material_index = 2
                    for l in f.loops: l[c] = rgba
                add(bm)
    # ---- keep only what can be seen from outside (the glass is solid here, so the cabin goes too)
    whole.faces.ensure_lookup_table()
    tree = BVHTree.FromBMesh(whole)
    dirs = []
    for az in range(0, 360, 30):
        for el in (-12, 8, 30, 60):
            a, e = math.radians(az), math.radians(el)
            dirs.append(Vector((math.cos(a) * math.cos(e), math.sin(a) * math.cos(e), math.sin(e))))
    dirs.append(Vector((0, 0, 1)))
    hidden, flip = [], []
    for f in whole.faces:
        c = f.calc_center_median(); seen = 0
        for dv in dirs:
            side = f.normal.dot(dv)
            if abs(side) < 0.02: continue
            o = c + dv * 1500.0
            hit = tree.ray_cast(o, -dv, 1500.0 + 1.0)
            if hit[0] is None or hit[2] == f.index or (hit[0] - c).length < 0.6:
                seen = 1 if side > 0 else -1
                if seen > 0: break
        if seen == 0: hidden.append(f)
        elif seen < 0: flip.append(f)      # only its back can be seen (a single-skin panel modelled inside out): turn it round
    for f in flip: f.normal_flip()
    n_all = len(whole.faces)
    bmesh.ops.delete(whole, geom=hidden, context='FACES')
    body = decimate_bm(whole, TARGET - 4 * 800)
    # ---- wheels, each decimated on its own, at the positions the car's data gives
    whole = bmesh.new(); me = bpy.data.meshes.new('b'); body.to_mesh(me); body.free(); whole.from_mesh(me)
    for key, tag in (('wheel_fl', 'fl'), ('wheel_fr', 'fr'), ('wheel_rl', 'rl'), ('wheel_rr', 'rr')):
        w = meta.get('wheels', {}).get(key)
        p = f'{d}/SM_{car}_wheel_{tag}.fbx'
        if not w or not os.path.exists(p): continue
        wb = bmesh.new(); wb.loops.layers.color.new('Col')
        for ob in imported(p):
            bm = colour_object(ob, mats, stats, lights, wheel_r=w['radius_m'] * 100.0)
            m1 = bpy.data.meshes.new('w1'); bm.to_mesh(m1); bm.free(); wb.from_mesh(m1)
        # only the wheel itself: drop anything outside its own radius and width (blur discs, helper geometry)
        R = w['radius_m'] * 100.0 * 1.04; Wd = w.get('width_m', 0.3) * 100.0 * 0.5 + 4.0
        bad = [f for f in wb.faces if any(math.hypot(v.co.x, v.co.z) > R or abs(v.co.y) > Wd for v in f.verts)]
        bmesh.ops.delete(wb, geom=bad, context='FACES')
        wb = decimate_bm(wb, 800)
        pos = Vector(w['pos_m']) * 100.0
        bmesh.ops.translate(wb, verts=wb.verts, vec=Vector((pos.x, pos.y, w['radius_m'] * 100.0)))
        m2 = bpy.data.meshes.new('w'); wb.to_mesh(m2); wb.free(); whole.from_mesh(m2)
    # ---- a floor so nothing shows through the wheel arches
    xs = [v.co.x for v in whole.verts]; ys = [v.co.y for v in whole.verts]; zs = [v.co.z for v in whole.verts]
    col = whole.loops.layers.color.get('Col') or whole.loops.layers.color.new('Col')
    z = min(zs) + 16.0; x0, x1, y0, y1 = min(xs) + 25, max(xs) - 25, min(ys) + 12, max(ys) - 12
    f = whole.faces.new([whole.verts.new(p) for p in ((x0, y0, z), (x0, y1, z), (x1, y1, z), (x1, y0, z))])
    for l in f.loops: l[col] = DARK
    # ---- sit on the ground, centre on the box, export
    mn = Vector((min(xs), min(ys), min(zs))); mx = Vector((max(xs), max(ys), max(zs)))
    c = (mn + mx) / 2
    for v in whole.verts: v.co -= c
    out = bpy.data.meshes.new(name); whole.to_mesh(out); whole.free()
    for p in out.polygons: p.use_smooth = True
    for m in ('M_TrafficBody', 'M_TrafficGlass', 'M_TrafficLights'):
        out.materials.append(bpy.data.materials.get(m) or bpy.data.materials.new(m))
    ob = bpy.data.objects.new(name, out); bpy.context.scene.collection.objects.link(ob)
    bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
    try: bpy.ops.object.shade_smooth_by_angle(angle=math.radians(38))
    except Exception: pass
    bpy.ops.export_scene.fbx(filepath=f'{OUT}/SM_{name}.fbx', use_selection=True, apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                             axis_forward='X', axis_up='Z', mesh_smooth_type='OFF', colors_type='LINEAR', bake_space_transform=True)
    size = mx - mn
    tris = sum(len(p.vertices) - 2 for p in out.polygons)
    print(f'TRAFFIC {name}: from {car}, {n_all} faces -> {n_all - len(hidden)} visible -> {tris} tris, size {size.x / 100:.2f} x {size.y / 100:.2f} x {size.z / 100:.2f} m')
    with open(f'{OUT}/SM_{name}.json', 'w') as fjs: json.dump({'source': car, 'tris': tris, 'size_m': [round(size.x / 100, 3), round(size.y / 100, 3), round(size.z / 100, 3)]}, fjs)


args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
for i in range(0, len(args) - 1, 2): build(args[i], args[i + 1])
