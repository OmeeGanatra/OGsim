"""Indian road users for OGSIM traffic that are not built from the converted cars (run inside Blender):
hatchback, compact sedan, kaali-peeli taxi, MUV, pickup, tempo traveller, open truck with tarpaulin, container truck,
tanker, city bus, auto-rickshaw, motorcycle with rider. Shapes are original; no badges or logos.

Bodies are lofted from rounded cross-sections (so cabs, tanks and car bodies have curved surfaces, not boxes) and
shaded smooth. Exports ue/SourceArt/Traffic/SM_<Type>.fbx in centimetres: +X forward, origin at the bounding-box centre
(the traffic code places vehicles by their box centre). Vertex colour RGB = albedo, A = 1 where the per-vehicle paint
colour applies. Material slots: 0 body, 1 glass, 2 lights (vertex colour, emissive at night).
"""
import bpy, bmesh, json, math, os, sys
from mathutils import Vector

ART = os.environ.get('OG_SOURCEART') or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = ART + '/Traffic'
os.makedirs(OUT, exist_ok=True)

PAINT = (0.8, 0.8, 0.8, 1.0)          # alpha 1 -> replaced by the per-vehicle colour
BLACK = (0.03, 0.03, 0.032, 0.0)
TYRE = (0.015, 0.015, 0.015, 0.0)
CHROME = (0.6, 0.6, 0.62, 0.0)
STEEL = (0.3, 0.3, 0.31, 0.0)
YELLOW = (0.85, 0.6, 0.02, 0.0)
WHITE = (0.82, 0.82, 0.8, 0.0)
HEAD = (1.0, 0.95, 0.85, 0.0)
TAIL = (0.55, 0.02, 0.01, 0.0)
AMBER = (0.9, 0.4, 0.02, 0.0)
GLASS = (0.02, 0.03, 0.035, 0.0)
SKIN = (0.36, 0.22, 0.14, 0.0)


