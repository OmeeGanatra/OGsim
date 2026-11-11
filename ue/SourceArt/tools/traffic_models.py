"""Original low-poly Indian traffic vehicles for OG (run inside Blender).

Exports ue/SourceArt/Traffic/SM_<Type>.fbx in centimetres: +X forward, origin at the bounding-box centre (the traffic code
places vehicles by their box centre). Vertex colour RGB = albedo, A = 1 where the per-car paint colour applies.
Material slots: 0 body (vertex colour), 1 glass, 2 lights (vertex colour emissive at night).
"""
import bpy, bmesh, math, os
from mathutils import Vector

_ART = __import__('os').environ.get('OG_SOURCEART') or __import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(globals().get('__file__') or __import__('sys').argv[0])))   # the SourceArt folder (parent of tools/)
OUT = (_ART + '/Traffic')
os.makedirs(OUT, exist_ok=True)
for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
for blk in (bpy.data.meshes, bpy.data.materials):
    for b in list(blk): blk.remove(b)

PAINT = (0.8, 0.8, 0.8, 1.0)          # alpha 1 -> replaced by the per-car colour
BLACK = (0.02, 0.02, 0.022, 0.0)
TYRE = (0.015, 0.015, 0.015, 0.0)
CHROME = (0.6, 0.6, 0.62, 0.0)
YELLOW = (0.85, 0.62, 0.02, 0.0)
GREY = (0.25, 0.25, 0.27, 0.0)
WHITE = (0.85, 0.85, 0.82, 0.0)
HEAD = (1.0, 0.95, 0.85, 0.0)
TAIL = (1.0, 0.05, 0.02, 0.0)
GLASS = (0.02, 0.03, 0.035, 0.0)


class Mesh:
    def __init__(self):
        self.bm = bmesh.new()
        self.col = self.bm.loops.layers.color.new('Col')
        self.uv = self.bm.loops.layers.uv.new('UVMap')

    def face(self, vs, color, slot=0):
        vv = [self.bm.verts.new(v) for v in vs]
        try: f = self.bm.faces.new(vv)
        except ValueError: return
        f.material_index = slot
        for l in f.loops:
            l[self.col] = color; l[self.uv].uv = (l.vert.co.x * 0.01, l.vert.co.z * 0.01)

    def box(self, c, s, color, slot=0, taper=(1.0, 1.0)):
        """Axis box centre c, size s (cm). taper scales the top face in (x, y)."""
        x, y, z = c; hx, hy, hz = s[0] / 2, s[1] / 2, s[2] / 2
        tx, ty = hx * taper[0], hy * taper[1]
        b = [(x - hx, y - hy, z - hz), (x + hx, y - hy, z - hz), (x + hx, y + hy, z - hz), (x - hx, y + hy, z - hz)]
        t = [(x - tx, y - ty, z + hz), (x + tx, y - ty, z + hz), (x + tx, y + ty, z + hz), (x - tx, y + ty, z + hz)]
        self.face(list(reversed(b)), color, slot); self.face(t, color, slot)
        for i in range(4):
            j = (i + 1) % 4
            self.face([b[i], b[j], t[j], t[i]], color, slot)

    def prism(self, profile, y0, y1, color, slot=0):
        """Side profile [(x, z)] extruded across y0..y1 (closed polygon, counter-clockwise seen from +y)."""
        a = [(x, y0, z) for x, z in profile]; b = [(x, y1, z) for x, z in profile]
        self.face(a, color, slot); self.face(list(reversed(b)), color, slot)
        n = len(profile)
        for i in range(n):
            j = (i + 1) % n
            self.face([a[i], a[j], b[j], b[i]], color, slot)

    def wheel(self, x, y, z, r, w, color=TYRE, segs=14):
        for k in range(segs):
            a0, a1 = 2 * math.pi * k / segs, 2 * math.pi * (k + 1) / segs
            p0 = (x + r * math.cos(a0), z + r * math.sin(a0)); p1 = (x + r * math.cos(a1), z + r * math.sin(a1))
            self.face([(p0[0], y - w / 2, p0[1]), (p1[0], y - w / 2, p1[1]), (p1[0], y + w / 2, p1[1]), (p0[0], y + w / 2, p0[1])], color)
            self.face([(x, y + w / 2, z), (p0[0], y + w / 2, p0[1]), (p1[0], y + w / 2, p1[1])], color)
            self.face([(x, y - w / 2, z), (p1[0], y - w / 2, p1[1]), (p0[0], y - w / 2, p0[1])], color)
        hub = (0.45, 0.45, 0.47, 0.0)
        for side in (-1, 1):
            yy = y + side * (w / 2 + 0.5)
            for k in range(8):
                a0, a1 = 2 * math.pi * k / 8, 2 * math.pi * (k + 1) / 8
                q0 = (x + r * 0.55 * math.cos(a0), z + r * 0.55 * math.sin(a0)); q1 = (x + r * 0.55 * math.cos(a1), z + r * 0.55 * math.sin(a1))
                tri = [(x, yy, z), (q0[0], yy, q0[1]), (q1[0], yy, q1[1])]
                self.face(tri if side > 0 else list(reversed(tri)), hub)

    def export(self, name):
        bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        mn = Vector((min(v.co.x for v in self.bm.verts), min(v.co.y for v in self.bm.verts), min(v.co.z for v in self.bm.verts)))
        mx = Vector((max(v.co.x for v in self.bm.verts), max(v.co.y for v in self.bm.verts), max(v.co.z for v in self.bm.verts)))
        c = (mn + mx) / 2
        for v in self.bm.verts: v.co -= c
        me = bpy.data.meshes.new(name); self.bm.to_mesh(me); self.bm.free()
        for m in ('M_TrafficBody', 'M_TrafficGlass', 'M_TrafficLights'):
            me.materials.append(bpy.data.materials.get(m) or bpy.data.materials.new(m))
        ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob)
        bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
        bpy.ops.export_scene.fbx(filepath=f'{OUT}/{name}.fbx', use_selection=True, apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                                 axis_forward='X', axis_up='Z', mesh_smooth_type='FACE', colors_type='LINEAR', bake_space_transform=True)
        size = mx - mn
        print(f'{name}: {len(me.polygons)} faces, {size.x:.0f} x {size.y:.0f} x {size.z:.0f} cm')
        return ob


