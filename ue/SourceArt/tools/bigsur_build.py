"""Big Sur (California Highway 1 around Bixby Creek Bridge) from real data — run inside Blender.

Inputs: SourceArt/BigSur/dem (AWS Terrarium z15 tiles), SourceArt/BigSur/osm.json (OpenStreetMap).
Outputs (SourceArt/BigSur/out): terrain tiles, road, guard rails, Bixby bridge, as FBX in centimetres (X east, Blender Y north),
and bigsur.json: road centreline (for driving/AI), foliage instances, and the world origin.
Elevation: Mapzen/AWS Terrain Tiles (USGS 3DEP). Map data (c) OpenStreetMap contributors, ODbL.
"""
import bpy, bmesh, json, math, os, random
import numpy as np
from mathutils import Vector

_ART = __import__('os').environ.get('OG_SOURCEART') or __import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(globals().get('__file__') or __import__('sys').argv[0])))   # the SourceArt folder (parent of tools/)
ROOT = (_ART + '/BigSur')
OUT = f'{ROOT}/out'
os.makedirs(OUT, exist_ok=True)
LAT0, LON0 = 36.370, -121.895
KX, KY = 111320.0 * math.cos(math.radians(LAT0)), 110950.0
S, N, W, E = 36.338, 36.402, -121.922, -121.868
GRID = 4.0            # terrain vertex spacing (m)
TILE = 500.0          # terrain tile size (m)
rng = random.Random(1937)

for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
for blk in (bpy.data.meshes, bpy.data.materials, bpy.data.images):
    for b in list(blk): blk.remove(b)

def xy(lat, lon): return ((lon - LON0) * KX, (lat - LAT0) * KY)
def latlon(x, y): return (LAT0 + y / KY, LON0 + x / KX)

# ------------------------------------------------------------------ DEM mosaic (Web Mercator tiles -> local metric grid)
z, tx0, tx1, ty0, ty1 = map(int, open(f'{ROOT}/dem/tiles.txt').read().split())
mos = np.zeros(((ty1 - ty0 + 1) * 256, (tx1 - tx0 + 1) * 256), np.float32)
for tx in range(tx0, tx1 + 1):
    for ty in range(ty0, ty1 + 1):
        im = bpy.data.images.load(f'{ROOT}/dem/{z}_{tx}_{ty}.png'); im.colorspace_settings.name = 'Non-Color'
        px = np.array(im.pixels[:], np.float32).reshape(256, 256, 4)[::-1] * 255.0   # Blender stores bottom-up
        h = px[..., 0] * 256 + px[..., 1] + px[..., 2] / 256 - 32768
        mos[(ty - ty0) * 256:(ty - ty0 + 1) * 256, (tx - tx0) * 256:(tx - tx0 + 1) * 256] = h
        bpy.data.images.remove(im)
n = 2 ** z
def mos_sample(lat, lon):
    fx = ((lon + 180) / 360 * n - tx0) * 256 - 0.5
    fy = ((1 - np.arcsinh(np.tan(np.radians(lat))) / np.pi) / 2 * n - ty0) * 256 - 0.5
    x0 = np.clip(np.floor(fx).astype(int), 0, mos.shape[1] - 2); y0 = np.clip(np.floor(fy).astype(int), 0, mos.shape[0] - 2)
    ax, ay = np.clip(fx - x0, 0, 1), np.clip(fy - y0, 0, 1)
    return (mos[y0, x0] * (1 - ax) * (1 - ay) + mos[y0, x0 + 1] * ax * (1 - ay) + mos[y0 + 1, x0] * (1 - ax) * ay + mos[y0 + 1, x0 + 1] * ax * ay)

