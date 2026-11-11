"""Download Poly Haven CC0 assets (models as glTF + textures, PBR texture sets, HDRIs) into SourceArt/PolyHaven/."""
import json, os, sys, urllib.request
ROOT = os.path.expanduser('~/Higgs/ue/SourceArt/PolyHaven')
UA = {'User-Agent': 'higgs-asset-fetch/1.0'}
def get(url):
    return urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=120).read()
def save(url, path):
    if os.path.exists(path) and os.path.getsize(path) > 0: return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    data = get(url)
    with open(path + '.part', 'wb') as f: f.write(data)
    os.replace(path + '.part', path)
MODELS = ['fir_tree_01', 'pine_tree_01', 'island_tree_01', 'island_tree_02', 'island_tree_03', 'jacaranda_tree', 'fir_sapling_medium',
          'pine_sapling_medium', 'grass_medium_01', 'grass_medium_02', 'grass_bermuda_01', 'fern_02', 'moss_01', 'rock_face_01', 'rock_face_02',
          'mountainside', 'boulder_01', 'rock_07', 'rock_09', 'coastal_cliff_01', 'coastal_cliff_02', 'coastal_cliff_04', 'coast_rocks_01',
          'coast_rocks_02', 'rock_moss_set_01', 'dead_tree_trunk_02', 'root_cluster_01']
TEXTURES = ['asphalt_02', 'asphalt_04', 'cliff_side', 'forest_ground_04', 'aerial_grass_rock', 'coast_sand_01', 'dry_ground_rocks', 'brown_mud_leaves_01']
HDRIS = ['kloofendal_48d_partly_cloudy_puresky', 'kiara_1_dawn']
RES = sys.argv[1] if len(sys.argv) > 1 else '2k'
for m in MODELS:
    try:
        files = json.loads(get(f'https://api.polyhaven.com/files/{m}'))
        g = files['gltf'][RES]['gltf']
        d = f'{ROOT}/models/{m}'
        save(g['url'], f'{d}/{m}_{RES}.gltf')
        for rel, inc in g.get('include', {}).items(): save(inc['url'], f'{d}/{rel}')
        print('model', m, 'ok', flush=True)
    except Exception as e: print('model', m, 'FAILED', e, flush=True)
for t in TEXTURES:
    try:
        files = json.loads(get(f'https://api.polyhaven.com/files/{t}'))
        for k, fmt in (('Diffuse', 'jpg'), ('nor_gl', 'jpg'), ('arm', 'jpg'), ('Rough', 'jpg'), ('Displacement', 'png')):
            if k in files and RES in files[k] and fmt in files[k][RES]:
                save(files[k][RES][fmt]['url'], f'{ROOT}/textures/{t}/{t}_{k}_{RES}.{fmt}')
        print('texture', t, 'ok', flush=True)
    except Exception as e: print('texture', t, 'FAILED', e, flush=True)
for h in HDRIS:
    try:
        files = json.loads(get(f'https://api.polyhaven.com/files/{h}'))
        save(files['hdri']['4k']['hdr']['url'], f'{ROOT}/hdri/{h}_4k.hdr')
        print('hdri', h, 'ok', flush=True)
    except Exception as e: print('hdri', h, 'FAILED', e, flush=True)
print('POLYHAVEN DONE', flush=True)
