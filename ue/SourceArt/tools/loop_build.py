"""OG Ring: a designed ~5 km closed road through rolling hills (run inside Blender).

Outputs SourceArt/Loop/out: terrain tiles, road, verges, kerbs, guard rails (FBX, centimetres), loop.json (road centreline,
foliage/rock instances, manifest). Same conventions as bigsur_build.py so the same Unreal import works.
"""
import bpy, json, math, os, random
import numpy as np

_ART = __import__('os').environ.get('OG_SOURCEART') or __import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(globals().get('__file__') or __import__('sys').argv[0])))   # the SourceArt folder (parent of tools/)
OUT = (_ART + '/Loop/out')
os.makedirs(OUT, exist_ok=True)
GRID, TILE = 3.0, 300.0
rng = random.Random(4242)
for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
for blk in (bpy.data.meshes, bpy.data.materials):
    for b in list(blk): blk.remove(b)

# ------------------------------------------------------------------ the track: closed Catmull-Rom through hand-placed points (m)
CTRL = [(0, 0), (380, -20), (720, 30), (980, 160), (1080, 380), (1000, 560), (820, 610), (700, 520), (640, 380), (520, 330),
        (420, 420), (430, 600), (520, 760), (480, 900), (300, 960), (100, 900), (-60, 760), (-120, 560), (-60, 400), (-170, 260),
        (-220, 120), (-150, 20)]
def catmull(pts, step):
    n = len(pts); out = []
    for i in range(n):
        p0, p1, p2, p3 = (np.array(pts[(i + k) % n], float) for k in (-1, 0, 1, 2))
        seg = np.linalg.norm(p2 - p1); m = max(2, int(seg / 0.5))
        for t in np.linspace(0, 1, m, endpoint=False):
            t2, t3 = t * t, t * t * t
            out.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3))
    out = np.array(out)
    # resample at even spacing
    d = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(np.vstack([out, out[:1]]), axis=0), axis=1))])
    L = d[-1]; s = np.arange(0, L, step)
    closed = np.vstack([out, out[:1]])
    return np.stack([np.interp(s, d, closed[:, 0]), np.interp(s, d, closed[:, 1])], 1), L
CTRL = [(x * 1.145, y * 1.145) for x, y in CTRL]          # ~5.0 km
P, LENGTH = catmull(CTRL, 2.0)
N = len(P)
Fw = np.roll(P, -1, axis=0) - np.roll(P, 1, axis=0); Fw /= np.linalg.norm(Fw, axis=1)[:, None]
Lv = np.stack([-Fw[:, 1], Fw[:, 0]], 1)
curv = np.cross(np.roll(Fw, -3, axis=0), np.roll(Fw, 3, axis=0)) / 12.0     # signed curvature (1/m), + = turning left
print('loop length', round(LENGTH), 'm, min radius', round(1 / max(1e-4, np.abs(curv).max())), 'm')

# ------------------------------------------------------------------ terrain: rolling hills
x0, y0 = P[:, 0].min() - 450, P[:, 1].min() - 450
x1, y1 = P[:, 0].max() + 450, P[:, 1].max() + 450
NX, NY = int((x1 - x0) / GRID) + 1, int((y1 - y0) / GRID) + 1
XS = x0 + np.arange(NX) * GRID; YS = y0 + np.arange(NY) * GRID
GX, GY = np.meshgrid(XS, YS)
def vnoise(xs, ys, f, seed):
    r = np.random.default_rng(seed); g = r.random((128, 128))
    u = (xs * f) % 128; v = (ys * f) % 128
    i0 = np.floor(u).astype(int); j0 = np.floor(v).astype(int); fu = u - i0; fv = v - j0
    fu = fu * fu * (3 - 2 * fu); fv = fv * fv * (3 - 2 * fv); i1 = (i0 + 1) % 128; j1 = (j0 + 1) % 128
    return (g[j0, i0] * (1 - fu) + g[j0, i1] * fu) * (1 - fv) + (g[j1, i0] * (1 - fu) + g[j1, i1] * fu) * fv
H = (vnoise(GX, GY, 1 / 420, 1) * 55 + vnoise(GX, GY, 1 / 160, 2) * 14 + vnoise(GX, GY, 1 / 45, 3) * 2.5).astype(np.float32)
H += np.clip((np.hypot(GX - (x0 + x1) / 2, GY - (y0 + y1) / 2) - 900) / 600, 0, 1) ** 2 * 60   # hills rise toward the edges
def h_at(Hm, x, y):
    fx = (x - x0) / GRID; fy = (y - y0) / GRID
    i0 = int(np.clip(np.floor(fx), 0, NX - 2)); j0 = int(np.clip(np.floor(fy), 0, NY - 2)); ax = min(max(fx - i0, 0), 1); ay = min(max(fy - j0, 0), 1)
    return float(Hm[j0, i0] * (1 - ax) * (1 - ay) + Hm[j0, i0 + 1] * ax * (1 - ay) + Hm[j0 + 1, i0] * (1 - ax) * ay + Hm[j0 + 1, i0 + 1] * ax * ay)

