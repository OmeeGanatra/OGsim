"""Merge Poly Haven grass tufts into ~1.6 m grass patches (run inside Blender).

Single scanned tufts are 5-40 cm: scattered one by one they read as specks. A patch of a few hundred tufts reads as a
meadow and is one instance. Writes SourceArt/PolyHaven/lod/grass_patch/SM_grass_patch_<n>.fbx (+ _LOD1), centimetres.
"""
import bpy, math, os, random
import numpy as np

_ART = __import__('os').environ.get('OG_SOURCEART') or __import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(globals().get('__file__') or __import__('sys').argv[0])))   # the SourceArt folder (parent of tools/)
SRC = (_ART + '/PolyHaven/models')
OUT = (_ART + '/PolyHaven/lod/grass_patch')
os.makedirs(OUT, exist_ok=True)
rng = random.Random(77)
for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
for me in list(bpy.data.meshes): bpy.data.meshes.remove(me)
src = {}
for m in ('grass_bermuda_01', 'grass_medium_01'):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=f'{SRC}/{m}/{m}_2k.gltf')
    for o in bpy.data.objects:
        if o in before or o.type != 'MESH': continue
        n = o.name
        if any(k in n for k in ('dead', 'flattened', 'tiny', 'seedling', 'large', 'mid', 'small_a', 'small_b')) and 'bermuda' not in n: continue
        if any(k in n for k in ('dead', 'flattened', 'seedling')): continue
        me = o.data
        V = np.array([o.matrix_world @ v.co for v in me.vertices]); V[:, :2] -= V[:, :2].mean(0); V[:, 2] -= V[:, 2].min()
        me.calc_loop_triangles()
        T = np.array([t.vertices[:] for t in me.loop_triangles]); L = np.array([t.loops[:] for t in me.loop_triangles])
        UV = np.array([d.uv[:] for d in me.uv_layers.active.data])
        src.setdefault(m, []).append((n, V, T, UV[L]))
print({k: [x[0] for x in v] for k, v in src.items()})


def patch(idx, n_bermuda, n_medium, radius, grow=1.0):
    verts, uvs, faces, mats = [], [], [], []
    def place(kind, slot, count, sc):
        for _ in range(count):
            name, V, T, TUV = rng.choice(src[kind])
            r = radius * math.sqrt(rng.random()); a = rng.uniform(0, 2 * math.pi)
            ox, oy = r * math.cos(a), r * math.sin(a)
            rot = rng.uniform(0, 2 * math.pi); c, s = math.cos(rot), math.sin(rot)
            k = rng.uniform(*sc) * grow
            P = V * k; P = np.stack([P[:, 0] * c - P[:, 1] * s + ox, P[:, 0] * s + P[:, 1] * c + oy, P[:, 2]], 1)
            for tri, tuv in zip(T, TUV):
                b = len(verts)
                verts.extend(P[tri]); uvs.extend(tuv); faces.append((b, b + 1, b + 2)); mats.append(slot)
    place('grass_bermuda_01', 0, n_bermuda, (1.6, 2.6))
    place('grass_medium_01', 1, n_medium, (1.2, 2.0))
    me = bpy.data.meshes.new(f'SM_grass_patch_{idx}')
    me.from_pydata([tuple(v * 100.0) for v in verts], [], faces); me.update()
    lay = me.uv_layers.new(name='UVMap')
    lay.data.foreach_set('uv', np.array(uvs).ravel())
    for s in ('grass_bermuda_01', 'grass_medium_01'):
        me.materials.append(bpy.data.materials.get(s + '_patch') or bpy.data.materials.new(s + '_patch'))
    me.polygons.foreach_set('material_index', np.array(mats, np.int32))
    # grass is lit like the ground under it: normals point (almost) straight up, or edge-on blades go black
    me.normals_split_custom_set_from_vertices([(0.0, 0.0, 1.0)] * len(me.vertices))
    ob = bpy.data.objects.new(me.name, me); bpy.context.scene.collection.objects.link(ob)
    return ob, len(faces)


for i in range(4):
    for lod, (nb, nm, grow) in enumerate(((240, 8, 1.0), (80, 2, 1.4))):
        rng.seed(1000 + i)                         # same layout for both LODs, fewer and bigger tufts in LOD1
        ob, nf = patch(i, nb, nm, 0.85, grow)
        bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
        fn = f'SM_grass_patch_{i}' + ('' if lod == 0 else '_LOD1')
        bpy.ops.export_scene.fbx(filepath=f'{OUT}/{fn}.fbx', use_selection=True, apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                                 axis_forward='X', axis_up='Z', mesh_smooth_type='OFF', bake_space_transform=True)   # OFF exports the custom normals
        bpy.data.objects.remove(ob, do_unlink=True)
        print('patch', fn, nf)
print('GRASS PATCH DONE')
