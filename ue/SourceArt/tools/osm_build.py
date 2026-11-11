"""Build real-Mumbai game geometry from OpenStreetMap data (run inside Blender).

    OSM_AREA = 'worli'          # name of raw/<area>.json (buildings, coastline, water) to build
    BBOX = (s, w, n, e)         # degrees: what to build from roads.json / the area file
    exec(open('<repo>/ue/SourceArt/tools/osm_build.py').read())

Writes ue/SourceArt/OSM/<area>/: SM_<area>_<kind>_<tile>.fbx (centimetres, X east, Blender Y north -> UE -Y)
and <area>_roads.json (road centrelines with heights, lanes, direction, names) for the game.
Map data (c) OpenStreetMap contributors, ODbL.
"""
import bpy, bmesh, json, math, os, random
from mathutils import Vector

_ART = __import__('os').environ.get('OG_SOURCEART') or __import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(globals().get('__file__') or __import__('sys').argv[0])))   # the SourceArt folder (parent of tools/)
ROOT = (_ART + '/OSM')
AREA = globals()['OSM_AREA']
S, W, N, E = globals()['BBOX']
OUT = f'{ROOT}/{AREA}'
os.makedirs(OUT, exist_ok=True)
LAT0, LON0 = 19.04, 72.885                       # fixed world origin for every area so tiles line up
KX, KY = 111320.0 * math.cos(math.radians(LAT0)), 110574.0
CM = 100.0
TILE = globals().get('TILE_M', 1000.0)           # metres
CELL = globals().get('CELL_M', 20.0)             # land/sea grid
ROADS_FILE = globals().get('ROADS_FILE', f'{ROOT}/raw/roads.json')
AREA_FILES = globals().get('AREA_FILES', [f'{ROOT}/raw/{AREA}.json'])
rng = random.Random(1907)


def xy(lat, lon):
    return ((lon - LON0) * KX, (lat - LAT0) * KY)


def inside(lat, lon, pad=0.0):
    return S - pad <= lat <= N + pad and W - pad <= lon <= E + pad


for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
for blk in (bpy.data.meshes, bpy.data.materials):
    for b in list(blk): blk.remove(b)


def mat(name):
    return bpy.data.materials.get(name) or bpy.data.materials.new(name)


# ======================================================================= roads
CLASS_Z = {'motorway': 0.06, 'trunk': 0.05, 'primary': 0.04, 'motorway_link': 0.03, 'trunk_link': 0.03, 'primary_link': 0.02}
roads_raw = json.load(open(ROADS_FILE))['elements']
ways = []
for e in roads_raw:
    if e['type'] != 'way' or 'geometry' not in e: continue
    g = e['geometry']
    if not any(inside(p['lat'], p['lon'], 0.004) for p in g): continue
    t = e['tags']
    hw = t.get('highway', '')
    oneway = t.get('oneway') in ('yes', '1', 'true') or hw in ('motorway', 'motorway_link') or t.get('junction') == 'roundabout'
    try: lanes = int(str(t.get('lanes', '')).split(';')[0])
    except ValueError: lanes = 0
    if lanes <= 0:
        lanes = {'motorway': 3, 'trunk': 3, 'primary': 2}.get(hw, 1) * (1 if oneway else 2)
    lanes = max(1, min(lanes, 6 if oneway else 8))
    name = t.get('name', '')
    bridge = t.get('bridge') not in (None, 'no')
    tunnel = t.get('tunnel') not in (None, 'no')
    try: layer = int(t.get('layer', '1' if bridge else '-1' if tunnel else '0'))
    except ValueError: layer = 1 if bridge else 0
    ways.append({'id': e['id'], 'nodes': e['nodes'], 'pts': [xy(p['lat'], p['lon']) for p in g], 'hw': hw, 'oneway': oneway,
                 'lanes': lanes, 'name': name, 'bridge': bridge, 'tunnel': tunnel, 'layer': layer,
                 'sealink': 'Sea Link' in name or 'Bandra-Worli' in name})

# Target deck heights (m). Flyovers ~7 m per layer, the Sea Link ~20 m over the sea; ground roads 0.4 m.
for w in ways:
    w['target'] = 0.4 if not w['bridge'] else (20.0 if w['sealink'] else 7.5 * max(1, w['layer']))