gx0, gy0 = xy(S, W); gx1, gy1 = xy(N, E)
NX, NY = int((gx1 - gx0) / GRID) + 1, int((gy1 - gy0) / GRID) + 1
XS = gx0 + np.arange(NX) * GRID; YS = gy0 + np.arange(NY) * GRID
GXm, GYm = np.meshgrid(XS, YS)                         # [NY, NX]
lat_g, lon_g = latlon(GXm, GYm)
H = mos_sample(lat_g, lon_g).astype(np.float32)
H = np.maximum(H, -12.0)                               # sea floor clamp (water plane at 0)
# The elevation tiles read ~0 over open sea: drop the seabed below the water plane with a natural shelf.
H = np.where(H < 1.0, np.minimum(H, -1.5 - 4.5 * np.clip((1.0 - H) / 2.0, 0, 1)), H)
H0 = H.copy()
print('terrain grid', NX, 'x', NY, 'height', float(H.min()), '..', float(H.max()))

def h_at(x, y):
    fx = (x - gx0) / GRID; fy = (y - gy0) / GRID
    i0 = int(np.clip(np.floor(fx), 0, NX - 2)); j0 = int(np.clip(np.floor(fy), 0, NY - 2))
    ax, ay = fx - i0, fy - j0
    return float(H0[j0, i0] * (1 - ax) * (1 - ay) + H0[j0, i0 + 1] * ax * (1 - ay) + H0[j0 + 1, i0] * (1 - ax) * ay + H0[j0 + 1, i0 + 1] * ax * ay)

# ------------------------------------------------------------------ Highway 1: stitch OSM ways into one polyline
osm = json.load(open(f'{ROOT}/osm.json'))['elements']
hw1 = [e for e in osm if e['type'] == 'way' and e.get('tags', {}).get('highway') == 'primary' and 'geometry' in e]
segs = [[xy(p['lat'], p['lon']) for p in e['geometry']] for e in hw1]
bridges = [e for e in hw1 if e['tags'].get('bridge') not in (None, 'no')]
chain = segs.pop(max(range(len(segs)), key=lambda i: len(segs[i])))
while segs:
    best = None
    for i, sg in enumerate(segs):
        for rev in (False, True):
            s2 = sg[::-1] if rev else sg
            for at_end in (True, False):
                d = math.dist(chain[-1], s2[0]) if at_end else math.dist(chain[0], s2[-1])
                if best is None or d < best[0]: best = (d, i, rev, at_end)
    d, i, rev, at_end = best
    sg = segs.pop(i); sg = sg[::-1] if rev else sg
    if d > 60: continue
    chain = chain + sg[1:] if at_end else sg[:-1] + chain
if chain[0][1] > chain[-1][1]: chain.reverse()       # south -> north
# resample every 2 m with Catmull-Rom smoothing of the OSM polyline
def resample(pts, step):
    out = [pts[0]]; acc = 0.0
    for a, b in zip(pts, pts[1:]):
        L = math.dist(a, b)
        while acc + step <= L:
            acc += step; t = acc / L
            out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
        acc -= L
    return out
P = np.array(resample(chain, 2.0))
for _ in range(25):                                   # gentle lateral smoothing: OSM nodes are kinked
    P[1:-1] = 0.5 * P[1:-1] + 0.25 * (P[:-2] + P[2:])
D = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1))])
print('Highway 1 length', round(D[-1]), 'm,', len(P), 'samples')

# bridge spans along the chain (deck stays straight between the abutments)
def project(pt):
    d2 = np.sum((P - np.array(pt)) ** 2, axis=1); i = int(np.argmin(d2)); return i, math.sqrt(d2[i])
spans = []
for e in bridges:
    g = [xy(p['lat'], p['lon']) for p in e['geometry']]
    i0, d0 = project(g[0]); i1, d1 = project(g[-1])
    if d0 < 30 and d1 < 30: spans.append((min(i0, i1), max(i0, i1), e['tags'].get('name', '')))
print('bridges', [(D[a].round(), D[b].round(), n_) for a, b, n_ in spans])

