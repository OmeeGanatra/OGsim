"""Turn an imported AC car (kn5_to_blend.py) into an Unreal Chaos-vehicle skeletal mesh FBX.

Run inside Blender after kn5_to_blend.py:  CAR = '<car folder name>'; exec(open('<tools>/car_to_fbx.py').read())
Output: ue/SourceArt/Cars/<car>/SK_<car>.fbx + <car>.json (wheel positions/radius/width, specs from ui_car.json).
Skeleton: Root at the ground under the car centre, wheel_fl / wheel_fr / wheel_rl / wheel_rr at the hub centres.
Front of the car faces +X (Unreal forward); +Y of Blender is the car's left.
"""
import bpy, os, json, math, re
from mathutils import Matrix, Vector

CAR = globals()['CAR']
SRC = bpy.data.objects[CAR]
bpy.context.view_layer.update()   # freshly imported objects have stale matrix_world until the depsgraph runs
_ART = __import__('os').environ.get('OG_SOURCEART') or __import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(globals().get('__file__') or __import__('sys').argv[0])))   # the SourceArt folder (parent of tools/)
OUT_DIR = (_ART + '/Cars/') + CAR
RAW = (_ART + f'/Cars/_raw/{CAR}/{CAR}')
WHEELS = {'LF': 'wheel_fl', 'RF': 'wheel_fr', 'LR': 'wheel_rl', 'RR': 'wheel_rr'}
SKIP_UNDER = re.compile(r'^(COCKPIT_LR|STEER_LR|.*_BLUR.*|.*BLUR_.*|DAMAGE.*|SHADOW.*)$', re.I)
base = lambda o: re.sub(r'\.\d{3}$', '', o.name)

def _light_names():
    """Mesh names the mod's lights.ini lights up: [BRAKE_n] -> brake lights, [LIGHT_n] -> headlights."""
    out = {'brake': set(), 'head': set()}
    sec = None
    try:
        for line in open(f'{RAW}/data/lights.ini', encoding='utf-8', errors='replace'):
            line = line.split(';')[0].split('//')[0].strip()
            m = re.match(r'\[(\w+?)_\d+\]', line)
            if m: sec = m.group(1).upper(); continue
            if line.upper().startswith('NAME=') and sec in ('BRAKE', 'LIGHT'):
                out['brake' if sec == 'BRAKE' else 'head'].add(line.split('=', 1)[1].strip().upper())
    except OSError: pass
    out['head'] -= out['brake']
    return out
LIGHTS = _light_names()

def group_of(o):
    """'skip', a wheel bone name, a separately exported part ('steer', 'brake', 'head'), or 'Root'."""
    own = base(o).upper()
    if own in LIGHTS['brake']: return 'brake'
    if own in LIGHTS['head'] and own.startswith('HGLO'): return 'head'
    p = o
    while p is not None:
        b = base(p).upper()
        if b == 'STEER_HR': return 'steer'
        if SKIP_UNDER.match(b): return 'skip'
        m = re.match(r'^(WHEEL|DISC)_(LF|RF|LR|RR)$', b)
        if m: return WHEELS[m.group(2)]
        p = p.parent
    return 'Root'

# ----------------------------------------------------------- wheel centres in AC-imported space
hub = {}
for side, bone in WHEELS.items():
    e = next(o for o in bpy.data.objects if base(o).upper() == f'WHEEL_{side}' and o.type == 'EMPTY')
    hub[bone] = e.matrix_world.translation.copy()
front = (hub['wheel_fl'] + hub['wheel_fr']) / 2; rear = (hub['wheel_rl'] + hub['wheel_rr']) / 2

# ----------------------------------------------------------- collect + bake meshes per group
groups = {}
for o in SRC.children_recursive:
    if o.type != 'MESH' or o.get('ac_skip') or not len(o.data.polygons): continue
    g = group_of(o)
    if g == 'skip': continue
    me = o.data.copy(); me.transform(o.matrix_world)
    groups.setdefault(g, []).append(me)