def car(name, L, W, H, wheel_r, cabin, body_col=PAINT, roof_col=None, chrome=False, boxy=0.0):
    """Generic passenger car. cabin = (x_rear_glass_base, x_rear_roof, x_front_roof, x_windscreen_base) as fractions of L."""
    m = Mesh()
    belt = H * 0.52; sill = wheel_r * 0.55
    nose, tail = L / 2, -L / 2
    lower = [(tail, sill), (tail + 2, belt * (0.92 + boxy * 0.08)), (nose - 18 * (1 - boxy), belt * 0.86), (nose, belt * 0.6), (nose, sill + 8), (nose - 10, sill)]
    m.prism([(x, z) for x, z in reversed(lower)], -W / 2, W / 2, body_col)
    xr0, xr1, xf1, xf0 = [L * f - L / 2 for f in cabin]
    gh = [(xr0, belt), (xr1, H), (xf1, H), (xf0, belt)]
    m.prism([(x, z) for x, z in reversed(gh)], -W / 2 * 0.86, W / 2 * 0.86, roof_col or body_col)
    # glass: side windows, windscreen, rear glass
    for side in (-1, 1):
        y = side * W / 2 * 0.865
        pts = [(xr0 + 6, belt + 4), (xr1 + 4, H - 6), (xf1 - 4, H - 6), (xf0 - 6, belt + 4)]
        vs = [(x, y, z) for x, z in pts]
        m.face(vs if side > 0 else list(reversed(vs)), GLASS, 1)
    m.face([(xf0 + 1, -W * 0.4, belt + 3), (xf0 + 1, W * 0.4, belt + 3), (xf1 + 1, W * 0.38, H - 5), (xf1 + 1, -W * 0.38, H - 5)], GLASS, 1)
    m.face([(xr0 - 1, W * 0.4, belt + 3), (xr0 - 1, -W * 0.4, belt + 3), (xr1 - 1, -W * 0.38, H - 5), (xr1 - 1, W * 0.38, H - 5)], GLASS, 1)
    for side in (-1, 1):
        m.box((nose - 1, side * W * 0.34, belt * 0.72), (3, W * 0.18, 10), HEAD, 2)
        m.box((tail + 1, side * W * 0.38, belt * 0.8), (3, W * 0.14, 9), TAIL, 2)
        m.box((L * 0.18 * (1 if side > 0 else 1) + 0, side * (W / 2 + 4), belt + 6), (6, 8, 6), BLACK)   # mirrors
    bump = CHROME if chrome else BLACK
    m.box((nose - 2, 0, sill + 6), (8, W * 0.98, 12), bump); m.box((tail + 2, 0, sill + 6), (8, W * 0.98, 12), bump)
    m.box((nose - 1, 0, belt * 0.62), (2, W * 0.4, 9), BLACK)                 # grille
    m.box((tail + 1, 0, belt * 0.55), (2, 50, 12), WHITE)                     # number plate (white, yellow on taxis)
    for xw in (L * 0.32, -L * 0.32):
        for side in (-1, 1):
            m.wheel(xw, side * (W / 2 - 12), wheel_r, wheel_r, 18)
    m.box((0, 0, sill * 0.7), (L * 0.9, W * 0.92, sill * 0.6), BLACK)       # floor pan
    return m