node_ways = {}
for i, w in enumerate(ways):
    for n in (w['nodes'][0], w['nodes'][-1]): node_ways.setdefault(n, []).append(i)

GRADE = 0.06
def heights(w):
    """Per-vertex z: hold the target height, ramp at 6 % toward an end that meets a lower road."""
    pts = w['pts']
    d = [0.0]
    for a, b in zip(pts, pts[1:]): d.append(d[-1] + math.dist(a, b))
    L = d[-1]
    def end_z(node):
        others = [ways[j]['target'] for j in node_ways.get(node, []) if ways[j] is not w]
        return min(others) if others else w['target']
    z0, z1 = end_z(w['nodes'][0]), end_z(w['nodes'][-1])
    out = []
    for s in d:
        z = w['target']
        if z0 < z: z = min(z, z0 + GRADE * s)
        if z1 < z: z = min(z, z1 + GRADE * (L - s))
        out.append(z)
    return out, d

for w in ways:
    w['z'], w['d'] = heights(w)


def offset_polyline(pts, off):
    """Left-offset (positive = left of travel) with mitred joints."""
    out = []
    n = len(pts)
    for i in range(n):
        p = Vector((*pts[i], 0))
        dirs = []
        if i > 0: dirs.append((Vector((*pts[i], 0)) - Vector((*pts[i - 1], 0))).normalized())
        if i < n - 1: dirs.append((Vector((*pts[i + 1], 0)) - Vector((*pts[i], 0))).normalized())
        t = sum(dirs, Vector()).normalized() if len(dirs) > 1 else dirs[0]
        left = Vector((-t.y, t.x, 0))
        scale = 1.0
        if len(dirs) > 1:
            cosang = max(0.35, dirs[0].dot(t))
            scale = 1.0 / cosang
        out.append(p + left * off * scale)
    return out


tiles = {}
def tile_of(x, y): return (math.floor(x / TILE), math.floor(y / TILE))
def tile_bm(kind, key):
    k = (kind, key)
    if k not in tiles:
        bm = bmesh.new()
        tiles[k] = (bm, bm.loops.layers.uv.new('UVMap'), bm.loops.layers.uv.new('Lanes'), bm.loops.layers.color.new('Col'))
    return tiles[k]


def quad(kind, key, vs, uvs, uv2=(0, 0), col=(1, 1, 1, 1), mi=0):
    bm, uv, uvl, cl = tile_bm(kind, key)
    vv = [bm.verts.new(v) for v in vs]
    try: f = bm.faces.new(vv)
    except ValueError: return
    f.material_index = mi
    for loop, t in zip(f.loops, uvs):
        loop[uv].uv = t; loop[uvl].uv = uv2; loop[cl] = col


def strip(kind, key, A, B, za, zb, ua, ub, v0, v1, uv2=(0, 0), mi=0):
    """Ribbon between polyline A (v=v0) and B (v=v1), one quad per segment, heights per vertex."""
    for i in range(len(A) - 1):
        vs = [Vector((A[i].x, A[i].y, za[i])), Vector((B[i].x, B[i].y, zb[i])), Vector((B[i + 1].x, B[i + 1].y, zb[i + 1])), Vector((A[i + 1].x, A[i + 1].y, za[i + 1]))]
        quad(kind, key, vs, [(ua[i], v0), (ub[i], v1), (ub[i + 1], v1), (ua[i + 1], v0)], uv2, mi=mi)