# Car frame: nose (front axle side) -> +X, origin on the ground midway between the axles.
fwd = (front - rear); fwd.z = 0; fwd.normalize()
yaw = math.atan2(fwd.y, fwd.x)
centre = (front + rear) / 2
tyre_r = {}
for bone, meshes in groups.items():
    if bone not in hub: continue
    c = hub[bone]
    tyre_r[bone] = max((Vector(v.co) - c).length for me in meshes for v in me.vertices if abs((Vector(v.co) - c).dot((hub['wheel_fl'] - hub['wheel_fr']).normalized())) < 0.05)
ground = min(hub[b].z - tyre_r[b] for b in tyre_r)
# Export in centimetres (Unreal's unit) so the FBX imports 1:1: no import scale, which on skeletal meshes ends up as a
# 100x scale on the root bone.
CM = 100.0
to_ue = Matrix.Scale(CM, 4) @ Matrix.Rotation(-yaw, 4, 'Z') @ Matrix.Translation((-centre.x, -centre.y, -ground))

coll = bpy.data.collections.get('EXPORT') or bpy.data.collections.new('EXPORT')
if coll.name not in bpy.context.scene.collection.children: bpy.context.scene.collection.children.link(coll)
for o in list(coll.objects): bpy.data.objects.remove(o, do_unlink=True)

arm_data = bpy.data.armatures.new('SK_' + CAR)
arm = bpy.data.objects.new('Armature', arm_data); coll.objects.link(arm)
bpy.context.view_layer.objects.active = arm
for o in bpy.context.selected_objects: o.select_set(False)
arm.select_set(True)
bpy.ops.object.mode_set(mode='EDIT')
# Every bone points along +Y with zero roll: with primary_bone_axis='Y' that gives identity bone rotations in Unreal,
# so bone-local and component space agree (a +Z root came in rotated and swapped the COM/wheel axes).
root = arm_data.edit_bones.new('Root'); root.head = (0, 0, 0); root.tail = (0, 30, 0); root.roll = 0
wheel_pos = {}
for bone, c in hub.items():
    p = to_ue @ c; wheel_pos[bone] = p
    b = arm_data.edit_bones.new(bone); b.head = p; b.tail = p + Vector((0, 15, 0)); b.roll = 0; b.parent = root
bpy.ops.object.mode_set(mode='OBJECT')

def join(meshes, name, bone=None, offset=None):
    obs = []
    for i, me in enumerate(meshes):
        me.transform(to_ue)
        if offset is not None: me.transform(Matrix.Translation(-offset))
        ob = bpy.data.objects.new(f'{name}_{i}', me); coll.objects.link(ob)
        if bone:
            ob.vertex_groups.new(name=bone).add(range(len(me.vertices)), 1.0, 'REPLACE')
        obs.append(ob)
    bpy.ops.object.select_all(action='DESELECT')
    for ob in obs: ob.select_set(True)
    bpy.context.view_layer.objects.active = obs[0]
    bpy.ops.object.join()
    ob = bpy.context.active_object; ob.name = name
    return ob

body = join(groups['Root'], 'SK_' + CAR, 'Root')
def _tris(ob): return sum(len(p.vertices) - 2 for p in ob.data.polygons)
def decimate(ob, target):
    """Collapse-decimate a joined mesh to about `target` triangles (no Nanite on the target machine)."""
    n = _tris(ob)
    if n <= target * 1.15: return
    bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
    m = ob.modifiers.new('Dec', 'DECIMATE'); m.ratio = target / n; m.use_collapse_triangulate = True
    bpy.ops.object.modifier_apply(modifier=m.name)
    print(f'decimated {ob.name}: {n} -> {_tris(ob)} triangles')