class Mesh:
    def __init__(self):
        self.bm = bmesh.new()
        self.col = self.bm.loops.layers.color.new('Col')

    def face(self, vs, color, slot=0):
        try: f = self.bm.faces.new([self.bm.verts.new(v) for v in vs])
        except ValueError: return
        f.material_index = slot
        for l in f.loops: l[self.col] = color

    def box(self, c, s, color, slot=0):
        x, y, z = c; hx, hy, hz = s[0] / 2, s[1] / 2, s[2] / 2
        b = [(x - hx, y - hy, z - hz), (x + hx, y - hy, z - hz), (x + hx, y + hy, z - hz), (x - hx, y + hy, z - hz)]
        t = [(p[0], p[1], z + hz) for p in b]
        self.face(list(reversed(b)), color, slot); self.face(t, color, slot)
        for i in range(4):
            j = (i + 1) % 4
            self.face([b[i], b[j], t[j], t[i]], color, slot)

    @staticmethod
    def ring(x, hw, z0, z1, r, n=4, yc=0.0):
        """Rounded rectangle in the (y, z) plane at station x."""
        r = max(0.01, min(r, hw - 0.01, (z1 - z0) / 2 - 0.01))
        pts = []
        for cy, cz, a0 in ((hw - r, z1 - r, 0), (-(hw - r), z1 - r, 90), (-(hw - r), z0 + r, 180), (hw - r, z0 + r, 270)):
            for k in range(n + 1):
                a = math.radians(a0 + 90 * k / n)
                pts.append((x, yc + cy + r * math.cos(a), cz + r * math.sin(a)))
        return pts

    def loft(self, sections, color, slot=0, caps=True, n=4, pick=None, yc=0.0):
        """sections: [(x, half_width, z_bottom, z_top, corner_radius)] from front to back. pick(mid_point, normal) may
        return (color, slot) for a face, to put glass or trim on part of the skin."""
        rings = [self.ring(*s, n=n, yc=yc) for s in sections]
        m = len(rings[0])
        for a, b in zip(rings, rings[1:]):
            for i in range(m):
                j = (i + 1) % m
                quad = [a[i], b[i], b[j], a[j]]
                c, s = color, slot
                if pick:
                    mid = Vector([sum(p[k] for p in quad) / 4 for k in range(3)])
                    nrm = (Vector(quad[1]) - Vector(quad[0])).cross(Vector(quad[3]) - Vector(quad[0]))
                    got = pick(mid, nrm.normalized() if nrm.length > 1e-6 else Vector((0, 0, 1)))
                    if got: c, s = got
                self.face(quad, c, s)
        if caps:
            self.face(list(reversed(rings[0])), color, slot)
            self.face(rings[-1], color, slot)

    def rbox(self, c, s, r, color, slot=0, pick=None):
        x, y, z = c
        self.loft([(x + s[0] / 2, s[1] / 2, z - s[2] / 2, z + s[2] / 2, r), (x - s[0] / 2, s[1] / 2, z - s[2] / 2, z + s[2] / 2, r)], color, slot, pick=pick, yc=y)

    def wheel(self, x, y, r, w, side, rim=CHROME, segs=20, dual=False):
        """Tyre with rounded shoulders and a dished rim. side = +1 / -1: which way the outer face looks."""
        prof = [(-w / 2, r * 0.88), (-w / 2 + w * 0.14, r), (w / 2 - w * 0.14, r), (w / 2, r * 0.88), (w / 2, r * 0.62)]   # (across, radius)
        for k in range(segs):
            a0, a1 = 2 * math.pi * k / segs, 2 * math.pi * (k + 1) / segs
            for (u0, r0), (u1, r1) in zip(prof, prof[1:]):
                q = [(x + r0 * math.cos(a0), y + side * u0, r + r0 * math.sin(a0)), (x + r0 * math.cos(a1), y + side * u0, r + r0 * math.sin(a1)),
                     (x + r1 * math.cos(a1), y + side * u1, r + r1 * math.sin(a1)), (x + r1 * math.cos(a0), y + side * u1, r + r1 * math.sin(a0))]
                self.face(q if side > 0 else list(reversed(q)), TYRE)
            # rim: a lip, a dish, a hub
            rp = [(w / 2, r * 0.62), (w / 2 - w * 0.06, r * 0.56), (w / 2 - w * 0.3, r * 0.22), (w / 2 - w * 0.2, 0.0)]
            for (u0, r0), (u1, r1) in zip(rp, rp[1:]):
                q = [(x + r0 * math.cos(a0), y + side * u0, r + r0 * math.sin(a0)), (x + r0 * math.cos(a1), y + side * u0, r + r0 * math.sin(a1)),
                     (x + r1 * math.cos(a1), y + side * u1, r + r1 * math.sin(a1)), (x + r1 * math.cos(a0), y + side * u1, r + r1 * math.sin(a0))]
                self.face(q if side > 0 else list(reversed(q)), rim if k % 4 else STEEL)
            q = [(x, y - side * w / 2, r), (x + r * 0.88 * math.cos(a1), y - side * w / 2, r + r * 0.88 * math.sin(a1)), (x + r * 0.88 * math.cos(a0), y - side * w / 2, r + r * 0.88 * math.sin(a0))]
            self.face(q if side > 0 else list(reversed(q)), TYRE)                      # inner face
        if dual: self.wheel(x, y - side * (w + 3), r, w, side, rim, segs)

    def arch(self, x, y, r, side, segs=12):
        """Dark wheel-arch opening drawn on the body side (a fan, so it stays inside its own outline)."""
        pts = [(x + r * math.cos(math.pi * k / segs), y, r * 0.86 + r * math.sin(math.pi * k / segs)) for k in range(segs + 1)]
        pts = [(x + r, y, r * 0.3)] + pts + [(x - r, y, r * 0.3)]
        c = (x, y, r * 0.8)
        for p0, p1 in zip(pts, pts[1:]):
            self.face([c, p0, p1] if side < 0 else [c, p1, p0], BLACK)

    def export(self, name):
        bmesh.ops.remove_doubles(self.bm, verts=self.bm.verts, dist=0.01)
        bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        mn = Vector((min(v.co.x for v in self.bm.verts), min(v.co.y for v in self.bm.verts), min(v.co.z for v in self.bm.verts)))
        mx = Vector((max(v.co.x for v in self.bm.verts), max(v.co.y for v in self.bm.verts), max(v.co.z for v in self.bm.verts)))
        c = (mn + mx) / 2
        for v in self.bm.verts: v.co -= c
        me = bpy.data.meshes.new(name); self.bm.to_mesh(me); self.bm.free()
        for p in me.polygons: p.use_smooth = True
        for m in ('M_TrafficBody', 'M_TrafficGlass', 'M_TrafficLights'):
            me.materials.append(bpy.data.materials.get(m) or bpy.data.materials.new(m))
        ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob)
        bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
        try: bpy.ops.object.shade_smooth_by_angle(angle=math.radians(36))
        except Exception: pass
        bpy.ops.export_scene.fbx(filepath=f'{OUT}/SM_{name}.fbx', use_selection=True, apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                                 axis_forward='X', axis_up='Z', mesh_smooth_type='OFF', colors_type='LINEAR', bake_space_transform=True)
        size = mx - mn
        tris = sum(len(p.vertices) - 2 for p in me.polygons)
        print(f'TRAFFIC {name}: procedural, {tris} tris, size {size.x / 100:.2f} x {size.y / 100:.2f} x {size.z / 100:.2f} m')
        with open(f'{OUT}/SM_{name}.json', 'w') as f: json.dump({'source': 'procedural', 'tris': tris, 'size_m': [round(size.x / 100, 3), round(size.y / 100, 3), round(size.z / 100, 3)]}, f)
        bpy.data.objects.remove(ob, do_unlink=True)


