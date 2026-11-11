"""Game-ready versions of Poly Haven trees/saplings (run inside Blender).

Poly Haven trees model every needle (0.5-7 M triangles) and assume Nanite, which the M1 can't run. Rebuild them like a
racing game would:
  * every leaf/twig island (connected piece of a leaf material) -> one curved 3x3 card (8 tris) fitted to the island by a
    quadratic least-squares map UV -> position, keeping the island's UV rectangle so the original twig texture shows;
  * bark/trunk/branches -> Blender decimate to a triangle budget.
Writes SourceArt/PolyHaven/lod/<model>/<object>.fbx (centimetres) + manifest.json.
"""
import bpy, json, os, sys
import numpy as np

_ART = __import__('os').environ.get('OG_SOURCEART') or __import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(globals().get('__file__') or __import__('sys').argv[0])))   # the SourceArt folder (parent of tools/)
SRC = (_ART + '/PolyHaven/models')
OUT = (_ART + '/PolyHaven/lod')
MODELS = globals().get('LOD_MODELS') or ['fir_tree_01', 'pine_tree_01', 'island_tree_01', 'island_tree_02', 'island_tree_03',
                                          'jacaranda_tree', 'fir_sapling_medium', 'pine_sapling_medium', 'dead_tree_trunk_02']
LEAFY = ('twig', 'leaves', 'leaf', 'needle')
WOOD_BUDGET = 6000          # triangles for all non-leaf sections of one tree
MAX_CARDS = 2600            # cap per tree (largest islands win)
CM = 100.0


def components(n_verts, edges):
    lab = np.arange(n_verts)
    a, b = edges[:, 0], edges[:, 1]
    while True:
        m = np.minimum(lab[a], lab[b])
        new = lab.copy()
        np.minimum.at(new, a, m); np.minimum.at(new, b, m)
        new = new[new]                       # pointer jumping
        if np.array_equal(new, lab): return lab
        lab = new


def cardify(pos, uv, tris, max_cards, grid=3, grow=1.0):
    """pos (V,3), uv (V,2), tris (T,3) of leaf faces -> list of (verts(9,3), uvs(9,2)) cards."""
    used = np.unique(tris)
    remap = -np.ones(len(pos), int); remap[used] = np.arange(len(used))
    t = remap[tris]
    P, U = pos[used], uv[used]
    edges = np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]])
    lab = components(len(P), edges)
    order = np.argsort(lab, kind='stable'); ls = lab[order]
    cuts = np.flatnonzero(np.diff(ls)) + 1
    groups = np.split(order, cuts)
    groups.sort(key=lambda g: -np.ptp(P[g], axis=0).sum())
    cards = []
    for g in groups[:max_cards]:
        if len(g) < 3: continue
        u, v = U[g, 0], U[g, 1]
        A = np.stack([np.ones_like(u), u, v, u * u, u * v, v * v], 1)
        coef, *_ = np.linalg.lstsq(A, P[g], rcond=None)
        u0, u1, v0, v1 = u.min(), u.max(), v.min(), v.max()
        if u1 - u0 < 1e-4 or v1 - v0 < 1e-4: continue
        gu, gv = np.meshgrid(np.linspace(u0, u1, grid), np.linspace(v0, v1, grid))
        gu, gv = gu.ravel(), gv.ravel()
        G = np.stack([np.ones_like(gu), gu, gv, gu * gu, gu * gv, gv * gv], 1)
        cp = G @ coef
        # a bad fit (degenerate island) explodes: clamp to the island's bounds
        lo, hi = P[g].min(0) - 0.05, P[g].max(0) + 0.05
        cp = np.clip(cp, lo, hi)
        # reject bad fits: the fitted card must not be much bigger than the island it replaces (those showed as dark shards)
        span = np.ptp(P[g], axis=0); isl = np.sort(span)[-2:].prod() + 1e-6
        q = cp.reshape(grid, grid, 3)
        card = np.linalg.norm(np.cross(q[-1, 0] - q[0, 0], q[0, -1] - q[0, 0]))
        resid = np.abs(A @ coef - P[g]).max()
        if card > 2.5 * isl or resid > 0.25 * max(span.max(), 0.05):
            continue
        if grow != 1.0:                                  # fewer, bigger cards keep the canopy's coverage at distance
            c0 = cp.mean(0); cp = c0 + (cp - c0) * grow
        cards.append((cp, np.stack([gu, gv], 1), grid))
    return cards


def build_mesh(name, wood_obj, wood_slots, cards_by_slot, slot_names):
    verts, faces, uvs, mats = [], [], [], []
    if wood_obj is not None:
        me = wood_obj.data
        me.calc_loop_triangles()
        V = np.array([v.co for v in me.vertices])
        uvl = me.uv_layers.active.data
        for tri in me.loop_triangles:
            base = len(verts)
            for li in tri.loops:
                verts.append(V[me.loops[li].vertex_index]); uvs.append(tuple(uvl[li].uv))
            faces.append((base, base + 1, base + 2)); mats.append(wood_slots[tri.material_index])
    for slot, cards in cards_by_slot.items():
        for cp, cu, gr in cards:
            base = len(verts)
            verts.extend(cp); uvs.extend(map(tuple, cu))
            for j in range(gr - 1):
                for i in range(gr - 1):
                    a = base + j * gr + i
                    faces.append((a, a + 1, a + gr + 1)); mats.append(slot)
                    faces.append((a, a + gr + 1, a + gr)); mats.append(slot)
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(np.asarray(v) * CM) for v in verts], [], faces)
    me.update()
    uvlay = me.uv_layers.new(name='UVMap')
    flat = np.zeros(len(me.loops) * 2)
    lv = np.zeros(len(me.loops), int); me.loops.foreach_get('vertex_index', lv)
    U = np.array(uvs); flat = U[lv].ravel()
    uvlay.data.foreach_set('uv', flat)
    for s in slot_names:
        me.materials.append(bpy.data.materials.get(s) or bpy.data.materials.new(s))
    me.polygons.foreach_set('material_index', np.array(mats, np.int32))
    me.polygons.foreach_set('use_smooth', np.ones(len(faces), bool))
    ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob)
    return ob, len(faces)