Zt = np.array([h_at(x, y) for x, y in P])            # terrain under the centreline
Zr = Zt.copy()
for a, b, _ in spans:                                 # bridge deck: straight line between the approaches
    Zr[a:b + 1] = np.linspace(Zt[max(0, a - 5)], Zt[min(len(P) - 1, b + 5)], b - a + 1)
inside_bridge = np.zeros(len(P), bool)
for a, b, _ in spans: inside_bridge[a:b + 1] = True
k = np.exp(-0.5 * (np.arange(-40, 41) / 14.0) ** 2); k /= k.sum()   # ~60 m vertical smoothing (real roads are graded)
for _ in range(3):
    Zs = np.convolve(np.pad(Zr, 40, mode='edge'), k, mode='valid')
    Zr = np.where(inside_bridge, Zr, Zs)
Fw = np.gradient(P, axis=0); Fw /= np.linalg.norm(Fw, axis=1)[:, None]
Lv = np.stack([-Fw[:, 1], Fw[:, 0]], 1)               # left of travel (south->north)
LANE, SH, VERGE = 3.6, 1.0, 1.8
HALF = LANE + SH                                      # paved half-width

# ------------------------------------------------------------------ cut & fill the terrain into the road corridor
cell = 8.0
bins = {}
for i, (x, y) in enumerate(P[::2]): bins.setdefault((int(x // cell), int(y // cell)), []).append(i * 2)
# nearest-centreline distance for every terrain cell near the road (vectorised per road sample)
DIST = np.full(H.shape, 1e9, np.float32); NEAR = np.zeros(H.shape, np.int32)
R = int((HALF + VERGE + 20.0) / GRID) + 1
for i in range(len(P)):
    ci = int(round((P[i, 0] - gx0) / GRID)); cj = int(round((P[i, 1] - gy0) / GRID))
    i0, i1 = max(0, ci - R), min(NX, ci + R + 1); j0, j1 = max(0, cj - R), min(NY, cj + R + 1)
    if i0 >= i1 or j0 >= j1: continue
    d = np.sqrt((GXm[j0:j1, i0:i1] - P[i, 0]) ** 2 + (GYm[j0:j1, i0:i1] - P[i, 1]) ** 2)
    sub = DIST[j0:j1, i0:i1]; better = d < sub
    sub[better] = d[better]; NEAR[j0:j1, i0:i1][better] = i
near_bridge = inside_bridge[NEAR]
zr_near = Zr[NEAR]
core = (DIST < HALF + VERGE + 0.5) & ~near_bridge
bank = (DIST >= HALF + VERGE + 0.5) & (DIST < HALF + VERGE + 18.0) & ~near_bridge
t = np.clip((DIST - HALF - VERGE - 0.5) / 17.5, 0, 1); t = t * t * (3 - 2 * t)
H = np.where(core, zr_near - 0.25, H)
H = np.where(bank, (zr_near - 0.25) * (1 - t) + H * t, H)
road_mask = core
print('corridor cut done')

# micro relief on steep ground (rock), smooth on gentle slopes
gy_, gx_ = np.gradient(H, GRID)
slope = np.sqrt(gx_ ** 2 + gy_ ** 2)
def vnoise(xs, ys, f, seed):
    r = np.random.default_rng(seed); g = r.random((64, 64))
    u = (xs * f) % 64; v = (ys * f) % 64
    i0 = np.floor(u).astype(int); j0 = np.floor(v).astype(int); fu = u - i0; fv = v - j0
    fu = fu * fu * (3 - 2 * fu); fv = fv * fv * (3 - 2 * fv)
    i1 = (i0 + 1) % 64; j1 = (j0 + 1) % 64
    return (g[j0, i0] * (1 - fu) + g[j0, i1] * fu) * (1 - fv) + (g[j1, i0] * (1 - fu) + g[j1, i1] * fu) * fv
detail = (vnoise(GXm, GYm, 0.08, 1) - 0.5) * 2.2 + (vnoise(GXm, GYm, 0.25, 2) - 0.5) * 0.8
H = H + np.where(road_mask, 0, detail * np.clip(slope - 0.25, 0, 1.2))

# ------------------------------------------------------------------ meshes
CM = 100.0
def export(ob, name):
    bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
    bpy.ops.export_scene.fbx(filepath=f'{OUT}/{name}.fbx', use_selection=True, apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                             axis_forward='X', axis_up='Z', mesh_smooth_type='FACE', colors_type='LINEAR', bake_space_transform=True)
def mesh_from(name, verts, faces, uvs=None, mat='M_X'):
    me = bpy.data.meshes.new(name); me.from_pydata(verts, [], faces); me.update()
    if uvs is not None:
        uv = me.uv_layers.new(name='UVMap')
        uv.data.foreach_set('uv', [c for f in me.polygons for li in f.loop_indices for c in uvs[me.loops[li].vertex_index]])
    for p in me.polygons: p.use_smooth = True
    me.materials.append(bpy.data.materials.get(mat) or bpy.data.materials.new(mat))
    ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob)
    return ob

manifest = []
step = int(TILE / GRID)
for tj in range(0, NY - 1, step):
    for ti in range(0, NX - 1, step):
        j1, i1 = min(tj + step, NY - 1), min(ti + step, NX - 1)
        sub = H[tj:j1 + 1, ti:i1 + 1]
        if sub.max() < -2: continue                     # open sea: the water plane covers it
        ny_, nx_ = sub.shape
        vx = XS[ti:i1 + 1]; vy = YS[tj:j1 + 1]
        verts = [(vx[a] * CM, vy[b] * CM, float(sub[b, a]) * CM) for b in range(ny_) for a in range(nx_)]
        uvs = [(vx[a] / 10.0, vy[b] / 10.0) for b in range(ny_) for a in range(nx_)]   # 1 UV = 10 m
        faces = [(b * nx_ + a, b * nx_ + a + 1, (b + 1) * nx_ + a + 1, (b + 1) * nx_ + a) for b in range(ny_ - 1) for a in range(nx_ - 1)]
        name = f'SM_BigSur_Terrain_{ti // step}_{tj // step}'
        ob = mesh_from(name, verts, faces, uvs, 'M_BigSurTerrain')
        export(ob, name); manifest.append({'name': name, 'kind': 'terrain'})
        bpy.data.objects.remove(ob, do_unlink=True)
print('terrain tiles', len(manifest))

# road surface: centre double-yellow, white edges, shoulders; UV u = metres along, v = metres from the left edge
def strip(name, offs_l, offs_r, dz_l, dz_r, mat, v0, v1, every=1):
    verts, uvs, faces = [], [], []
    idx = list(range(0, len(P), every))
    for i in idx:
        for off, dz, v in ((offs_l, dz_l, v0), (offs_r, dz_r, v1)):
            p = P[i] + Lv[i] * off
            verts.append((p[0] * CM, p[1] * CM, (Zr[i] + dz) * CM)); uvs.append((D[i], v))
    for k_ in range(len(idx) - 1):
        a = 2 * k_
        faces.append((a, a + 2, a + 3, a + 1))
    ob = mesh_from(name, verts, faces, uvs, mat); export(ob, name); manifest.append({'name': name, 'kind': mat})
    bpy.data.objects.remove(ob, do_unlink=True)
strip('SM_BigSur_Road', HALF, -HALF, 0.0, 0.0, 'M_BigSurRoad', 0.0, 2 * HALF)
strip('SM_BigSur_VergeL', HALF + VERGE, HALF, -0.08, 0.0, 'M_BigSurVerge', 0.0, VERGE)
strip('SM_BigSur_VergeR', -HALF, -HALF - VERGE, 0.0, -0.08, 'M_BigSurVerge', 0.0, VERGE)

# guard rail (W-beam on posts) on whichever side drops away, and both sides on bridges
rail_verts, rail_faces, rail_uvs = [], [], []
def box(c, sx, sy, sz, yaw):
    base = len(rail_verts)
    cy, sy_ = math.cos(yaw), math.sin(yaw)
    for dx, dy, dz in [(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0), (-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)]:
        lx, ly = dx * sx / 2, dy * sy / 2
        rail_verts.append(((c[0] + lx * cy - ly * sy_) * CM, (c[1] + lx * sy_ + ly * cy) * CM, (c[2] + dz * sz) * CM)); rail_uvs.append((dx, dz))
    for f in [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]:
        rail_faces.append(tuple(base + q for q in f))
rails = 0
for side in (1, -1):
    run_start = None
    for i in range(0, len(P), 2):
        q = P[i] + Lv[i] * side * (HALF + VERGE + 6)
        drop = Zr[i] - h_at(*q)
        need = inside_bridge[i] or drop > 3.0
        if need:
            p = P[i] + Lv[i] * side * (HALF + 0.6)
            yaw = math.atan2(Fw[i, 1], Fw[i, 0])
            box((p[0], p[1], Zr[i] + 0.45), 2.05, 0.04, 0.32, yaw)        # rail beam segment (2 m)
            if i % 4 == 0: box((p[0] - Lv[i, 0] * side * 0.1, p[1] - Lv[i, 1] * side * 0.1, Zr[i] - 0.6), 0.15, 0.15, 1.35, yaw)  # post
            rails += 1
ob = mesh_from('SM_BigSur_Rail', rail_verts, rail_faces, rail_uvs, 'M_BigSurRail'); export(ob, 'SM_BigSur_Rail')
manifest.append({'name': 'SM_BigSur_Rail', 'kind': 'M_BigSurRail'}); bpy.data.objects.remove(ob, do_unlink=True)

# Bixby Creek Bridge: open-spandrel concrete arch under the straight deck
for a, b, name_ in spans:
    if 'Bixby' not in name_: continue
    bv, bf, bu = [], [], []
    def bbox(c, sx, sy, sz, yaw):
        base = len(bv); cy, sy_ = math.cos(yaw), math.sin(yaw)
        for dx, dy, dz in [(-1, -1, -1), (1, -1, -1), (1, 1, -1), (-1, 1, -1), (-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)]:
            lx, ly = dx * sx / 2, dy * sy / 2
            bv.append(((c[0] + lx * cy - ly * sy_) * CM, (c[1] + lx * sy_ + ly * cy) * CM, (c[2] + dz * sz / 2) * CM)); bu.append((dx * sx / 4, dz * sz / 4))
        for f in [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]: bf.append(tuple(base + q for q in f))
    mid = (a + b) // 2
    span_len = D[b] - D[a]
    yaw = math.atan2(P[b, 1] - P[a, 1], P[b, 0] - P[a, 0])
    creek = min(h_at(*P[i]) for i in range(a, b + 1))
    deck = Zr[mid]
    # deck slab + parapets
    for i in range(a, b, 2):
        c = (P[i] + P[i + 2]) / 2
        bbox((c[0], c[1], Zr[i] - 0.6), 2.1, 2 * HALF + 1.2, 1.0, yaw)
        for side in (1, -1):
            q = c + Lv[i] * side * (HALF + 0.45)
            bbox((q[0], q[1], Zr[i] + 0.45), 2.1, 0.35, 0.9, yaw)
    # arch rib (two ribs) spanning ~60 % of the bridge, springing near the creek
    arch_half = span_len * 0.3
    crown = deck - 3.0; spring = creek + 6.0
    for side in (1, -1):
        prev = None
        for k_ in range(0, 41):
            t = -1 + 2 * k_ / 40
            s_ = D[mid] + t * arch_half
            i = int(np.clip(np.searchsorted(D, s_), 0, len(P) - 1))
            zc = spring + (crown - spring) * (1 - t * t)
            c = P[i] + Lv[i] * side * (HALF - 1.0)
            if prev is not None:
                mid_c = (c + prev[0]) / 2; dz = zc - prev[1]
                L_ = math.dist(c, prev[0])
                bbox((mid_c[0], mid_c[1], (zc + prev[1]) / 2), max(L_, 0.5) + 0.4, 1.6, abs(dz) + 2.2, yaw)
            prev = (c, zc)
            # spandrel columns down to the arch, every ~6 m, plus tall piers outside the arch
        for k_ in range(-12, 13):
            s_ = D[mid] + k_ * span_len / 26
            i = int(np.clip(np.searchsorted(D, s_), 0, len(P) - 1))
            t = (s_ - D[mid]) / arch_half
            base_z = spring + (crown - spring) * (1 - t * t) if abs(t) <= 1 else h_at(*P[i])
            c = P[i] + Lv[i] * side * (HALF - 1.0)
            hgt = Zr[i] - 1.1 - base_z
            if hgt > 0.5: bbox((c[0], c[1], base_z + hgt / 2), 1.4, 1.4, hgt, yaw)
    ob = mesh_from('SM_BigSur_Bixby', bv, bf, bu, 'M_BigSurConcrete'); export(ob, 'SM_BigSur_Bixby')
    manifest.append({'name': 'SM_BigSur_Bixby', 'kind': 'M_BigSurConcrete'}); bpy.data.objects.remove(ob, do_unlink=True)
    print('Bixby: span', round(span_len), 'm, deck', round(deck), 'm, creek', round(creek), 'm')

# ------------------------------------------------------------------ foliage instances from landuse, slope, height, road distance
def poly_of(e): return [xy(p['lat'], p['lon']) for p in e.get('geometry', [])]
landuse = []
for e in osm:
    t = e.get('tags', {})
    kind = t.get('natural') or t.get('landuse')
    if kind in ('wood', 'forest', 'scrub', 'heath', 'grassland', 'meadow', 'bare_rock', 'sand', 'beach') and len(e.get('geometry', [])) > 3:
        pg = poly_of(e); xs_ = [p[0] for p in pg]; ys_ = [p[1] for p in pg]
        landuse.append((kind, min(xs_), min(ys_), max(xs_), max(ys_), pg))
def cover(x, y):
    for kind, a, b, c, d, pg in landuse:
        if not (a <= x <= c and b <= y <= d): continue
        ins = False; jj = len(pg) - 1
        for ii in range(len(pg)):
            (xi, yi), (xj, yj) = pg[ii], pg[jj]
            if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi + 1e-12) + xi: ins = not ins
            jj = ii
        if ins: return kind
    return 'scrub'
def road_dist(x, y):
    bx, by = int(x // cell), int(y // cell); best = 1e9
    for a in range(bx - 6, bx + 7):
        for b in range(by - 6, by + 7):
            for idx in bins.get((a, b), ()):
                best = min(best, (P[idx, 0] - x) ** 2 + (P[idx, 1] - y) ** 2)
    return math.sqrt(best)
def h_final(x, y):
    fx = (x - gx0) / GRID; fy = (y - gy0) / GRID
    i0 = int(np.clip(np.floor(fx), 0, NX - 2)); j0 = int(np.clip(np.floor(fy), 0, NY - 2)); ax, ay = fx - i0, fy - j0
    return float(H[j0, i0] * (1 - ax) * (1 - ay) + H[j0, i0 + 1] * ax * (1 - ay) + H[j0 + 1, i0] * (1 - ax) * ay + H[j0 + 1, i0 + 1] * ax * ay)
def slope_at(x, y):
    e_ = 2.0
    return math.hypot(h_final(x + e_, y) - h_final(x - e_, y), h_final(x, y + e_) - h_final(x, y - e_)) / (2 * e_)
inst = {}
def add(kind, x, y, scale_rng=(0.8, 1.25), sink=0.05):
    zz = h_final(x, y)
    if zz < 0.6: return
    inst.setdefault(kind, []).append([round(x, 2), round(y, 2), round(zz - sink, 2), round(rng.uniform(0, 360), 1), round(rng.uniform(*scale_rng), 2)])
# dense along the road (what you see), sparse further out
for i in range(0, len(P), 3):
    for side in (1, -1):
        for _ in range(4):
            off = HALF + VERGE + rng.uniform(0.3, 45) ** 1.0
            q = P[i] + Lv[i] * side * off + Fw[i] * rng.uniform(-3, 3)
            if inside_bridge[i]: continue
            s_ = slope_at(*q)
            cv = cover(*q)
            r = rng.random()
            if s_ > 1.1 or cv == 'bare_rock':
                if r < 0.25: add(rng.choice(['rock_face_01', 'rock_face_02', 'mountainside']), *q, (0.5, 1.4), 1.0)
            elif cv in ('wood', 'forest') and off > 9:
                add(rng.choice(['fir_tree_01', 'pine_tree_01', 'island_tree_01', 'island_tree_02']), *q, (0.8, 1.3), 0.3)
            elif r < 0.75:
                add(rng.choice(['grass_medium_01', 'grass_medium_01', 'grass_medium_02', 'grass_bermuda_01']), *q, (0.8, 1.5), 0.02)
            elif r < 0.85:
                add(rng.choice(['fern_02', 'pine_sapling_medium', 'fir_sapling_medium']), *q, (0.7, 1.2), 0.05)
            elif r < 0.93:
                add(rng.choice(['boulder_01', 'rock_07', 'rock_09', 'rock_moss_set_01']), *q, (0.4, 1.0), 0.3)
            elif off > 12:
                add(rng.choice(['island_tree_03', 'jacaranda_tree', 'fir_tree_01']), *q, (0.7, 1.1), 0.3)
for _ in range(40000):                                  # the wider landscape
    x = rng.uniform(gx0, gx1); y = rng.uniform(gy0, gy1)
    zz = h_final(x, y)
    if zz < 1.0: continue
    cv = cover(x, y); s_ = slope_at(x, y)
    if s_ > 1.0 or cv == 'bare_rock': add(rng.choice(['rock_face_01', 'mountainside', 'coastal_cliff_01', 'coastal_cliff_02']), x, y, (0.8, 2.0), 2.0)
    elif cv in ('wood', 'forest'): add(rng.choice(['fir_tree_01', 'pine_tree_01', 'island_tree_01', 'fir_tree_01']), x, y, (0.8, 1.4), 0.3)
    elif cv in ('sand', 'beach'): add(rng.choice(['coast_rocks_01', 'coast_rocks_02']), x, y, (0.5, 1.5), 0.4)
    elif rng.random() < 0.5: add(rng.choice(['grass_medium_02', 'grass_bermuda_01']), x, y, (1.0, 2.0), 0.02)
    elif rng.random() < 0.2: add(rng.choice(['island_tree_02', 'island_tree_03']), x, y, (0.7, 1.1), 0.3)
# coastline rocks where land meets sea
for _ in range(6000):
    x = rng.uniform(gx0, gx1); y = rng.uniform(gy0, gy1)
    zz = h_final(x, y)
    if -1.0 < zz < 4.0: add(rng.choice(['coast_rocks_01', 'coast_rocks_02', 'coastal_cliff_04']), x, y, (0.8, 2.5), 0.8)

data = {'origin': [LAT0, LON0],
        'road': [[round(float(P[i, 0]), 2), round(float(P[i, 1]), 2), round(float(Zr[i]), 2)] for i in range(0, len(P), 2)],
        'road_half_width': HALF, 'bridges': [[float(D[a]), float(D[b]), n_] for a, b, n_ in spans],
        'instances': inst, 'manifest': manifest}
json.dump(data, open(f'{OUT}/bigsur.json', 'w'))
print('instances', {k: len(v) for k, v in inst.items()})
print('BIGSUR DONE', len(manifest), 'meshes')