# ------------------------------------------------------------------------------------------------ passenger cars
def car(L, W, H, wr, hood, deck, body=PAINT, roof=None, belt=0.56, boxy=0.0, rails=False, chrome=False, plate=WHITE, tail_h=0.0):
    """hood / deck: length of bonnet and of boot (0 for a hatchback / van tail) as fractions of L.
    boxy 0..1 squares the shoulders and stands the glass up (vans, MUVs)."""
    m = Mesh()
    hw, nose, tail = W / 2, L / 2, -L / 2
    zb = wr * 0.62                      # sill
    zbelt = H * belt
    r = 14 * (1 - boxy * 0.5)
    xw0 = nose - L * hood               # windscreen base
    xr0 = tail + L * deck               # rear glass base
    # lower body: nose, bonnet rising to the scuttle, doors, boot
    m.loft([(nose, hw * 0.80, zb + 12, zbelt * 0.70, r), (nose - 10, hw * 0.96, zb + 2, zbelt * 0.80, r), (nose - L * hood * 0.5, hw, zb, zbelt * 0.92, r),
            (xw0, hw, zb, zbelt, r), (xr0, hw, zb, zbelt + (H - zbelt) * tail_h, r),
            (tail + 10, hw * 0.97, zb + 2, zbelt * (0.98 if deck > 0.04 else 1.0) + (H - zbelt) * tail_h, r), (tail, hw * 0.84, zb + 14, zbelt * 0.86, r)], body)
    # glasshouse: one glass canopy narrowing towards the roof, roof skin and pillars over it
    rake_f = (H - zbelt) * (1.25 - boxy * 0.7); rake_r = (H - zbelt) * (1.0 - boxy * 0.75) if deck > 0.04 else (H - zbelt) * (0.55 - boxy * 0.4)
    xf1, xr1 = xw0 - rake_f, xr0 + rake_r
    tw = 0.80 + boxy * 0.1              # how much narrower the roof is than the shoulders
    rc = roof or body
    pillars = [(xf1 - (xf1 - xr1) * 0.45, 5.0), (xr1 + 9 + boxy * 4, 9.0 + boxy * 4)] + ([(xf1 - (xf1 - xr1) * 0.74, 4.5)] if boxy > 0.3 else [])
    def canopy(p, n):
        if n.z > 0.75 and xr1 - 1 < p.x < xf1 + 1: return rc, 0                                    # roof skin
        if abs(n.y) > 0.35 and any(abs(p.x - xp) < w for xp, w in pillars): return rc, 0            # B and C pillars
        if abs(n.y) > 0.35 and abs(p.z - (H - 4)) < 3.5: return rc, 0                               # cant rail
        return None
    steps = 28
    mids = [(xf1 - (xf1 - xr1) * k / steps, hw * tw, zbelt - 6, H, 11) for k in range(steps + 1)]
    m.loft([(xw0 + 2, hw * 0.93, zbelt - 6, zbelt + 1, 4)] + mids + [(xr0 - 2, hw * 0.93, zbelt - 6, zbelt + 1, 4)], GLASS, 1, caps=False, pick=canopy)
    for side in (-1, 1):
        m.box((xw0 - 16, side * (hw + 7), zbelt + 7), (9, 14, 8), body if not chrome else CHROME)                 # mirror
        m.box((xw0 - 16, side * (hw + 1), zbelt + 4), (4, 6, 3), BLACK)
        # lamps: wrapped round the corners
        m.rbox((nose - 9, side * hw * 0.64, zbelt * 0.74), (14, hw * 0.46, 11), 4, HEAD, 2)
        m.rbox((tail + 8, side * hw * 0.66, zbelt * (0.84 if deck > 0.04 else 0.9)), (13, hw * 0.44, 12 + 16 * (tail_h > 0)), 4, TAIL, 2)
        m.box((nose - 4, side * hw * 0.7, zb + 16), (5, 14, 6), AMBER, 2)
        for xw in (nose - L * 0.19, tail + L * 0.19):
            m.arch(xw, side * (hw + 0.4), wr * 1.16, side)
            m.wheel(xw, side * (hw - 10), wr, 19, side)
        m.box((0, side * (hw + 0.6), zb + 5), (L * 0.55, 1.2, 9), BLACK)                                          # sill trim
    m.box((nose - 2, 0, zb + 9), (7, W * 0.9, 13), BLACK); m.box((tail + 2, 0, zb + 9), (7, W * 0.9, 13), BLACK)   # bumper inserts
    m.box((nose - 1.5, 0, zbelt * 0.72), (3, W * 0.36, 9), CHROME if chrome else BLACK)                            # grille
    m.box((nose - 0.6, 0, zb + 22), (1.6, 46, 11), plate); m.box((tail + 0.6, 0, zbelt * 0.62), (1.6, 46, 11), plate)
    m.box((0, 0, zb + 2), (L * 0.86, W * 0.9, 4), BLACK)                                                           # floor
    if rails:
        for side in (-1, 1): m.box(((xf1 + xr1) / 2, side * hw * 0.62, H + 3), ((xf1 - xr1) * 0.8, 3, 3), STEEL)
    return m