# road profile: terrain under the line, heavily smoothed (closed loop), grade-limited
Zt = np.array([h_at(H, x, y) for x, y in P])
k = np.exp(-0.5 * (np.arange(-75, 76) / 30.0) ** 2); k /= k.sum()
Zr = Zt.copy()
for _ in range(4):
    Zr = np.convolve(np.concatenate([Zr[-75:], Zr, Zr[:75]]), k, mode='valid')
grade = np.diff(np.append(Zr, Zr[0])) / 2.0
print('elevation', round(Zr.min(), 1), '..', round(Zr.max(), 1), 'm, max grade', round(float(np.abs(grade).max()) * 100, 1), '%')

LANE, SH, VERGE = 3.75, 1.0, 2.0
HALF = LANE + SH
DIST = np.full(H.shape, 1e9, np.float32); NEAR = np.zeros(H.shape, np.int32)
R = int((HALF + VERGE + 30) / GRID) + 1
for i in range(N):
    ci = int(round((P[i, 0] - x0) / GRID)); cj = int(round((P[i, 1] - y0) / GRID))
    a0, a1 = max(0, ci - R), min(NX, ci + R + 1); b0, b1 = max(0, cj - R), min(NY, cj + R + 1)
    d = np.sqrt((GX[b0:b1, a0:a1] - P[i, 0]) ** 2 + (GY[b0:b1, a0:a1] - P[i, 1]) ** 2)
    sub = DIST[b0:b1, a0:a1]; better = d < sub; sub[better] = d[better]; NEAR[b0:b1, a0:a1][better] = i
zr = Zr[NEAR]
SHELF = HALF + VERGE + 4.5
core = DIST < SHELF
bank = (DIST >= SHELF) & (DIST < SHELF + 26)
t = np.clip((DIST - SHELF) / 26.0, 0, 1); t = t * t * (3 - 2 * t)
H = np.where(core, zr - 0.2, H)
H = np.where(bank, (zr - 0.2) * (1 - t) + H * t, H)

# ------------------------------------------------------------------ meshes
CM = 100.0
def export(ob, name):
    bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
    bpy.ops.export_scene.fbx(filepath=f'{OUT}/{name}.fbx', use_selection=True, apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                             axis_forward='X', axis_up='Z', mesh_smooth_type='FACE', colors_type='LINEAR', bake_space_transform=True)
def mesh_from(name, verts, faces, uvs, mat):
    # Ground-like surfaces must face up, or the renderer back-face culls them and you see through the road.
    if 'Rail' not in name:
        V = verts
        def nz(f):
            a, b, c = V[f[0]], V[f[1]], V[f[2]]
            return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        faces = [tuple(reversed(f)) if nz(f) < 0 else f for f in faces]
    me = bpy.data.meshes.new(name); me.from_pydata(verts, [], faces); me.update()
    uv = me.uv_layers.new(name='UVMap')
    uv.data.foreach_set('uv', [c for f in me.polygons for li in f.loop_indices for c in uvs[me.loops[li].vertex_index]])
    for p in me.polygons: p.use_smooth = True
    me.materials.append(bpy.data.materials.get(mat) or bpy.data.materials.new(mat))
    ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob); return ob
manifest = []
def emit(ob, name, kind):
    export(ob, name); manifest.append({'name': name, 'kind': kind}); bpy.data.objects.remove(ob, do_unlink=True)

step = int(TILE / GRID)
for tj in range(0, NY - 1, step):
    for ti in range(0, NX - 1, step):
        j1, i1 = min(tj + step, NY - 1), min(ti + step, NX - 1)
        sub = H[tj:j1 + 1, ti:i1 + 1]; ny_, nx_ = sub.shape
        vx = XS[ti:i1 + 1]; vy = YS[tj:j1 + 1]
        verts = [(vx[a] * CM, vy[b] * CM, float(sub[b, a]) * CM) for b in range(ny_) for a in range(nx_)]
        uvs = [(vx[a] / 10.0, vy[b] / 10.0) for b in range(ny_) for a in range(nx_)]
        faces = [(b * nx_ + a, b * nx_ + a + 1, (b + 1) * nx_ + a + 1, (b + 1) * nx_ + a) for b in range(ny_ - 1) for a in range(nx_ - 1)]
        emit(mesh_from(f'SM_Loop_Terrain_{ti // step}_{tj // step}', verts, faces, uvs, 'M_BigSurTerrain'), f'SM_Loop_Terrain_{ti // step}_{tj // step}', 'terrain')