def auto_rickshaw():
    m = Mesh()
    L, W = 265, 130
    m.prism([(-130, 22), (-130, 72), (60, 72), (95, 60), (110, 30), (60, 20)], -62, 62, BLACK)          # tub
    m.prism([(95, 60), (132, 78), (132, 92), (110, 98), (90, 72)], -26, 26, BLACK)                          # front cowl
    m.box((-38, 0, 168), (190, 128, 8), YELLOW)                                                             # canopy roof
    m.prism([(-130, 72), (-133, 168), (-80, 172), (-80, 72)], -64, 64, YELLOW)                              # canopy back
    for side in (-1, 1):
        m.box((-36, side * 60, 120), (4, 4, 96), BLACK)                                                     # canopy pillars
        m.box((54, side * 56, 120), (4, 4, 96), BLACK)
    m.face([(58, -55, 92), (58, 55, 92), (60, 52, 160), (60, -52, 160)], GLASS, 1)                         # windscreen
    m.box((-60, 0, 92), (60, 110, 40), (0.05, 0.06, 0.05, 0.0))                                            # rear bench
    m.box((20, 0, 95), (30, 40, 40), (0.05, 0.05, 0.05, 0.0))                                               # driver seat
    m.box((133, 0, 86), (4, 16, 14), HEAD, 2)                                                               # single headlight
    for side in (-1, 1): m.box((-132, side * 48, 60), (3, 14, 10), TAIL, 2)
    m.wheel(110, 0, 22, 22, 12); m.wheel(-95, -58, 22, 22, 12); m.wheel(-95, 58, 22, 22, 12)
    m.box((-133, 0, 50), (2, 40, 14), YELLOW)                                                               # yellow plate (commercial)
    return m


def truck():
    m = Mesh()
    L, W = 760, 245
    cab_c = (0.85, 0.32, 0.03, 1.0)
    m.prism([(240, 60), (240, 250), (330, 250), (380, 200), (380, 60)], -W / 2, W / 2, cab_c)                # cab
    m.face([(379, -100, 160), (379, 100, 160), (345, 100, 240), (345, -100, 240)], GLASS, 1)
    for side in (-1, 1):
        y = side * (W / 2 + 0.5)
        pts = [(260, 160), (260, 235), (330, 235), (360, 190), (360, 160)]
        vs = [(x, y, z) for x, z in pts]; m.face(vs if side > 0 else list(reversed(vs)), GLASS, 1)
        m.box((381, side * 88, 110), (3, 30, 18), HEAD, 2)
        m.box((-381, side * 100, 70), (3, 22, 14), TAIL, 2)
    m.box((-60, 0, 75), (650, W * 0.8, 30), BLACK)                                                          # chassis
    wood = (0.32, 0.18, 0.07, 0.0)
    m.box((-60, 0, 200), (600, W, 220), wood)                                                               # cargo body
    for k in range(6):
        m.box((-60, 0, 110 + 36 * k), (604, W + 4, 6), (0.75, 0.55, 0.1, 0.0))                             # painted slats
    m.box((-362, 0, 215), (4, W * 0.98, 190), (0.1, 0.35, 0.65, 0.0))                                       # painted tailgate
    m.box((-364, 0, 250), (2, W * 0.7, 26), (0.9, 0.85, 0.2, 0.0))                                          # "HORN OK PLEASE" board
    m.box((-364, 0, 150), (2, W * 0.5, 22), (0.75, 0.1, 0.1, 0.0))
    m.box((300, 0, 270), (80, W * 0.9, 30), (0.95, 0.7, 0.1, 0.0))                                          # cab-top luggage carrier
    for xw in (300, -180, -280):
        for side in (-1, 1): m.wheel(xw, side * (W / 2 - 22), 50, 50, 30)
    return m