def hatchback(): return car(385, 172, 152, 29, 0.24, 0.0, tail_h=0.25)
def sedan(): return car(425, 173, 149, 30, 0.24, 0.16, chrome=True)
def taxi(): return car(400, 168, 150, 28, 0.25, 0.15, body=(0.02, 0.02, 0.022, 0.0), roof=YELLOW, plate=YELLOW)
def muv(): return car(470, 183, 178, 33, 0.21, 0.0, boxy=0.6, rails=True, belt=0.54, tail_h=0.3)


def pickup():
    """Small goods carrier: forward-control cab, drop-side load bed."""
    m = Mesh(); L, W, H, wr = 430, 160, 185, 27
    hw = W / 2
    m.loft([(215, hw * 0.9, 45, 110, 10), (205, hw, 40, 175, 14), (120, hw, 40, 185, 12), (112, hw, 40, 185, 6)], PAINT,
           pick=lambda p, n: (GLASS, 1) if (p.z > 112 and p.z < 172 and (abs(n.y) > 0.7 or n.x > 0.5)) else None)
    m.box((-55, 0, 52), (330, W * 0.7, 14), BLACK)                                                                 # chassis
    m.box((-55, 0, 66), (322, W, 6), STEEL)                                                                        # bed floor
    for side in (-1, 1):
        m.box((-55, side * (hw - 2), 88), (322, 4, 40), PAINT)                                                     # drop sides
        for k in range(4): m.box((-190 + k * 90, side * (hw + 0.5), 88), (5, 2, 40), STEEL)
        m.box((213, side * hw * 0.62, 80), (6, 22, 12), HEAD, 2); m.box((-216, side * hw * 0.74, 78), (4, 16, 12), TAIL, 2)
        m.box((150, side * (hw + 8), 135), (6, 14, 16), BLACK)
        for xw in (150, -150): m.wheel(xw, side * (hw - 9), wr, 17, side, rim=STEEL)
    m.box((-216, 0, 88), (4, W, 40), PAINT); m.box((112, 0, 100), (4, W, 70), PAINT)                              # tailgate, headboard
    m.box((216, 0, 50), (6, W * 0.94, 14), BLACK); m.box((-218, 0, 60), (2, 44, 11), YELLOW)
    return m