BODY_MAX = int(os.environ.get('OG_BODY_TRIS', 600000)); BODY_TARGET = int(os.environ.get('OG_BODY_TARGET', 380000))
if _tris(body) > BODY_MAX: decimate(body, BODY_TARGET)
body.parent = arm
body.modifiers.new('Armature', 'ARMATURE').object = arm
wheel_obs = {b: join(groups[b], f'SM_{CAR}_{b}', offset=wheel_pos[b]) for b in WHEELS.values()}
for _w in wheel_obs.values(): decimate(_w, int(os.environ.get('OG_WHEEL_TARGET', 30000)))
# Make every wheel spin true. The mod's wheel node is only roughly on the axle, so the axle is found from the
# geometry itself: its direction is the thin axis of the wheel (PCA), its position the centre of a circle fitted to the
# tread. The wheel is then stood upright on that axle; the camber it had is recorded and re-applied in game as a fixed
# tilt outside the spin.
import numpy as np
wheel_roll = {}
for side, bone in WHEELS.items():
    ob = wheel_obs[bone]
    co = np.array([v.co[:] for v in ob.data.vertices], dtype=np.float64)        # cm, relative to the mod's hub
    c0 = co.mean(axis=0)
    w, vec = np.linalg.eigh(np.cov((co - c0).T))
    axis = vec[:, 0] / np.linalg.norm(vec[:, 0])                                 # smallest spread = along the axle
    if axis[1] < 0: axis = -axis
    y = np.array([0.0, 1.0, 0.0]); v = np.cross(axis, y); c = float(axis @ y)
    vx = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    R = np.eye(3) + vx + vx @ vx / (1.0 + c)                                     # rotates the axle onto +Y
    p = (co - c0) @ R.T
    r = np.hypot(p[:, 0], p[:, 2]); rim = r > 0.92 * r.max()
    A = np.c_[2 * p[rim, 0], 2 * p[rim, 2], np.ones(rim.sum())]
    cx, cz, _ = np.linalg.lstsq(A, p[rim, 0] ** 2 + p[rim, 2] ** 2, rcond=None)[0]   # circle through the tread
    p[:, 0] -= cx; p[:, 2] -= cz
    radius = float(np.hypot(p[rim, 0], p[rim, 2]).mean())
    p[:, 1] += c0[1]                                                             # keep the wheel's lateral position
    shift = np.array([c0[0], 0.0, c0[2]]) + R.T @ np.array([cx, 0.0, cz])       # true axle centre vs the mod's hub
    for vtx, q in zip(ob.data.vertices, p): vtx.co = q
    wheel_pos[bone] = wheel_pos[bone] + Vector((shift[0], 0.0, shift[2]))
    tyre_r[bone] = radius / CM
    wheel_roll[bone] = round(math.degrees(math.atan2(axis[2], axis[1])), 3)     # camber, about the car's long axis
    print(f'{bone}: axle off by {np.hypot(shift[0], shift[2]) * 10:.1f} mm, tilt {wheel_roll[bone]} deg, radius {radius:.1f} cm')
print('wheel camber (deg)', wheel_roll)
for b, ob in wheel_obs.items(): ob.location = wheel_pos[b]
part_obs = {}
for part in ('steer', 'brake', 'head'):
    if groups.get(part): part_obs[part] = join(groups[part], f'SM_{CAR}_{part}')
steer_info = None
if 'steer' in part_obs:
    # Steering wheel: exported centred on its own hub so the game can turn it about its column.
    e = next(o for o in bpy.data.objects if base(o).upper() == 'STEER_HR')
    M3 = (to_ue @ e.matrix_world)
    pos = M3.translation.copy()
    col = (M3.to_3x3() @ Vector((0, 0, 1))).normalized()          # AC turns the wheel about the node's local Z
    part_obs['steer'].data.transform(Matrix.Translation(-pos))
    steer_info = {'pos_cm': [round(x, 3) for x in pos], 'axis': [round(x, 5) for x in col]}
displays = {}
for o in bpy.data.objects:
    if o.type == 'EMPTY' and base(o).upper().startswith('DISPLAY_'):
        M3 = to_ue @ o.matrix_world
        displays[base(o).upper()] = [round(x, 3) for x in M3.translation]
SRC.hide_set(True)
for o in SRC.children_recursive: o.hide_set(True)

# ----------------------------------------------------------- specs + export
ui = {}
try:
    ui = json.load(open(f'{RAW}/ui/ui_car.json', encoding='utf-8-sig', errors='ignore'), strict=False)
except Exception as e:
    print('no ui_car.json:', e)
