"""Import an unencrypted Assetto Corsa car (.kn5) into Blender.

Run inside Blender:
    CAR_DIR = '<repo>/ue/SourceArt/Cars/_raw/<car>/<car>'   # folder containing the main .kn5
    exec(open('<repo>/ue/SourceArt/tools/kn5_to_blend.py').read())

Refuses CSP-protected models (encrypted 'ver.*' vertex blocks) instead of importing scrambled geometry.
Textures are written next to the converted car (Cars/<car>/textures); the first skin's textures override the kn5's.
"""
import bpy, os, sys, glob, struct, array
from mathutils import Matrix

_ART = __import__('os').environ.get('OG_SOURCEART') or __import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(globals().get('__file__') or __import__('sys').argv[0])))   # the SourceArt folder (parent of tools/)
TOOLS = os.path.dirname(os.path.abspath(globals().get('__file__', '') or (_ART + '/tools/kn5_to_blend.py')))
sys.path.insert(0, TOOLS)
import importlib, kn5
importlib.reload(kn5)

CAR_DIR = globals()['CAR_DIR']
CAR = os.path.basename(CAR_DIR.rstrip('/'))
OUT_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(CAR_DIR.rstrip('/')))), CAR)
SKIN = globals().get('SKIN')

main = [k for k in glob.glob(os.path.join(CAR_DIR, '*.kn5')) if 'collider' not in k.lower() and '_lod_' not in k.lower()][0]
raw = open(main, 'rb').read()
# CSP-protected cars end with a KN5ENC trailer; their geometry is scrambled and every embedded texture is a 1x1 placeholder.
if b'__AC_SHADERS_PATCH_KN5ENC' in raw[-8192:] or (b'ver.' in raw[-min(len(raw), 64 << 20):] and b'acd.checksum' in raw):
    raise RuntimeError(f'{CAR}: CSP-encrypted model, not importing')
K = kn5.load(main)

# ------------------------------------------------------------------ textures (kn5 embedded, then skin overrides)
tex_dir = os.path.join(OUT_DIR, 'textures'); os.makedirs(tex_dir, exist_ok=True)
paths = {}
for name, blob in K.textures.items():
    if len(blob) < 256: continue
    p = os.path.join(tex_dir, os.path.basename(name))
    with open(p, 'wb') as fh: fh.write(blob)
    paths[name.lower()] = p
skins = sorted(d for d in glob.glob(os.path.join(CAR_DIR, 'skins', '*')) if os.path.isdir(d))
skin = next((d for d in skins if SKIN and os.path.basename(d) == SKIN), skins[0] if skins else None)
if skin:
    for f in os.listdir(skin):
        if f.lower().endswith(('.dds', '.png', '.jpg')): paths[f.lower()] = os.path.join(skin, f)

_img = {}
def image(name, data=False):
    p = paths.get((name or '').lower())
    if not p: return None
    if p not in _img:
        im = bpy.data.images.load(p, check_existing=True)
        if data: im.colorspace_settings.name = 'Non-Color'
        _img[p] = im
    return _img[p]

# ------------------------------------------------------------------ materials
def build_material(m):
    mat = bpy.data.materials.new(f'{CAR}__{m.name}'); mat.use_nodes = True
    nt = mat.node_tree; bsdf = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED')
    prop = lambda k, d=0.0: m.props.get(k, (d,))[0]
    sh = m.shader.lower(); name = m.name.lower()
    diff = image(m.samplers.get('txDiffuse'))
    if diff:
        t = nt.nodes.new('ShaderNodeTexImage'); t.image = diff
        nt.links.new(t.outputs['Color'], bsdf.inputs['Base Color'])
        if m.blend or m.alpha_tested:
            nt.links.new(t.outputs['Alpha'], bsdf.inputs['Alpha'])
    nm = image(m.samplers.get('txNormal'), data=True)
    if nm:
        t = nt.nodes.new('ShaderNodeTexImage'); t.image = nm
        n = nt.nodes.new('ShaderNodeNormalMap')
        nt.links.new(t.outputs['Color'], n.inputs['Color']); nt.links.new(n.outputs['Normal'], bsdf.inputs['Normal'])
    # AC: ksSpecularEXP is a Phong exponent; map to roughness. Reflection shaders get a clear coat.
    exp = prop('ksSpecularEXP', 30.0)
    bsdf.inputs['Roughness'].default_value = max(0.04, min(0.95, (2.0 / (exp + 2.0)) ** 0.25))
    if 'reflection' in sh or 'multimap' in sh:
        if 'Coat Weight' in bsdf.inputs: bsdf.inputs['Coat Weight'].default_value = min(1.0, prop('fresnelMaxLevel', 0.3) * 2)
    if any(k in name for k in ('chrome', 'mirror', 'metal')) and 'glass' not in name:
        bsdf.inputs['Metallic'].default_value = 1.0
    if 'glass' in name or 'glass' in sh or (m.blend and not diff):
        bsdf.inputs['Transmission Weight'].default_value = 0.85; bsdf.inputs['Roughness'].default_value = 0.02
    em = m.props.get('ksEmissive')
    if em and max(em[2]) > 0:
        bsdf.inputs['Emission Color'].default_value = (*em[2], 1); bsdf.inputs['Emission Strength'].default_value = 0.0  # lit by UE at runtime
    mat['ac_shader'] = m.shader; mat['ac_blend'] = m.blend
    import json as _json
    mat['ac'] = _json.dumps({
        'name': m.name, 'shader': m.shader, 'blend': m.blend, 'alpha_tested': m.alpha_tested,
        'props': {k: {'v': v[0], 'v3': list(v[2])} for k, v in m.props.items()},
        'textures': {slot: paths.get((tex or '').lower()) for slot, tex in m.samplers.items()},
    })
    if m.blend or m.alpha_tested:
        mat.blend_method = 'BLEND' if m.blend else 'CLIP'
    return mat