D = np.arange(N) * 2.0
def strip(name, off_a, off_b, dz_a, dz_b, mat, v0, v1):
    verts, uvs, faces = [], [], []
    for i in range(N + 1):
        j = i % N
        for off, dz, v in ((off_a, dz_a, v0), (off_b, dz_b, v1)):
            p = P[j] + Lv[j] * off
            verts.append((p[0] * CM, p[1] * CM, (Zr[j] + dz) * CM)); uvs.append((i * 2.0, v))
    for q in range(N):
        a = 2 * q; faces.append((a, a + 2, a + 3, a + 1))
    emit(mesh_from(name, verts, faces, uvs, mat), name, mat)
strip('SM_Loop_Road', HALF, -HALF, 0.0, 0.0, 'M_BigSurRoad', 0.0, 2 * HALF)
strip('SM_Loop_VergeL', HALF + VERGE, HALF, -0.06, 0.0, 'M_BigSurVerge', 0.0, VERGE)
strip('SM_Loop_VergeR', -HALF, -HALF - VERGE, 0.0, -0.06, 'M_BigSurVerge', 0.0, VERGE)
strip('SM_Loop_SkirtL', HALF + VERGE + 0.7, HALF + VERGE, -0.32, -0.06, 'M_BigSurVerge', VERGE + 0.7, VERGE)
strip('SM_Loop_SkirtR', -HALF - VERGE, -HALF - VERGE - 0.7, -0.06, -0.32, 'M_BigSurVerge', VERGE, VERGE + 0.7)

# kerbs (red/white, raised 4 cm) on the inside of tighter corners; guard rail on the outside where the ground falls away
kv, kf, ku = [], [], []
rv, rf, ru = [], [], []
def quad(V, F_, U, a, b, c, d_, uv):
    base = len(V); V += [a, b, c, d_]; U += uv; F_.append((base, base + 1, base + 2, base + 3))
for i in range(N):
    j = (i + 1) % N
    c = curv[i]
    if abs(c) > 1 / 260:
        side = 1 if c > 0 else -1                   # inside of the bend
        o0, o1 = side * (HALF - 0.05), side * (HALF + 0.9)
        pa, pb, pc, pd = P[i] + Lv[i] * o0, P[i] + Lv[i] * o1, P[j] + Lv[j] * o1, P[j] + Lv[j] * o0
        z0, z1 = Zr[i] + 0.04, Zr[j] + 0.04
        quad(kv, kf, ku, (pa[0] * CM, pa[1] * CM, z0 * CM), (pb[0] * CM, pb[1] * CM, (z0 - 0.02) * CM), (pc[0] * CM, pc[1] * CM, (z1 - 0.02) * CM), (pd[0] * CM, pd[1] * CM, z1 * CM),
             [(D[i], 0), (D[i], 1), (D[i] + 2, 1), (D[i] + 2, 0)])
        out_side = -side
        q = P[i] + Lv[i] * out_side * (HALF + VERGE + 8)
        if Zr[i] - h_at(H, *q) > 1.5 or abs(c) > 1 / 120:
            for (lo, hi) in ((0.35, 0.75),):
                ra, rb = P[i] + Lv[i] * out_side * (HALF + VERGE - 0.2), P[j] + Lv[j] * out_side * (HALF + VERGE - 0.2)
                quad(rv, rf, ru, (ra[0] * CM, ra[1] * CM, (Zr[i] + lo) * CM), (rb[0] * CM, rb[1] * CM, (Zr[j] + lo) * CM),
                     (rb[0] * CM, rb[1] * CM, (Zr[j] + hi) * CM), (ra[0] * CM, ra[1] * CM, (Zr[i] + hi) * CM), [(0, 0), (2, 0), (2, 1), (0, 1)])
                quad(rv, rf, ru, (ra[0] * CM, ra[1] * CM, (Zr[i] + hi) * CM), (rb[0] * CM, rb[1] * CM, (Zr[j] + hi) * CM),
                     (rb[0] * CM, rb[1] * CM, (Zr[j] + lo) * CM), (ra[0] * CM, ra[1] * CM, (Zr[i] + lo) * CM), [(0, 1), (2, 1), (2, 0), (0, 0)])
                if i % 2 == 0:
                    pp = P[i] + Lv[i] * out_side * (HALF + VERGE - 0.05)
                    for (dx, dy) in ((0.08, 0.08), (-0.08, 0.08), (-0.08, -0.08), (0.08, -0.08)):
                        pass
                    w = 0.08
                    for a_, b_ in (((-w, -w), (w, -w)), ((w, -w), (w, w)), ((w, w), (-w, w)), ((-w, w), (-w, -w))):
                        quad(rv, rf, ru, ((pp[0] + a_[0]) * CM, (pp[1] + a_[1]) * CM, (Zr[i] - 0.5) * CM), ((pp[0] + b_[0]) * CM, (pp[1] + b_[1]) * CM, (Zr[i] - 0.5) * CM),
                             ((pp[0] + b_[0]) * CM, (pp[1] + b_[1]) * CM, (Zr[i] + 0.7) * CM), ((pp[0] + a_[0]) * CM, (pp[1] + a_[1]) * CM, (Zr[i] + 0.7) * CM), [(0, 0), (1, 0), (1, 1), (0, 1)])