axis = (hub['wheel_fl'] - hub['wheel_fr']).normalized()
def width(bone):
    ys = [v.co.y for v in wheel_obs[bone].data.vertices]
    return (max(ys) - min(ys)) / CM
info = {
    'car': CAR, 'name': ui.get('name'), 'author': ui.get('author'), 'url': ui.get('url'), 'specs': ui.get('specs'),
    'wheels': {b: {'pos_m': [round(v / CM, 4) for v in wheel_pos[b]], 'radius_m': round(tyre_r[b], 4), 'width_m': round(width(b), 4), 'roll_deg': wheel_roll[b]} for b in WHEELS.values()},
    'wheelbase_m': round((front - rear).length, 4),
    'triangles': sum(len(p.vertices) - 2 for o in [body, *wheel_obs.values()] for p in o.data.polygons),
    'steer': steer_info, 'displays': displays, 'parts': sorted(part_obs),
}
os.makedirs(OUT_DIR, exist_ok=True)
# Unreal can't import block-compressed DDS (BC1/BC3): decode in Blender and save every texture the car uses as PNG.
# Material data from the kn5 (shader, blend mode, AC props, textures per slot) goes to <car>_materials.json for UE.
png_dir = f'{OUT_DIR}/textures_png'; os.makedirs(png_dir, exist_ok=True)
_png = {}
def to_png(src, data=False):
    if not src or not os.path.exists(src): return None
    if src in _png: return _png[src]
    dst = f'{png_dir}/{os.path.splitext(os.path.basename(src))[0]}.png'
    im = bpy.data.images.load(src, check_existing=False)
    if im.size[0] == 0:
        bpy.data.images.remove(im); _png[src] = None; return None
    if not os.path.exists(dst):
        im.filepath_raw = dst; im.file_format = 'PNG'; im.save()
    bpy.data.images.remove(im)
    _png[src] = os.path.basename(dst)
    return _png[src]

materials = {}
for o in [body, *wheel_obs.values(), *part_obs.values()]:
    for m in o.data.materials:
        if not m or m.name in materials: continue
        ac = json.loads(m.get('ac', '{}'))
        tex = {slot: to_png(path) for slot, path in ac.get('textures', {}).items()}
        materials[m.name] = {k: ac.get(k) for k in ('name', 'shader', 'blend', 'alpha_tested', 'props')} | {'textures': tex}
json.dump(materials, open(f'{OUT_DIR}/{CAR}_materials.json', 'w'), indent=1)
print(len(materials), 'materials,', len([v for v in _png.values() if v]), 'PNG textures')
json.dump(info, open(f'{OUT_DIR}/{CAR}.json', 'w'), indent=2)
bpy.ops.object.select_all(action='DESELECT'); arm.select_set(True); body.select_set(True)
bpy.ops.export_scene.fbx(filepath=f'{OUT_DIR}/SK_{CAR}.fbx', use_selection=True, object_types={'ARMATURE', 'MESH'},
                         apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', axis_forward='X', axis_up='Z',
                         add_leaf_bones=False, primary_bone_axis='Y', secondary_bone_axis='X', mesh_smooth_type='FACE',
                         use_tspace=False, path_mode='ABSOLUTE', bake_anim=False, use_armature_deform_only=True)
for b, ob in wheel_obs.items():
    loc = ob.location.copy(); ob.location = (0, 0, 0)
    bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True)
    bpy.ops.export_scene.fbx(filepath=f'{OUT_DIR}/{ob.name}.fbx', use_selection=True, object_types={'MESH'},
                             apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', axis_forward='X', axis_up='Z',
                             mesh_smooth_type='FACE', path_mode='ABSOLUTE', bake_space_transform=True)
    ob.location = loc
for part, ob in part_obs.items():
    bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True)
    bpy.ops.export_scene.fbx(filepath=f'{OUT_DIR}/{ob.name}.fbx', use_selection=True, object_types={'MESH'},
                             apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', axis_forward='X', axis_up='Z',
                             mesh_smooth_type='FACE', path_mode='ABSOLUTE', bake_space_transform=True)
print(json.dumps(info['wheels']), info['triangles'], info['steer'], list(displays))