mats = [build_material(m) for m in K.materials]

# ------------------------------------------------------------------ geometry
coll = bpy.data.collections.new(CAR); bpy.context.scene.collection.children.link(coll)
# AC is Y-up with +Z towards the car's front; Blender is Z-up. AC -> Blender: (x, y, z) -> (x, -z, y) ... verified visually.
AXES = Matrix(((1, 0, 0, 0), (0, 0, -1, 0), (0, 1, 0, 0), (0, 0, 0, 1)))

def make_mesh(n):
    nv = len(n.verts) // n.stride
    f = array.array('f'); f.frombytes(n.verts)
    k = n.stride // 4
    co = [c for i in range(nv) for c in f[i * k:i * k + 3]]
    no = [(f[i * k + 3], f[i * k + 4], f[i * k + 5]) for i in range(nv)]
    uv = [(f[i * k + 6], 1.0 - f[i * k + 7]) for i in range(nv)]
    idx = array.array('H'); idx.frombytes(n.indices)
    # Guard against malformed meshes (Blender crashes hard on bad indices or zero-length custom normals).
    idx = idx[:len(idx) // 3 * 3]
    if nv == 0 or len(idx) == 0 or max(idx) >= nv:
        print('skipping malformed mesh', n.name, nv, len(idx)); return bpy.data.meshes.new(n.name)
    def _unit(v):
        l = (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) ** 0.5
        return (v[0] / l, v[1] / l, v[2] / l) if l > 1e-6 and l == l and l < 1e6 else (0.0, 0.0, 1.0)
    no = [_unit(v) for v in no]
    me = bpy.data.meshes.new(n.name)
    me.vertices.add(nv); me.vertices.foreach_set('co', co)
    nt = len(idx) // 3
    me.loops.add(len(idx)); me.loops.foreach_set('vertex_index', idx)
    me.polygons.add(nt); me.polygons.foreach_set('loop_start', range(0, len(idx), 3))
    me.polygons.foreach_set('use_smooth', [True] * nt)
    uvl = me.uv_layers.new(name='UVMap')
    uvl.data.foreach_set('uv', [c for i in idx for c in uv[i]])
    me.update(calc_edges=True)
    if me.validate(clean_customdata=False): print('repaired mesh', n.name)
    if len(me.loops) == len(idx): me.normals_split_custom_set([no[i] for i in idx])
    if 0 <= n.material < len(mats): me.materials.append(mats[n.material])
    return me

def build(n, parent):
    if n.kind == 1:
        ob = bpy.data.objects.new(n.name, None); ob.empty_display_size = 0.05
        ob.matrix_basis = Matrix([n.matrix[r * 4:r * 4 + 4] for r in range(4)]).transposed()
    else:
        ob = bpy.data.objects.new(n.name, make_mesh(n))
        shader = K.materials[n.material].shader if 0 <= n.material < len(K.materials) else ''
        damage = shader == 'ksBrokenGlass' or n.name.upper().startswith('DAMAGE') or 'shadow' in n.name.lower()
        ob['ac_skip'] = bool(damage or not (n.active and n.visible))
        ob.hide_render = ob.hide_viewport = ob['ac_skip']
    coll.objects.link(ob)
    if parent: ob.parent = parent
    for c in n.children: build(c, ob)
    return ob

root = build(K.root, None)
root.name = CAR
root.matrix_basis = AXES @ root.matrix_basis
print(f'{CAR}: {len(K.materials)} materials, {len(paths)} textures, {sum(1 for o in coll.objects if o.type == "MESH")} meshes')
