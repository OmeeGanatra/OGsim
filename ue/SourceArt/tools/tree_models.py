"""Procedural Mumbai roadside trees (run in Blender): SM_Palm and SM_RainTree, centimetres, origin at the trunk base.
Vertex colour = albedo (slot 0 bark, slot 1 foliage)."""
import bpy, bmesh, math, random, os
from mathutils import Vector, Matrix, noise

_ART = __import__('os').environ.get('OG_SOURCEART') or __import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(globals().get('__file__') or __import__('sys').argv[0])))   # the SourceArt folder (parent of tools/)
OUT = (_ART + '/Trees')
os.makedirs(OUT, exist_ok=True)
for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
rng = random.Random(7)


class M:
    def __init__(self):
        self.bm = bmesh.new(); self.col = self.bm.loops.layers.color.new('Col'); self.uv = self.bm.loops.layers.uv.new('UVMap')
    def face(self, vs, c, slot):
        try: f = self.bm.faces.new([self.bm.verts.new(v) for v in vs])
        except ValueError: return
        f.material_index = slot
        for l in f.loops: l[self.col] = c; l[self.uv].uv = (l.vert.co.x * 0.01, l.vert.co.z * 0.01)
    def tube(self, path, radii, c, slot=0, segs=8):
        rings = []
        for i, (p, r) in enumerate(zip(path, radii)):
            t = (path[min(i + 1, len(path) - 1)] - path[max(i - 1, 0)]).normalized()
            a = t.cross(Vector((0, 0, 1))) if abs(t.z) < 0.99 else Vector((1, 0, 0))
            a.normalize(); b = t.cross(a)
            rings.append([p + (a * math.cos(2 * math.pi * k / segs) + b * math.sin(2 * math.pi * k / segs)) * r for k in range(segs)])
        for i in range(len(rings) - 1):
            for k in range(segs):
                k2 = (k + 1) % segs
                self.face([rings[i][k], rings[i][k2], rings[i + 1][k2], rings[i + 1][k]], c, slot)
    def export(self, name):
        me = bpy.data.meshes.new(name); self.bm.to_mesh(me); self.bm.free()
        for m in ('M_TreeBark', 'M_TreeLeaves'): me.materials.append(bpy.data.materials.get(m) or bpy.data.materials.new(m))
        ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob)
        bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
        bpy.ops.export_scene.fbx(filepath=f'{OUT}/{name}.fbx', use_selection=True, apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                                 axis_forward='X', axis_up='Z', mesh_smooth_type='FACE', colors_type='LINEAR', bake_space_transform=True)
        print(name, len(me.polygons), 'faces')
        return ob


def palm():
    m = M()
    bark = (0.32, 0.27, 0.2, 1)
    H = 1100.0
    path = [Vector((math.sin(t * 1.4) * 90 * t, 0, t * H)) for t in [i / 14 for i in range(15)]]
    m.tube(path, [26 - 9 * (i / 14) for i in range(15)], bark)
    top = path[-1]
    for k in range(14):                                   # fronds: arching rachis with paired leaflets
        az = 2 * math.pi * k / 14 + rng.uniform(-0.15, 0.15)
        up = rng.uniform(0.35, 0.75)
        L = rng.uniform(380, 480)
        d = Vector((math.cos(az), math.sin(az), 0))
        pts = []
        for i in range(10):
            t = i / 9
            pts.append(top + d * L * t + Vector((0, 0, L * (up * t - 0.95 * t * t))))
        green = (0.12 + rng.uniform(0, 0.05), 0.24 + rng.uniform(0, 0.08), 0.06, 1)
        side = d.cross(Vector((0, 0, 1))).normalized()
        for i in range(1, 9):
            p0, p1 = pts[i], pts[i + 1]
            ll = 95 * math.sin(math.pi * i / 9) + 25
            for s in (-1, 1):
                tip = p0 + side * s * ll + Vector((0, 0, -ll * 0.55))
                m.face([p0, p1, tip], green, 1)
                m.face([p1, p0, tip], green, 1)
        m.tube(pts, [4] * 10, (0.25, 0.3, 0.12, 1), 1, segs=4)
    for k in range(6):                                    # coconuts
        a = 2 * math.pi * k / 6
        c = top + Vector((math.cos(a) * 25, math.sin(a) * 25, -30))
        m.tube([c - Vector((0, 0, 12)), c, c + Vector((0, 0, 12))], [6, 14, 6], (0.3, 0.32, 0.1, 1), 1, segs=6)
    return m.export('SM_Palm')


def rain_tree():
    m = M()
    bark = (0.18, 0.15, 0.12, 1)
    trunk = [Vector((0, 0, z)) for z in (0, 150, 300, 420)]
    m.tube(trunk, [55, 45, 40, 36], bark, segs=10)
    tips = []
    for k in range(6):                                    # main limbs spreading wide (rain trees are umbrellas)
        a = 2 * math.pi * k / 6 + rng.uniform(-0.3, 0.3)
        d = Vector((math.cos(a), math.sin(a), 0))
        p = [Vector((0, 0, 400)), Vector((0, 0, 400)) + d * 250 + Vector((0, 0, 220)), Vector((0, 0, 400)) + d * 520 + Vector((0, 0, 380))]
        m.tube(p, [30, 18, 9], bark, segs=6)
        tips.append(p[-1])
    for c in tips + [Vector((0, 0, 820))] + [Vector((math.cos(a) * 300, math.sin(a) * 300, 780)) for a in [i * 2.1 for i in range(3)]]:
        # leaf clumps: lumpy flattened icospheres
        bm = bmesh.new(); bmesh.ops.create_icosphere(bm, subdivisions=2, radius=1)
        r = rng.uniform(230, 330)
        shade = rng.uniform(0.85, 1.15)
        green = (0.07 * shade, 0.17 * shade, 0.05 * shade, 1)
        for f in bm.faces:
            vs = []
            for v in f.verts:
                p = v.co.copy()
                p *= 1 + 0.35 * noise.noise(p * 2.3 + Vector((c.x, c.y, 0)) * 0.01)
                vs.append(c + Vector((p.x * r, p.y * r, p.z * r * 0.55)))
            m.face(vs, green, 1)
        bm.free()
    return m.export('SM_RainTree')


palm(); rain_tree()
print('TREES DONE')