def bus():
    m = Mesh()
    L, W, H = 1100, 255, 310
    red = (0.62, 0.05, 0.03, 0.0)
    m.box((0, 0, H / 2 + 20), (L, W, H - 40), red)
    m.box((0, 0, H + 2), (L - 20, W - 20, 8), WHITE)
    for side in (-1, 1):
        y = side * (W / 2 + 0.5)
        for k in range(10):
            x0 = -480 + k * 100
            vs = [(x0, y, 170), (x0 + 85, y, 170), (x0 + 85, y, 260), (x0, y, 260)]
            m.face(vs if side > 0 else list(reversed(vs)), GLASS, 1)
        m.box((0, side * (W / 2 + 0.6), 150), (L - 40, 1, 14), WHITE)                                       # cream band
        m.box((551, side * 92, 80), (3, 34, 16), HEAD, 2)
        m.box((-551, side * 100, 90), (3, 22, 26), TAIL, 2)
    m.face([(551, -110, 120), (551, 110, 120), (551, 110, 280), (551, -110, 280)], GLASS, 1)
    m.box((552, 0, 296), (2, 160, 24), (1.0, 0.5, 0.05, 0.0), 2)                                            # route display
    for xw in (380, -330):
        for side in (-1, 1): m.wheel(xw, side * (W / 2 - 24), 50, 50, 30)
    return m


def bike():
    m = Mesh()
    m.wheel(70, 0, 30, 30, 10); m.wheel(-70, 0, 30, 30, 12)
    m.prism([(-60, 50), (-20, 75), (55, 80), (75, 60), (30, 40), (-40, 40)], -14, 14, PAINT)              # tank/body
    m.box((-35, 0, 82), (60, 26, 8), BLACK)                                                                 # seat
    m.box((70, 0, 95), (6, 70, 4), CHROME)                                                                  # handlebar
    m.box((80, 0, 82), (4, 16, 12), HEAD, 2)
    m.box((-92, 0, 70), (3, 10, 6), TAIL, 2)
    shirt = (0.15, 0.3, 0.55, 0.0)
    m.box((-20, 0, 125), (34, 44, 70), shirt, taper=(0.9, 0.85))                                            # rider torso
    m.box((-14, 0, 172), (24, 24, 26), (0.1, 0.1, 0.1, 0.0))                                                # helmet
    for side in (-1, 1):
        m.box((25, side * 22, 112), (60, 10, 10), shirt)                                                    # arms
        m.box((-5, side * 16, 70), (50, 14, 14), (0.12, 0.12, 0.2, 0.0))                                    # legs
    return m


TAXI_BLACK = (0.015, 0.015, 0.015, 0.0)
models = {
    'Hatchback': car('Hatchback', 375, 168, 150, 28, (0.12, 0.2, 0.6, 0.74)),
    'Sedan': car('Sedan', 445, 175, 146, 30, (0.2, 0.3, 0.62, 0.74)),
    'SUV': car('SUV', 460, 185, 180, 34, (0.06, 0.1, 0.62, 0.74), boxy=1.0),
    'Taxi': car('Taxi', 365, 160, 150, 27, (0.18, 0.28, 0.6, 0.72), body_col=TAXI_BLACK, roof_col=YELLOW, chrome=True, boxy=0.6),
    'Auto': auto_rickshaw(),
    'Truck': truck(),
    'Bus': bus(),
    'Bike': bike(),
}
for i, (name, m) in enumerate(models.items()):
    ob = m.export(f'SM_{name}')
    ob.location = (0, i * 400, 0)
print('TRAFFIC DONE')
