"""Export a converted AC car's gauge needles as separate static meshes, so the game can turn them.

Run inside Blender after kn5_to_blend.py:  CAR = '<car>'; exec(open('<tools>/car_needles.py').read())
For every ARROW_* node of the high-detail cockpit: the needle's own meshes (those whose material is used by needles
only) go to Cars/<car>/SM_<car>_needle_<type>.fbx with the mesh origin on the node's pivot. Writes
Cars/<car>/<car>_needles.json: pivot and rotation axis per needle (car space, cm, +X forward, +Y left, +Z up: the
same convention as "steer" in <car>.json), the body materials to hide (the needles stay baked into the body mesh; the
game shows the separate ones instead), and the DISPLAY_* node positions.
AC turns a needle about its node's local Z, which points away from the driver; a positive angle is clockwise for the
driver = a right-handed rotation about the exported axis.
"""
import bpy, os, json, re
from collections import Counter
from mathutils import Matrix, Vector
_src = open(os.path.join(os.path.dirname(os.path.abspath(globals().get('__file__') or (os.environ.get('OG_SOURCEART', '') + '/tools/car_needles.py'))), 'car_to_fbx.py')).read()
exec(_src[:_src.index("coll = bpy.data.collections.get('EXPORT')")])     # CAR, SRC, OUT_DIR, base(), group_of(), to_ue

def _under(o, test):
    p = o.parent
    while p is not None:
        if test(p): return True
        p = p.parent
    return False
is_arrow = lambda o: o.type == 'EMPTY' and base(o).upper().startswith('ARROW_')
live = [o for o in SRC.children_recursive if o.type == 'MESH' and not o.get('ac_skip') and len(o.data.polygons) and group_of(o) == 'Root' and o.data.materials]
mat = lambda o: o.data.materials[0].name
use_all = Counter(mat(o) for o in live)
use_arrow = Counter(mat(o) for o in live if _under(o, is_arrow))
dedicated = {m for m, n in use_arrow.items() if n == use_all[m]}
tops = [o for o in SRC.children_recursive if is_arrow(o) and not _under(o, is_arrow)]
TYPES = (('OIL', 'OIL'), ('RPM', 'RPM'), ('SPEED', 'SPEED'), ('TURBO', 'TURBO'), ('BOOST', 'TURBO'), ('FUEL', 'FUEL'), ('WATER', 'WATER'), ('TEMP', 'WATER'))
ex = bpy.data.collections.get('NEEDLES') or bpy.data.collections.new('NEEDLES')
if ex.name not in bpy.context.scene.collection.children: bpy.context.scene.collection.children.link(ex)
out, hide, seen = [], set(), Counter()
for a in tops:
    name = base(a).upper()
    meshes = [o for o in live if _under(o, lambda p: p is a) and mat(o) in dedicated]
    if not meshes: continue
    kind = next((t for k, t in TYPES if k in name), 'OTHER')
    seen[kind] += 1
    part = f'needle_{kind.lower()}' + (f'_{seen[kind]}' if seen[kind] > 1 else '')
    M = to_ue @ a.matrix_world
    pivot = M.translation.copy()
    axis = (M.to_3x3() @ Vector((0, 0, 1))).normalized()
    obs = []
    for i, o in enumerate(meshes):
        me = o.data.copy(); me.transform(to_ue @ o.matrix_world); me.transform(Matrix.Translation(-pivot))
        ob = bpy.data.objects.new(f'SM_{CAR}_{part}_{i}', me); ex.objects.link(ob); obs.append(ob)
    bpy.ops.object.select_all(action='DESELECT')
    for ob in obs: ob.select_set(True)
    bpy.context.view_layer.objects.active = obs[0]
    if len(obs) > 1: bpy.ops.object.join()
    ob = bpy.context.active_object; ob.name = f'SM_{CAR}_{part}'
    tip = max((v.co.copy() for v in ob.data.vertices), key=lambda c: c.length)
    # These small parts are imported headless through Interchange (Scripts/car_rematerial.py), which reads this FBX as
    # metres: write them 100x smaller so they arrive in centimetres. (The body, wheels and other parts go through the
    # classic importer at scale 1.)
    ob.data.transform(Matrix.Scale(0.01, 4))
    bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True)
    bpy.ops.export_scene.fbx(filepath=f'{OUT_DIR}/{ob.name}.fbx', use_selection=True, object_types={'MESH'},
                             apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', axis_forward='X', axis_up='Z',
                             mesh_smooth_type='FACE', path_mode='ABSOLUTE', bake_space_transform=True)
    hide.update(mat(o) for o in meshes)
    out.append({'node': name, 'type': kind, 'part': part, 'pos_cm': [round(x, 3) for x in pivot], 'axis': [round(x, 5) for x in axis],
                'tip_cm': [round(x, 2) for x in tip], 'materials': sorted({mat(o) for o in meshes})})
    print('NEEDLE', name, part, [round(x, 1) for x in pivot], [round(x, 3) for x in axis], len(ob.data.polygons), 'polys')
displays = {}
for o in bpy.data.objects:
    if o.type == 'EMPTY' and base(o).upper().startswith('DISPLAY_'):
        displays[base(o).upper()] = [round(x, 3) for x in (to_ue @ o.matrix_world).translation]
json.dump({'needles': out, 'hide': sorted(hide), 'displays': displays}, open(f'{OUT_DIR}/{CAR}_needles.json', 'w'), indent=1)
print('NEEDLES', CAR, len(out), 'needles, hide', sorted(hide), 'displays', list(displays))
