"""Far-distance impostors for the Poly Haven trees (run inside Blender).

For every tree variant: render the full-detail scan orthographically (front, transparent background) into a PNG, and write
a 2-quad cross mesh sized to the tree carrying that picture. Output: SourceArt/PolyHaven/lod/<model>/SM_<name>_LOD3.fbx +
T_<name>_imp.png; manifest.json entries gain 'impostor'.
"""
import bpy, json, os, math

_ART = __import__('os').environ.get('OG_SOURCEART') or __import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(globals().get('__file__') or __import__('sys').argv[0])))   # the SourceArt folder (parent of tools/)
SRC = (_ART + '/PolyHaven/models')
OUT = (_ART + '/PolyHaven/lod')
MODELS = globals().get('IMP_MODELS') or ['fir_tree_01', 'pine_tree_01', 'island_tree_01', 'island_tree_02', 'island_tree_03',
                                          'jacaranda_tree', 'fir_sapling_medium', 'pine_sapling_medium']
RES = 1024
sc = bpy.context.scene


def setup_render():
    for eng in ('BLENDER_EEVEE_NEXT', 'BLENDER_EEVEE'):
        try: sc.render.engine = eng; break
        except TypeError: pass
    sc.render.film_transparent = True
    sc.render.image_settings.file_format = 'PNG'
    sc.render.image_settings.color_mode = 'RGBA'
    w = bpy.data.worlds.get('ImpWorld') or bpy.data.worlds.new('ImpWorld'); sc.world = w; w.use_nodes = True
    bg = next(n for n in w.node_tree.nodes if n.type == 'BACKGROUND')
    bg.inputs[0].default_value = (0.75, 0.8, 0.9, 1); bg.inputs[1].default_value = 0.9
    try: sc.view_settings.view_transform = 'Standard'
    except TypeError: pass


manifest = json.load(open(f'{OUT}/manifest.json'))
by_name = {e['name']: e for e in manifest}
setup_render()
for model in MODELS:
    for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
    bpy.ops.import_scene.gltf(filepath=f'{SRC}/{model}/{model}_2k.gltf')
    # alpha-tested leaves in EEVEE
    for m in bpy.data.materials:
        try: m.blend_method = 'CLIP'
        except Exception: pass
    meshes = [o for o in bpy.data.objects if o.type == 'MESH']
    sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); sc.collection.objects.link(sun)
    sun.data.energy = 2.5; sun.rotation_euler = (math.radians(50), 0, math.radians(-30))
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); sc.collection.objects.link(cam); sc.camera = cam
    cam.data.type = 'ORTHO'
    for o in meshes:
        for other in meshes: other.hide_render = other is not o
        bpy.context.view_layer.update()
        import numpy as np
        co = np.zeros(len(o.data.vertices) * 3); o.data.vertices.foreach_get('co', co); co = co.reshape(-1, 3)
        M = np.array(o.matrix_world); co = co @ M[:3, :3].T + M[:3, 3]
        x0, x1 = co[:, 0].min(), co[:, 0].max(); y0, y1 = co[:, 1].min(), co[:, 1].max(); z0, z1 = co[:, 2].min(), co[:, 2].max()
        cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
        W = max(x1 - x0, y1 - y0) * 1.04; H = (z1 - z0) * 1.02
        sc.render.resolution_x = int(RES * min(1.0, W / H)) // 4 * 4 or 4
        sc.render.resolution_y = int(RES * min(1.0, H / W)) // 4 * 4 or 4
        cam.data.ortho_scale = max(W, H)
        cam.location = (cx, cy - 100, z0 + H / 2 - (H * 0.01))
        cam.rotation_euler = (math.radians(90), 0, 0)
        name = o.name.replace('_LOD0', '').replace('.', '_')
        png = f'{OUT}/{model}/T_{name}_imp.png'
        sc.render.filepath = png
        bpy.ops.render.render(write_still=True)
        # cross mesh (centred on the trunk base, cm)
        hw, base = W / 2 * 100, z0 * 100
        top = base + H * 100
        verts, faces, uvs = [], [], []
        for ang in (0.0, math.pi / 2):
            ca, sa = math.cos(ang), math.sin(ang)
            b = len(verts)
            for (s, z, u, v) in ((-1, base, 0, 0), (1, base, 1, 0), (1, top, 1, 1), (-1, top, 0, 1)):
                verts.append(((cx * 100) + s * hw * ca, (cy * 100) + s * hw * sa, z)); uvs.append((u, v))
            faces.append((b, b + 1, b + 2, b + 3))
        me = bpy.data.meshes.new(f'SM_{name}_LOD3'); me.from_pydata(verts, [], faces); me.update()
        uvl = me.uv_layers.new(name='UVMap')
        for poly in me.polygons:
            for li in poly.loop_indices: uvl.data[li].uv = uvs[me.loops[li].vertex_index]
        mat = bpy.data.materials.new(f'{name}_impostor'); me.materials.append(mat)
        ob = bpy.data.objects.new(f'SM_{name}_LOD3', me); sc.collection.objects.link(ob)
        bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
        bpy.ops.export_scene.fbx(filepath=f'{OUT}/{model}/SM_{name}_LOD3.fbx', use_selection=True, apply_unit_scale=True,
                                 apply_scale_options='FBX_SCALE_UNITS', axis_forward='X', axis_up='Z', mesh_smooth_type='FACE',
                                 bake_space_transform=True)
        bpy.data.objects.remove(ob, do_unlink=True)
        if f'SM_{name}' in by_name:
            by_name[f'SM_{name}']['impostor'] = {'png': png, 'slot': f'{name}_impostor'}
        print('impostor', name, sc.render.resolution_x, sc.render.resolution_y, flush=True)
    for o in meshes: o.hide_render = False
json.dump(manifest, open(f'{OUT}/manifest.json', 'w'), indent=1)
print('IMPOSTORS DONE')