SHOULDER = 0.75
road_json = []
lamps = []          # [x, y, z, yaw_deg] street-light poles (metres), placed along highways and main roads
trees = []          # [x, y, z, kind (0 palm, 1 rain tree), yaw, scale] along ground-level roads
COASTAL = ('Marine Drive', 'Netaji Subhash', 'Coastal', 'Sea Face', 'Carter', 'Juhu', 'Bandstand', 'Worli')
for w in ways:
    if len(w['pts']) < 2: continue
    pts, z, d = w['pts'], w['z'], w['d']
    width = w['lanes'] * 3.5 + 2 * SHOULDER
    left = offset_polyline(pts, width / 2)
    right = offset_polyline(pts, -width / 2)
    cx, cy = pts[len(pts) // 2]
    key = tile_of(cx, cy)
    lift = CLASS_Z.get(w['hw'], 0.0)
    zr = [h + lift for h in z]
    # Surface: V = lateral metres from the left edge, UV2 = (lanes, oneway) so the material paints the right markings.
    strip('road', key, left, right, zr, zr, d, d, 0.0, width, (w['lanes'], 1.0 if w['oneway'] else 0.0))
    elevated = any(h > 2.0 for h in z)
    if elevated or w['hw'].startswith('motorway') or w['sealink']:
        for side, edge, sgn in (('L', left, 1), ('R', right, -1)):
            outer = offset_polyline(pts, sgn * (width / 2 + 0.35))
            top = [h + 0.9 for h in zr]
            # parapet: inner face, top, outer face
            strip('barrier', key, edge, edge, zr, top, d, d, 0, 0.9) if sgn > 0 else strip('barrier', key, edge, edge, top, zr, d, d, 0.9, 0)
            strip('barrier', key, edge, outer, top, top, d, d, 0, 0.35) if sgn > 0 else strip('barrier', key, outer, edge, top, top, d, d, 0, 0.35)
            if elevated:
                bottom = [max(0.0, h - 1.6) for h in zr]
                strip('deck', key, outer, outer, top, bottom, d, d, 0, 2.5) if sgn > 0 else strip('deck', key, outer, outer, bottom, top, d, d, 0, 2.5)
        if elevated:
            under = [max(0.0, h - 1.6) for h in zr]
            strip('deck', key, offset_polyline(pts, -(width / 2 + 0.35)), offset_polyline(pts, width / 2 + 0.35), under, under, d, d, 0, width)
            # Piers every ~30 m (a 2.2 m square column) where the deck is high enough to need one.
            s_next = 15.0
            for i in range(len(pts) - 1):
                seg = d[i + 1] - d[i]
                while s_next <= d[i + 1] and seg > 0:
                    t = (s_next - d[i]) / seg
                    px, py = pts[i][0] + (pts[i + 1][0] - pts[i][0]) * t, pts[i][1] + (pts[i + 1][1] - pts[i][1]) * t
                    h = z[i] + (z[i + 1] - z[i]) * t - 1.6
                    if h > 2.5:
                        r = 1.1 if not w['sealink'] else 1.6
                        for (ax, ay), (bx, by) in zip(((-r, -r), (r, -r), (r, r), (-r, r)), ((r, -r), (r, r), (-r, r), (-r, -r))):
                            quad('deck', key, [Vector((px + ax, py + ay, -1)), Vector((px + bx, py + by, -1)), Vector((px + bx, py + by, h)), Vector((px + ax, py + ay, h))],
                                 [(0, 0), (2 * r, 0), (2 * r, h + 1), (0, h + 1)])
                    s_next += 30.0
    if w['hw'] in ('motorway', 'trunk', 'primary', 'motorway_link', 'trunk_link') and not w['tunnel'] and d[-1] > 30:
        # Poles every 38 m: on the median side of a divided carriageway (right edge when driving on the left),
        # alternating sides on two-way roads.
        s_next, k = 19.0, 0
        for i in range(len(pts) - 1):
            seg = d[i + 1] - d[i]
            while s_next <= d[i + 1] and seg > 0:
                t_ = (s_next - d[i]) / seg
                px, py = pts[i][0] + (pts[i + 1][0] - pts[i][0]) * t_, pts[i][1] + (pts[i + 1][1] - pts[i][1]) * t_
                tx, ty = (pts[i + 1][0] - pts[i][0]) / seg, (pts[i + 1][1] - pts[i][1]) / seg
                side = -1 if w['oneway'] else (1 if k % 2 else -1)
                off = side * (width / 2 + 0.3)
                pz = z[i] + (z[i + 1] - z[i]) * t_ + lift
                lamps.append([round(px - ty * off, 2), round(py + tx * off, 2), round(pz, 2), round(math.degrees(math.atan2(ty, tx)), 1)])
                s_next += 38.0; k += 1
    if max(z) < 2.0 and not w['tunnel'] and d[-1] > 40:
        coastal = any(c in w['name'] for c in COASTAL)
        s_next = rng.uniform(5, 20)
        for i in range(len(pts) - 1):
            seg = d[i + 1] - d[i]
            while s_next <= d[i + 1] and seg > 0:
                if rng.random() < 0.7:
                    t_ = (s_next - d[i]) / seg
                    px, py = pts[i][0] + (pts[i + 1][0] - pts[i][0]) * t_, pts[i][1] + (pts[i + 1][1] - pts[i][1]) * t_
                    tx, ty = (pts[i + 1][0] - pts[i][0]) / seg, (pts[i + 1][1] - pts[i][1]) / seg
                    off = rng.choice((-1, 1)) * (width / 2 + rng.uniform(2.5, 5.0))
                    kind = 0 if coastal or rng.random() < 0.15 else 1
                    trees.append([round(px - ty * off, 2), round(py + tx * off, 2), 0.15, kind, round(rng.uniform(0, 360)), round(rng.uniform(0.75, 1.2), 2)])
                s_next += rng.uniform(14, 26) if coastal else rng.uniform(20, 40)
    road_json.append({'id': w['id'], 'name': w['name'], 'hw': w['hw'], 'lanes': w['lanes'], 'oneway': w['oneway'],
                      'bridge': w['bridge'], 'tunnel': w['tunnel'], 'sealink': w['sealink'], 'width': width,
                      'nodes': [w['nodes'][0], w['nodes'][-1]],
                      'pts': [[round(p[0], 2), round(p[1], 2), round(h + lift, 2)] for p, h in zip(pts, z)]})

# Sea Link: cable-stayed towers stand in the gap between the two carriageways (main Bandra-channel tower, smaller Worli tower).
sl = [w for w in ways if w['sealink'] and w['bridge'] and len(w['pts']) > 3]
def nearest_on(w, p):
    best = (1e18, None)
    for a, b in zip(w['pts'], w['pts'][1:]):
        a, b = Vector((*a, 0)), Vector((*b, 0)); ab = b - a
        t = max(0.0, min(1.0, (p - a).dot(ab) / max(ab.length_squared, 1e-6)))
        q = a + ab * t
        if (q - p).length < best[0]: best = ((q - p).length, q)
    return best
if len(sl) >= 2:
    sl.sort(key=lambda w: -w['d'][-1])
    A = sl[0]
    B = min(sl[1:], key=lambda w: nearest_on(w, Vector((*A['pts'][len(A['pts']) // 2], 0)))[0])
    for frac, height in ((0.2, 128.0), (0.82, 55.0)):
        s = A['d'][-1] * frac
        i = max(0, next(k for k, v in enumerate(A['d']) if v >= s) - 1)
        p0, p1 = Vector((*A['pts'][i], 0)), Vector((*A['pts'][i + 1], 0))
        ca = p0 + (p1 - p0) * ((s - A['d'][i]) / max(1e-3, A['d'][i + 1] - A['d'][i]))
        gap, cb = nearest_on(B, ca)
        mid = (ca + cb) / 2
        t = (p1 - p0).normalized(); left = Vector((-t.y, t.x, 0))
        key = tile_of(mid.x, mid.y)
        deck_z = 20.0
        corners = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
        def column(a, b, hx, hy):
            ax, ay = t * hx, left * hy
            for (u0, v0), (u1, v1) in zip(corners, corners[1:] + corners[:1]):
                quad('pylon', key, [a + ax * u0 + ay * v0, a + ax * u1 + ay * v1, b + ax * u1 + ay * v1, b + ax * u0 + ay * v0],
                     [(0, 0), (4, 0), (4, (b - a).length), (0, (b - a).length)])
        half_gap = max(2.5, gap / 2 - 1.5)            # legs stay inside the gap between the carriageways
        knee = mid + Vector((0, 0, deck_z + 22.0))
        for side in (-1, 1):
            foot = mid + (cb - ca).normalized() * side * half_gap
            column(foot - Vector((0, 0, 1)), knee, 2.0, 1.2)
        column(knee, mid + Vector((0, 0, height)), 2.2, 2.2)
        for k in range(1, 17):
            for dirn in (-1, 1):
                for anchor_base in (ca, cb):
                    anchor = anchor_base + t * dirn * (k * 12.0) + Vector((0, 0, deck_z + 1.0))
                    topc = mid + Vector((0, 0, height * (0.55 + 0.026 * k)))
                    v = anchor - topc; n = v.cross(Vector((0, 0, 1))).normalized() * 0.15
                    quad('cable', key, [topc - n, topc + n, anchor + n, anchor - n], [(0, 0), (1, 0), (1, 1), (0, 1)])
                    quad('cable', key, [topc + n, topc - n, anchor - n, anchor + n], [(0, 0), (1, 0), (1, 1), (0, 1)])
    print('sea link gap at towers ~', round(gap, 1), 'm')

# Trees must not stand on a carriageway: drop any within 4 m of a road centreline sample.
_rg = {}
for r in road_json:
    for (x1, y1, _), (x2, y2, _) in zip(r['pts'], r['pts'][1:]):
        n = max(1, int(math.dist((x1, y1), (x2, y2)) / 4))
        for k in range(n + 1):
            x, y = x1 + (x2 - x1) * k / n, y1 + (y2 - y1) * k / n
            _rg.setdefault((int(x // 10), int(y // 10)), []).append((x, y, r['width']))
def clear(x, y):
    for i in range(int(x // 10) - 2, int(x // 10) + 3):
        for j in range(int(y // 10) - 2, int(y // 10) + 3):
            for px, py, wd in _rg.get((i, j), ()):
                if (px - x) ** 2 + (py - y) ** 2 < (wd / 2 + 1.5) ** 2: return False
    return True
trees = [t for t in trees if clear(t[0], t[1])]
json.dump({'origin': [LAT0, LON0], 'roads': road_json, 'lamps': lamps, 'trees': trees}, open(f'{OUT}/{AREA}_roads.json', 'w'))
print(len(lamps), 'street lights,', len(trees), 'trees')

# ======================================================================= buildings
area, _seen = [], set()
for f in AREA_FILES:
    for e in json.load(open(f))['elements']:
        if (e['type'], e['id']) in _seen: continue   # slices overlap at their borders
        _seen.add((e['type'], e['id'])); area.append(e)
def b_height(t):
    for k in ('height', 'building:height'):
        try: return float(str(t[k]).replace('m', '').split(';')[0])
        except (KeyError, ValueError): pass
    try: return float(str(t['building:levels']).split(';')[0]) * 3.2 + 2.0
    except (KeyError, ValueError): pass
    kind = t.get('building', 'yes')
    if kind in ('house', 'hut', 'shed', 'garage', 'roof'): return rng.uniform(3, 7)
    if kind in ('apartments', 'residential'): return rng.uniform(14, 45)
    if kind in ('commercial', 'office', 'retail'): return rng.uniform(10, 40)
    return rng.choice([rng.uniform(6, 14)] * 3 + [rng.uniform(14, 32)])

def rings(e):
    if e['type'] == 'way' and 'geometry' in e: return [e['geometry']]
    if e['type'] == 'relation':
        return [m['geometry'] for m in e.get('members', []) if m.get('role') == 'outer' and 'geometry' in m]
    return []

road_pts = [(p[0], p[1]) for r in road_json for p in r['pts']]
grid = {}
for x, y in road_pts: grid.setdefault((int(x // 25), int(y // 25)), []).append((x, y))
def near_road(x, y, r):
    gx, gy = int(x // 25), int(y // 25)
    for i in range(gx - 1, gx + 2):
        for j in range(gy - 1, gy + 2):
            for px, py in grid.get((i, j), ()):
                if (px - x) ** 2 + (py - y) ** 2 < r * r: return True
    return False

# Corridor: what you can see from the road. 100 m cells within 500 m of motorways/trunks or 220 m of primary roads.
corridor = set()
for r in road_json:
    rad = 500.0 if r['hw'].startswith(('motorway', 'trunk')) else 220.0
    k = int(rad // 100) + 1
    for (x1, y1, _), (x2, y2, _) in zip(r['pts'], r['pts'][1:]):
        n = max(1, int(math.dist((x1, y1), (x2, y2)) / 50))
        for q in range(n + 1):
            cx_, cy_ = int((x1 + (x2 - x1) * q / n) // 100), int((y1 + (y2 - y1) * q / n) // 100)
            for i in range(cx_ - k, cx_ + k + 1):
                for j in range(cy_ - k, cy_ + k + 1):
                    if (i - cx_) ** 2 + (j - cy_) ** 2 <= k * k: corridor.add((i, j))
nb = 0
for e in area:
    t = e.get('tags', {})
    if 'building' not in t: continue
    h = b_height(t)
    g0 = e.get('geometry') or ([m['geometry'][0] for m in e.get('members', []) if 'geometry' in m] or [None])[0]
    if g0 is None: continue
    if isinstance(g0, list): g0 = g0[0]
    bx, by = xy(g0['lat'], g0['lon'])
    if h < 38.0 and (int(bx // 100), int(by // 100)) not in corridor: continue
    seed = rng.random()
    for ring in rings(e):
        if len(ring) < 4: continue
        if not any(inside(p['lat'], p['lon']) for p in ring): continue
        pts = [xy(p['lat'], p['lon']) for p in ring[:-1]]
        cx = sum(p[0] for p in pts) / len(pts); cy = sum(p[1] for p in pts) / len(pts)
        if near_road(cx, cy, 6.0): continue    # OSM sometimes overlaps footprints onto flyovers
        area2 = sum(pts[i][0] * pts[(i + 1) % len(pts)][1] - pts[(i + 1) % len(pts)][0] * pts[i][1] for i in range(len(pts)))
        if abs(area2) < 8: continue
        if area2 < 0: pts.reverse()
        key = tile_of(cx, cy)
        bm, uv, uvl, cl = tile_bm('bldg', key)
        col = (seed, min(1.0, h / 300.0), 0.0, 1.0)
        base = [bm.verts.new((x, y, -1.0)) for x, y in pts]
        top = [bm.verts.new((x, y, h)) for x, y in pts]
        try:
            f = bm.faces.new(top)
            for loop in f.loops: loop[uv].uv = (loop.vert.co.x, loop.vert.co.y); loop[cl] = col
        except ValueError: pass
        n = len(pts); run = 0.0
        for i in range(n):
            a, b = i, (i + 1) % n
            seg = math.dist(pts[a], pts[b])
            try: f = bm.faces.new([base[a], base[b], top[b], top[a]])
            except ValueError: continue
            for loop, tuv in zip(f.loops, [(run, -1.0), (run + seg, -1.0), (run + seg, h), (run, h)]):
                loop[uv].uv = tuv; loop[cl] = col
            run += seg
        nb += 1

# ======================================================================= land / sea (cells classified by the nearest coastline)
coast = []
for e in area:
    if e.get('tags', {}).get('natural') == 'coastline' and 'geometry' in e:
        g = [xy(p['lat'], p['lon']) for p in e['geometry']]
        coast += [(g[i], g[i + 1]) for i in range(len(g) - 1)]
cgrid = {}
CB = 200.0
for s_ in coast:
    (ax, ay), (bx, by) = s_
    for i in range(int(min(ax, bx) // CB) - 1, int(max(ax, bx) // CB) + 2):
        for j in range(int(min(ay, by) // CB) - 1, int(max(ay, by) // CB) + 2):
            cgrid.setdefault((i, j), []).append(s_)
def is_land(x, y):
    best, side = 1e18, 1.0
    gi, gj = int(x // CB), int(y // CB)
    for r in range(0, 3):    # only near the coast; everything else is filled in by flood fill below
        found = False
        for i in range(gi - r, gi + r + 1):
            for j in range(gj - r, gj + r + 1):
                if max(abs(i - gi), abs(j - gj)) != r: continue
                for (ax, ay), (bx, by) in cgrid.get((i, j), ()):
                    dx, dy = bx - ax, by - ay
                    L2 = dx * dx + dy * dy or 1e-9
                    t = max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / L2))
                    px, py = ax + dx * t, ay + dy * t
                    d2 = (x - px) ** 2 + (y - py) ** 2
                    if d2 < best:
                        best = d2; side = dx * (y - ay) - dy * (x - ax); found = True
        if found and r >= 1: break
    if best > 1e17: return None   # no coastline nearby: decided by flood fill
    return side > 0          # OSM coastline: land on the left

# Inland water (Powai, Vihar, Tulsi...): closed natural=water ways, tested per cell with a bbox prefilter.
lakes = []
for e in area:
    if e.get('tags', {}).get('natural') == 'water' and e['type'] == 'way' and 'geometry' in e and len(e['geometry']) > 3:
        poly = [xy(p['lat'], p['lon']) for p in e['geometry']]
        xs, ys = [p[0] for p in poly], [p[1] for p in poly]
        if (max(xs) - min(xs)) * (max(ys) - min(ys)) > 40000: lakes.append((min(xs), min(ys), max(xs), max(ys), poly))
def in_lake(x, y):
    for x0_, y0_, x1_, y1_, poly in lakes:
        if not (x0_ <= x <= x1_ and y0_ <= y <= y1_): continue
        inside_ = False; j = len(poly) - 1
        for i in range(len(poly)):
            (xi, yi), (xj, yj) = poly[i], poly[j]
            if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi + 1e-12) + xi: inside_ = not inside_
            j = i
        if inside_: return True
    return False

x0, y0 = xy(S, W); x1, y1 = xy(N, E)
nx, ny = int((x1 - x0) / CELL) + 1, int((y1 - y0) / CELL) + 1
land = [[is_land(x0 + (i + 0.5) * CELL, y0 + (j + 0.5) * CELL) if coast else True for j in range(ny)] for i in range(nx)]
# Multi-source flood fill: cells far from any coastline take the class of the nearest classified cell.
from collections import deque
q = deque((i, j) for i in range(nx) for j in range(ny) if land[i][j] is not None)
while q:
    i, j = q.popleft()
    for a, b in ((i + 1, j), (i - 1, j), (i, j + 1), (i, j - 1)):
        if 0 <= a < nx and 0 <= b < ny and land[a][b] is None:
            land[a][b] = land[i][j]; q.append((a, b))
land = [[bool(land[i][j]) and not in_lake(x0 + (i + 0.5) * CELL, y0 + (j + 0.5) * CELL) for j in range(ny)] for i in range(nx)]
for i in range(nx):
    j = 0
    while j < ny:
        if not land[i][j]: j += 1; continue
        k = j
        while k < ny and land[i][k]: k += 1
        xa, xb, ya, yb = x0 + i * CELL, x0 + (i + 1) * CELL, y0 + j * CELL, y0 + k * CELL
        quad('land', tile_of((xa + xb) / 2, (ya + yb) / 2), [Vector((xa, ya, 0.15)), Vector((xb, ya, 0.15)), Vector((xb, yb, 0.15)), Vector((xa, yb, 0.15))],
             [(xa, ya), (xb, ya), (xb, yb), (xa, yb)])
        j = k

# ======================================================================= export
MATS = {'road': 'M_RoadOSM', 'barrier': 'M_BarrierPaint', 'deck': 'M_Concrete', 'pylon': 'M_PylonConcrete', 'cable': 'M_Cable', 'bldg': 'M_BuildingOSM', 'land': 'M_Ground'}
manifest = []
for (kind, key), (bm, *_rest) in tiles.items():
    if not bm.faces: bm.free(); continue
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.001)
    for v in bm.verts: v.co *= CM
    name = f'SM_{AREA}_{kind}_{key[0]}_{key[1]}'.replace('-', 'm')
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    me.materials.append(mat(MATS[kind]))
    ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob)
    bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob
    bpy.ops.export_scene.fbx(filepath=f'{OUT}/{name}.fbx', use_selection=True, apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                             axis_forward='X', axis_up='Z', mesh_smooth_type='FACE', colors_type='LINEAR', bake_space_transform=True)
    manifest.append({'name': name, 'kind': kind, 'faces': len(me.polygons)})
json.dump(manifest, open(f'{OUT}/{AREA}_manifest.json', 'w'), indent=1)
print(f'{AREA}: {len(road_json)} roads, {nb} buildings, {len(coast)} coast segments, {len(manifest)} tiles,',
      sum(m['faces'] for m in manifest), 'faces')