def process(model):
    for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
    for m in list(bpy.data.meshes): bpy.data.meshes.remove(m)
    path = f'{SRC}/{model}/{model}_2k.gltf'
    if not os.path.exists(path): print('missing', path); return []
    bpy.ops.import_scene.gltf(filepath=path)
    os.makedirs(f'{OUT}/{model}', exist_ok=True)
    out = []
    for o in [x for x in bpy.data.objects if x.type == 'MESH']:
        bpy.context.view_layer.objects.active = o
        o.select_set(True)
        bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
        o.location = (0, 0, 0)                       # variants are laid out in a row in the source file
        me = o.data
        slot_names = [m.name for m in me.materials]
        leaf_slots = [i for i, n in enumerate(slot_names) if any(k in n.lower() for k in LEAFY)]
        me.calc_loop_triangles()
        nt = len(me.loop_triangles)
        tri_v = np.zeros(nt * 3, int); me.loop_triangles.foreach_get('vertices', tri_v); tri_v = tri_v.reshape(-1, 3)
        tri_l = np.zeros(nt * 3, int); me.loop_triangles.foreach_get('loops', tri_l); tri_l = tri_l.reshape(-1, 3)
        tri_m = np.zeros(nt, int); me.loop_triangles.foreach_get('material_index', tri_m)
        pos = np.zeros(len(me.vertices) * 3); me.vertices.foreach_get('co', pos); pos = pos.reshape(-1, 3)
        luv = np.zeros(len(me.loops) * 2); me.uv_layers.active.data.foreach_get('uv', luv); luv = luv.reshape(-1, 2)
        vuv = np.zeros((len(pos), 2)); vuv[tri_v.ravel()] = luv[tri_l.ravel()]    # per-vertex UV (cards don't share seams)
        name = o.name.replace('_LOD0', '').replace('.', '_')
        slot_clean = [n.split('.')[0] for n in slot_names]
        LODS = [(10000, 3, 1.0, 5000), (1800, 2, 1.45, 1200), (600, 2, 2.1, 300)]
        info = {'model': model, 'name': f'SM_{name}', 'tris_before': nt, 'slots': slot_clean, 'lods': []}
        for li, (ncards, grid, grow, wood_budget) in enumerate(LODS):
            cards = {}
            for s_ in leaf_slots:
                sel = tri_m == s_
                if sel.any(): cards[s_] = cardify(pos, vuv, tri_v[sel], ncards, grid, grow)
            wood = None
            if len(leaf_slots) < len(slot_names):
                wood = o.copy(); wood.data = me.copy(); bpy.context.scene.collection.objects.link(wood)
                import bmesh
                bm = bmesh.new(); bm.from_mesh(wood.data)
                bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.material_index in leaf_slots], context='FACES')
                bm.to_mesh(wood.data); bm.free()
                n = sum(len(p.vertices) - 2 for p in wood.data.polygons)
                if n > wood_budget:
                    mod = wood.modifiers.new('dec', 'DECIMATE'); mod.ratio = wood_budget / n
                    bpy.context.view_layer.objects.active = wood
                    bpy.ops.object.modifier_apply(modifier=mod.name)
            ob, nf = build_mesh(f'SM_{name}_LOD{li}', wood, list(range(len(slot_names))), cards, slot_clean)
            bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
            fn = f'SM_{name}' if li == 0 else f'SM_{name}_LOD{li}'
            bpy.ops.export_scene.fbx(filepath=f'{OUT}/{model}/{fn}.fbx', use_selection=True, apply_unit_scale=True,
                                     apply_scale_options='FBX_SCALE_UNITS', axis_forward='X', axis_up='Z', mesh_smooth_type='FACE',
                                     bake_space_transform=True)
            info['lods'].append(nf)
            bpy.data.objects.remove(ob, do_unlink=True)
            if wood: bpy.data.objects.remove(wood, do_unlink=True)
        info['islands'] = {slot_clean[k]: len(v) for k, v in cards.items()}
        out.append(info)
        print(model, name, nt, '->', info['lods'], flush=True)
    return out


manifest = []
for m in MODELS:
    manifest += process(m)
os.makedirs(OUT, exist_ok=True)
old = json.load(open(f'{OUT}/manifest.json')) if os.path.exists(f'{OUT}/manifest.json') else []
done = {e['name'] for e in manifest}
json.dump([e for e in old if e['name'] not in done] + manifest, open(f'{OUT}/manifest.json', 'w'), indent=1)
print('TREE LOD DONE', len(manifest))