def tempo():
    """Tempo traveller: tall van-bodied minibus."""
    m = Mesh(); L, W, H, wr = 560, 198, 262, 35
    hw = W / 2
    def skin(p, n):
        if p.z > 150 and p.z < 222:
            if n.x > 0.5: return GLASS, 1
            if abs(n.y) > 0.7 and p.x < 190 and (int((p.x + 300) // 6) % 12) < 10: return GLASS, 1
        if abs(n.y) > 0.7 and 118 < p.z < 132: return (0.1, 0.25, 0.55, 0.0), 0                                    # waist stripe
        return None
    xs = [280, 262, 215] + [215 - 6 * k for k in range(1, 82)] + [-280]
    secs = []
    for x in xs:
        if x >= 262: secs.append((x, hw * (0.86 if x == 280 else 0.98), 48, 150 if x == 280 else 190, 16))
        elif x == -280: secs.append((x, hw * 0.96, 50, H - 6, 16))
        else: secs.append((x, hw, 44, H, 20))
    m.loft(secs, PAINT, pick=skin)
    for side in (-1, 1):
        m.box((276, side * hw * 0.62, 95), (8, 26, 14), HEAD, 2); m.box((-281, side * hw * 0.8, 110), (3, 12, 34), TAIL, 2)
        m.box((235, side * (hw + 9), 170), (6, 14, 22), BLACK)
        for xw in (190, -150):
            m.arch(xw, side * (hw + 0.4), wr * 1.14, side); m.wheel(xw, side * (hw - 11), wr, 21, side, rim=STEEL)
    m.box((282, 0, 56), (5, W * 0.95, 16), BLACK); m.box((-282, 0, 56), (5, W * 0.95, 16), BLACK)
    m.box((283, 0, 110), (2, 70, 14), BLACK); m.box((-283, 0, 80), (2, 46, 11), YELLOW)
    m.box((20, 0, H + 6), (300, W * 0.7, 10), STEEL)                                                               # roof carrier
    return m


# ------------------------------------------------------------------------------------------------ heavy vehicles
def cab(m, x0, W, H, color=PAINT, zc=95):
    """Forward-control lorry cab from x0 (back wall) forward 185 cm. Returns the nose x."""
    hw, nose = W / 2, x0 + 185
    def skin(p, n):
        if 190 < p.z < 262 and n.x > 0.45 and abs(p.y) < hw - 14: return GLASS, 1
        if 190 < p.z < 255 and abs(n.y) > 0.7 and x0 + 55 < p.x < nose - 22: return GLASS, 1
        if n.x > 0.6 and 150 < p.z < 178 and abs(p.y) < hw * 0.6: return BLACK, 0                                   # grille band
        return None
    xs = [nose, nose - 6, nose - 12] + [nose - 12 - 6 * k for k in range(1, 27)] + [x0]
    secs = []
    for x in xs:
        top = H - (26 if x >= nose - 6 else 8 if x >= nose - 30 else 0)
        secs.append((x, hw * (0.95 if x == nose else 1.0), zc, top, 16))
    m.loft(secs, color, pick=skin)
    for side in (-1, 1):
        m.rbox((nose - 2, side * hw * 0.66, 128), (8, 34, 18), 4, HEAD, 2)
        m.box((nose - 1, side * hw * 0.9, 150), (4, 10, 8), AMBER, 2)
        m.box((nose - 30, side * (hw + 16), 225), (6, 18, 34), BLACK); m.box((nose - 30, side * (hw + 6), 236), (3, 16, 3), BLACK)   # mirrors on arms
        m.box((x0 + 80, side * (hw + 1.5), 86), (60, 3, 10), BLACK)                                                # steps
    m.box((nose - 2, 0, 92), (10, W * 0.98, 26), BLACK)                                                            # bumper
    m.face([(nose + 0.6, -(hw - 16), 184), (nose + 0.6, hw - 16, 184), (nose - 5.4, hw - 18, H - 30), (nose - 5.4, -(hw - 18), H - 30)], GLASS, 1)   # windscreen
    m.box((nose - 2.5, 0, (184 + H - 30) / 2), (5, 4, H - 214), color)                                              # centre pillar
    m.box((nose + 0.5, 0, 162), (2, W * 0.62, 26), BLACK)                                                          # grille
    for k in range(4): m.box((nose + 1.2, 0, 152 + k * 7), (1.5, W * 0.58, 2), STEEL)
    m.box((nose + 1, 0, 106), (2, 50, 12), YELLOW)
    m.box((nose - 60, 0, H + 6), (90, W * 0.86, 12), (0.75, 0.55, 0.1, 0.0))                                       # visor / carrier board
    return nose


def chassis(m, L, W, axles, x_front, wr=50):
    hw = W / 2
    m.box((0, 0, 82), (L * 0.94, 90, 22), BLACK)
    for side in (-1, 1):
        m.wheel(x_front, side * (hw - 15), wr, 27, side, rim=STEEL)
        m.box((x_front, side * (hw - 14), wr * 2 + 8), (wr * 2.5, 32, 5), BLACK)                                   # front mudguard
        for xa in axles:
            m.wheel(xa, side * (hw - 15), wr, 26, side, rim=STEEL, dual=True)
        m.box((sum(axles) / len(axles), side * (hw - 28), wr * 2 + 10), (wr * 2.3 * len(axles) + 20, 58, 5), BLACK)   # rear mudguards
        m.rbox((x_front - 150, side * (hw - 30), 70), (90, 44, 44), 14, STEEL)                                     # fuel tank / battery box
        m.box((-L / 2 + 6, side * (hw - 22), 96), (4, 26, 14), TAIL, 2)
    m.box((-L / 2 + 3, 0, 62), (6, W * 0.9, 12), (0.75, 0.1, 0.08, 0.0))                                           # under-run bar
    m.box((-L / 2 + 1, 0, 96), (2, 50, 12), YELLOW)


def truck():
    """Three-axle open lorry, load sheeted with a roped tarpaulin."""
    m = Mesh(); L, W, H = 880, 250, 300
    nose = cab(m, L / 2 - 185, W, 278)
    chassis(m, L, W, (-240, -360), L / 2 - 115)
    x1, x0 = L / 2 - 200, -L / 2 + 4
    wood = (0.3, 0.17, 0.07, 0.0)
    m.box(((x0 + x1) / 2, 0, 112), (x1 - x0, W, 12), wood)
    for side in (-1, 1):
        m.box(((x0 + x1) / 2, side * (W / 2 - 2), 160), (x1 - x0, 4, 90), PAINT)
        for k in range(9): m.box((x0 + 20 + k * (x1 - x0 - 40) / 8, side * (W / 2 + 1), 160), (7, 3, 92), (0.75, 0.55, 0.1, 0.0))
        m.box(((x0 + x1) / 2, side * (W / 2 + 1), 204), (x1 - x0, 3, 5), (0.75, 0.55, 0.1, 0.0))
    m.box((x0 + 2, 0, 160), (4, W, 90), (0.1, 0.32, 0.6, 0.0)); m.box((x1 - 2, 0, 190), (4, W, 150), wood)
    tarp = (0.1, 0.2, 0.42, 0.0)
    n = 14
    secs = [(x1 - 6 - k * (x1 - x0 - 12) / n, W / 2 - 5 - 2 * math.sin(k * 2.1), 196, H - 8 + 9 * math.sin(k * 1.7) - (26 if k in (0, n) else 0), 46) for k in range(n + 1)]
    m.loft(secs, tarp)                                                                                              # lumpy sheeted load
    for k in range(1, n, 2): m.box((secs[k][0], 0, 250), (2.5, W - 4, 104), (0.55, 0.5, 0.4, 0.0))                 # ropes
    return m


def container():
    """Two-axle rigid lorry with a corrugated box body."""
    m = Mesh(); L, W, H = 820, 250, 345
    cab(m, L / 2 - 185, W, 278)
    chassis(m, L, W, (-250,), L / 2 - 115)
    x1, x0 = L / 2 - 196, -L / 2 + 4
    def skin(p, n):
        if abs(n.y) > 0.7 or n.x < -0.7:                                                                            # ribs: light and shade alternate
            return ((0.62, 0.62, 0.62, 1.0) if int((p.x - x0) // 9) % 2 else PAINT), 0
        return None
    xs = [x1 - 9 * k for k in range(int((x1 - x0) // 9) + 1)] + [x0]
    m.loft([(x, W / 2 - (1.5 if i % 2 else 0), 108, H, 5) for i, x in enumerate(xs)], PAINT, pick=skin)
    for side in (-1, 1):
        for xk in (x0 + 8, x1 - 8): m.box((xk, side * (W / 2 - 3), (108 + H) / 2), (12, 8, H - 106), STEEL)        # corner posts
    for y in (-60, 60): m.box((x0 - 1.5, y, 225), (3, 5, 220), STEEL)                                               # door locking bars
    m.box((x0 - 1, 0, 225), (2, 3, 232), BLACK)
    return m


def tanker():
    """Three-axle fuel tanker."""
    m = Mesh(); L, W, H = 900, 250, 318
    cab(m, L / 2 - 185, W, 278)
    chassis(m, L, W, (-250, -370), L / 2 - 115)
    x1, x0, rz, cz = L / 2 - 205, -L / 2 + 30, 96, 212
    secs = [(x1, 40, cz - 36, cz + 36, 35), (x1 - 14, 96, cz - 78, cz + 78, 76), (x1 - 34, 118, cz - rz, cz + rz, 94),
            (x0 + 34, 118, cz - rz, cz + rz, 94), (x0 + 14, 96, cz - 78, cz + 78, 76), (x0, 40, cz - 36, cz + 36, 35)]
    m.loft(secs, PAINT, n=6, pick=lambda p, n: ((0.72, 0.1, 0.05, 0.0), 0) if abs(p.z - cz) < 16 and abs(n.y) > 0.6 else None)   # hazard band
    for k in range(4): m.box((x1 - 90 - k * 150, 0, cz - rz - 6), (16, 150, 30), BLACK)                             # saddles
    m.box(((x0 + x1) / 2, 0, cz + rz + 3), (x1 - x0 - 120, 60, 5), STEEL)                                           # catwalk
    for k in range(3): m.rbox((x1 - 140 - k * 190, 0, cz + rz + 10), (46, 46, 16), 8, STEEL)                        # manhole covers
    for side in (-1, 1): m.box(((x0 + x1) / 2, side * 32, cz + rz + 18), (x1 - x0 - 120, 3, 3), STEEL)
    m.box((x0 - 6, 0, 120), (10, 150, 40), STEEL)                                                                   # rear valve box
    return m


def bus():
    """City single-decker."""
    m = Mesh(); L, W, H, wr = 1120, 255, 315, 50
    hw = W / 2
    cream = (0.8, 0.76, 0.62, 0.0)
    def skin(p, n):
        side = abs(n.y) > 0.7
        if 172 < p.z < 262:
            if n.x > 0.5 and abs(p.y) < hw - 12 and p.z > 150: return GLASS, 1
            if n.x < -0.5 and abs(p.y) < hw - 30 and p.z > 190: return GLASS, 1
            if side and -L / 2 + 40 < p.x < L / 2 - 30 and (int((p.x + L / 2) // 8) % 14) < 12: return GLASS, 1
        if side and 150 < p.z <= 172: return cream, 0                                                              # waist band
        if p.z > 286: return cream, 0                                                                               # roof
        return None
    xs = [L / 2, L / 2 - 8] + [L / 2 - 8 * k for k in range(2, int(L // 8))] + [-L / 2]
    m.loft([(x, hw * (0.96 if abs(x) == L / 2 else 1.0), 52, H - (10 if abs(x) == L / 2 else 0), 20) for x in xs], PAINT, pick=skin)
    for side in (-1, 1):
        m.rbox((L / 2 - 2, side * hw * 0.68, 96), (8, 40, 18), 5, HEAD, 2); m.box((L / 2 - 1, side * hw * 0.9, 116), (4, 10, 8), AMBER, 2)
        m.box((-L / 2 + 1, side * hw * 0.78, 120), (4, 16, 40), TAIL, 2)
        m.box((L / 2 - 20, side * (hw + 18), 235), (6, 20, 40), BLACK); m.box((L / 2 - 20, side * (hw + 7), 250), (3, 18, 3), BLACK)
        for xw in (L / 2 - 250, -L / 2 + 290):
            m.arch(xw, side * (hw + 0.4), wr * 1.14, side); m.wheel(xw, side * (hw - 16), wr, 27, side, rim=STEEL, dual=xw < 0)
    for xd in (L / 2 - 120, -60):                                                                                    # doors on the kerb (left) side
        m.box((xd, hw + 0.8, 150), (86, 1.6, 190), (0.05, 0.05, 0.055, 0.0)); m.box((xd, hw + 1.2, 200), (74, 1.6, 80), GLASS, 1)
    m.face([(L / 2 + 0.6, -(hw - 14), 140), (L / 2 + 0.6, hw - 14, 140), (L / 2 + 0.6, hw - 16, 268), (L / 2 + 0.6, -(hw - 16), 268)], GLASS, 1)   # windscreen
    m.face([(-L / 2 - 0.6, hw - 34, 180), (-L / 2 - 0.6, -(hw - 34), 180), (-L / 2 - 0.6, -(hw - 34), 262), (-L / 2 - 0.6, hw - 34, 262)], GLASS, 1)  # rear window
    m.box((L / 2 + 0.5, 0, 112), (2, W * 0.5, 22), BLACK)
    m.box((L / 2 + 1, 0, 282), (2, 170, 22), (0.95, 0.5, 0.05, 0.0), 2)                                              # destination board
    m.box((L / 2 - 1, 0, 60), (8, W * 0.97, 22), BLACK); m.box((-L / 2 + 1, 0, 60), (8, W * 0.97, 22), BLACK)
    m.box((-L / 2 - 0.5, 0, 100), (2, 50, 12), YELLOW)
    return m


# ------------------------------------------------------------------------------------------------ small ones
def auto_rickshaw():
    """Three-wheeler: black body, yellow hood."""
    m = Mesh(); W = 132
    blk = (0.02, 0.02, 0.022, 0.0)
    m.loft([(128, 20, 40, 86, 12), (110, 34, 34, 100, 14), (70, 58, 28, 96, 12), (-128, 64, 28, 92, 10), (-134, 60, 34, 86, 10)], blk)        # tub with pointed nose
    m.loft([(72, 56, 150, 172, 10), (30, 62, 160, 178, 12), (-110, 64, 156, 176, 12), (-132, 62, 100, 168, 14)], YELLOW)                       # hood, curving down behind
    m.loft([(-110, 64, 92, 158, 6), (-134, 61, 90, 150, 6)], YELLOW, pick=lambda p, n: (GLASS, 1) if n.x < -0.5 and 110 < p.z < 146 and abs(p.y) < 34 else None)
    for side in (-1, 1):
        m.box((66, side * 54, 124), (4, 4, 58), blk); m.box((-20, side * 62, 124), (4, 3, 64), blk)                # hood frames
        m.box((-132, side * 46, 70), (3, 14, 9), TAIL, 2); m.box((-132, side * 30, 70), (3, 8, 9), AMBER, 2)
        m.box((104, side * 40, 96), (4, 8, 7), AMBER, 2)
        m.wheel(-92, side * 56, 21, 12, side, rim=STEEL)
        m.box((-92, side * 60, 46), (58, 16, 4), blk)
    m.face([(74, -50, 100), (74, 50, 100), (68, 50, 152), (68, -50, 152)], GLASS, 1)                               # windscreen
    m.face(list(reversed([(72, -50, 100), (72, 50, 100), (66, 50, 152), (66, -50, 152)])), GLASS, 1)
    m.rbox((124, 0, 92), (8, 18, 16), 6, HEAD, 2)
    m.wheel(108, 0, 21, 12, 1, rim=STEEL); m.box((108, 0, 46), (56, 20, 4), blk)                                     # front wheel and guard
    m.rbox((-70, 0, 104), (56, 108, 30), 8, (0.12, 0.05, 0.03, 0.0))                                                # bench
    m.rbox((-96, 0, 130), (14, 108, 50), 6, (0.12, 0.05, 0.03, 0.0))
    m.rbox((22, 0, 100), (30, 44, 24), 8, (0.05, 0.05, 0.05, 0.0))                                                  # driver's seat
    m.rbox((18, 0, 134), (20, 38, 52), 9, (0.55, 0.5, 0.42, 0.0)); m.rbox((20, 0, 172), (20, 19, 23), 9, SKIN)       # driver
    m.box((-134.5, 0, 52), (2, 40, 11), YELLOW)
    return m


def bike():
    """Commuter motorcycle and rider."""
    m = Mesh()
    for xw in (66, -66):
        m.wheel(xw, 0, 30, 9, 1, rim=STEEL); m.wheel(xw, 0, 30, 9, -1, rim=STEEL)
    m.loft([(40, 11, 74, 96, 9), (10, 15, 72, 100, 10), (-20, 12, 74, 92, 8)], PAINT)                              # tank
    m.loft([(-18, 13, 82, 92, 5), (-78, 12, 84, 94, 5)], BLACK)                                                     # seat
    m.loft([(-40, 11, 66, 84, 6), (-92, 8, 76, 88, 5)], PAINT)                                                      # tail panel
    m.rbox((4, 0, 52), (40, 26, 34), 8, STEEL)                                                                      # engine
    m.box((20, 0, 66), (70, 5, 5), BLACK); m.box((-30, 0, 44), (80, 5, 5), BLACK)                                   # frame, swing arm
    for side in (-1, 1):
        m.box((66 - 8, side * 5, 62), (5, 3, 66), STEEL)                                                            # forks
        m.box((-52, side * 12, 40), (62, 6, 6), CHROME)                                                             # exhaust, guard
        m.box((52, side * 26, 106), (4, 22, 4), BLACK)                                                              # handlebar halves
        m.box((54, side * 34, 118), (2, 10, 7), BLACK)                                                              # mirrors
        m.loft([(-4, 7, 62, 100, 6), (30, 6, 44, 60, 5)], (0.08, 0.09, 0.14, 0.0), yc=side * 15)                    # thigh to knee
        m.loft([(28, 6, 28, 60, 5), (22, 6, 22, 34, 4)], (0.08, 0.09, 0.14, 0.0), yc=side * 15)                     # shin
        m.loft([(-12, 6, 126, 140, 5), (46, 5, 104, 114, 4)], (0.5, 0.52, 0.56, 0.0), yc=side * 22)                 # arm
    m.rbox((70, 0, 100), (10, 18, 16), 6, HEAD, 2); m.box((-94, 0, 86), (3, 12, 7), TAIL, 2)
    m.loft([(-2, 17, 96, 150, 12), (-22, 19, 96, 148, 12)], (0.5, 0.52, 0.56, 0.0))                                 # torso (leaning a little)
    m.loft([(8, 11, 150, 178, 10), (-14, 11, 150, 178, 10)], (0.1, 0.1, 0.11, 0.0), n=5)                            # helmet
    m.box((9, 0, 164), (2, 16, 8), GLASS, 1)                                                                        # visor
    m.box((-96, 0, 60), (2, 18, 9), WHITE)
    return m


BUILD = {'Hatchback': hatchback, 'Sedan': sedan, 'Taxi': taxi, 'MUV': muv, 'Pickup': pickup, 'Tempo': tempo, 'Truck': truck,
         'Container': container, 'Tanker': tanker, 'Bus': bus, 'Auto': auto_rickshaw, 'Bike': bike}
if __name__ == '__main__':
    for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
    want = [a for a in (sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else [])] or list(BUILD)
    for name in want: BUILD[name]().export(name)