if kf: emit(mesh_from('SM_Loop_Kerbs', kv, kf, ku, 'M_LoopKerb'), 'SM_Loop_Kerbs', 'M_LoopKerb')
if rf: emit(mesh_from('SM_Loop_Rail', rv, rf, ru, 'M_BigSurRail'), 'SM_Loop_Rail', 'M_BigSurRail')

# ------------------------------------------------------------------ scenery instances
def h_final(x, y): return h_at(H, x, y)
def slope_at(x, y):
    e = 2.0; return math.hypot(h_final(x + e, y) - h_final(x - e, y), h_final(x, y + e) - h_final(x, y - e)) / (2 * e)
def road_dist(x, y):
    ci = int(round((x - x0) / GRID)); cj = int(round((y - y0) / GRID))
    if 0 <= ci < NX and 0 <= cj < NY: return float(DIST[cj, ci])
    return 1e9
inst = {}
def add(kind, x, y, sc=(0.8, 1.25), sink=0.05):
    inst.setdefault(kind, []).append([round(x, 2), round(y, 2), round(h_final(x, y) - sink, 2), round(rng.uniform(0, 360), 1), round(rng.uniform(*sc), 2)])
for i in range(0, N, 1):                          # ground cover: merged grass patches (each ~1.7 m across)
    for side in (1, -1):
        for k in range(4):
            off = HALF + VERGE + (rng.uniform(0.5, 9) if k < 3 else rng.uniform(9, 30))
            q = P[i] + Lv[i] * side * off + Fw[i] * rng.uniform(-1, 1)
            if road_dist(*q) < HALF + VERGE + 0.4: continue
            add('grass_patch', *q, (0.8, 1.3), 0.0)
for i in range(0, N, 2):                          # dense band along the road
    for side in (1, -1):
        for _ in range(5):
            off = HALF + VERGE + rng.uniform(0.4, 40)
            q = P[i] + Lv[i] * side * off + Fw[i] * rng.uniform(-2, 2)
            if road_dist(*q) < HALF + VERGE + 0.3: continue
            r = rng.random()
            if r < 0.72: add(rng.choice(['grass_patch', 'grass_patch', 'grass_medium_02']), *q, (0.9, 1.4), 0.0)
            elif r < 0.8: add(rng.choice(['fern_02', 'pine_sapling_medium', 'fir_sapling_medium']), *q, (0.7, 1.2))
            elif r < 0.86 and off > 10: add(rng.choice(['boulder_01', 'rock_07', 'rock_09', 'rock_moss_set_01']), *q, (0.3, 0.8), 0.25)
            elif off > 14: add(rng.choice(['fir_tree_01', 'pine_tree_01', 'island_tree_01', 'island_tree_02', 'island_tree_03', 'jacaranda_tree']), *q, (0.8, 1.3), 0.3)
for _ in range(30000):                            # the hills beyond
    x = rng.uniform(x0, x1); y = rng.uniform(y0, y1)
    if road_dist(x, y) < 20: continue
    s_ = slope_at(x, y); r = rng.random()
    if s_ > 0.7 and r < 0.4: add(rng.choice(['rock_face_01', 'rock_face_02', 'mountainside']), x, y, (0.6, 1.4), 1.0)
    elif r < 0.45: add(rng.choice(['pine_tree_01', 'pine_tree_01', 'fir_tree_01', 'pine_tree_01', 'island_tree_01']), x, y, (0.8, 1.4), 0.3)
    elif r < 0.85: add('grass_patch', x, y, (0.9, 1.4), 0.0)
    else: add(rng.choice(['boulder_01', 'rock_moss_set_01', 'dead_tree_trunk_02']), x, y, (0.5, 1.2), 0.3)

data = {'loop': True, 'road': [[round(float(P[i, 0]), 2), round(float(P[i, 1]), 2), round(float(Zr[i]), 2)] for i in range(0, N, 2)],
        'road_half_width': HALF, 'bridges': [], 'instances': inst, 'manifest': manifest, 'length_m': round(LENGTH)}
json.dump(data, open(f'{OUT}/loop.json', 'w'))
print('instances', sum(len(v) for v in inst.values()), {k: len(v) for k, v in inst.items()})
print('LOOP DONE', len(manifest), 'meshes')
