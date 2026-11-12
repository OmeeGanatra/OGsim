"""Materials, car setup, collision and the game map for OgSim.

UnrealEditor OgSim.uproject -ExecutePythonScript="Scripts/setup_world.py"   (env OG_CARS, OG_QUIT)
Idempotent: assets are recreated in place.
"""
import os, json, struct, zlib
import unreal

_PROJ = __import__('unreal').Paths.convert_relative_path_to_full(__import__('unreal').Paths.project_dir()).rstrip('/')   # project folder
SRC = (_PROJ + '/../SourceArt')
MAT = '/Game/Og/Materials'
CARS = [c for c in os.environ.get('OG_CARS', 'bmw_m3_e92_procharged_prvvy').split(',') if c]
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
log = unreal.log
MP = unreal.MaterialProperty


# ------------------------------------------------------------------ helpers
def fresh(name, path, cls, factory):
    full = f'{path}/{name}'
    if eal.does_asset_exist(full):
        eal.delete_asset(full)
    return tools.create_asset(name, path, cls, factory)


def png_bytes(w, h, rgba):
    raw = b''.join(b'\x00' + bytes(rgba) * w for _ in range(h))
    chunk = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b'')


def import_texture(path, dest, kind='color'):
    # The asset is named with letters, digits and '_' only: Unreal renames anything else on import ('rgba#070707ff',
    # 'x copy', 'a (2)'), and a texture looked up under its file name is then not found and the surface turns white.
    safe = ''.join(ch if ch.isalnum() or ch == '_' else '_' for ch in os.path.splitext(os.path.basename(path))[0])
    t = unreal.AssetImportTask()
    t.filename = path; t.destination_path = dest; t.destination_name = safe; t.automated = True; t.save = False; t.replace_existing = True
    tools.import_asset_tasks([t])
    tex = unreal.load_asset(f'{dest}/{safe}')
    if tex:
        if kind == 'normal':
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property('srgb', False)
            tex.set_editor_property('flip_green_channel', False)
        elif kind == 'linear':
            tex.set_editor_property('srgb', False)
    return tex


def base_textures():
    d = unreal.Paths.project_intermediate_dir() + 'OgTex'
    os.makedirs(d, exist_ok=True)
    out = {}
    for name, rgba, kind in (('T_White', (255, 255, 255, 255), 'color'), ('T_WhiteLinear', (255, 255, 255, 255), 'linear'),
                             ('T_FlatNormal', (128, 128, 255, 255), 'normal')):
        p = f'{d}/{name}.png'
        open(p, 'wb').write(png_bytes(4, 4, rgba))
        out[name] = import_texture(p, f'{MAT}/Base', kind)
    return out


def node(m, cls, x, y, **props):
    n = mel.create_material_expression(m, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def custom(m, code, inputs, outputs=(), x=-400, y=0, out_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3):
    c = node(m, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property('code', code)
    c.set_editor_property('output_type', out_type)
    ins = []
    for n, _, _ in inputs:
        ci = unreal.CustomInput(); ci.set_editor_property('input_name', n); ins.append(ci)
    c.set_editor_property('inputs', ins)
    outs = []
    for name, t in outputs:
        o = unreal.CustomOutput(); o.set_editor_property('output_name', name); o.set_editor_property('output_type', t)
        outs.append(o)
    c.set_editor_property('additional_outputs', outs)
    for name, src, pin in inputs:
        mel.connect_material_expressions(src, pin, c, name)
    return c


F1, F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3


def night(m, x=-900, y=300):
    n = node(m, unreal.MaterialExpressionCollectionParameter, x, y)
    unreal.OgEditorLib.set_collection_parameter(n, MPC, 'Night')
    return n


def world_pos(m, x=-900, y=0):
    return node(m, unreal.MaterialExpressionWorldPosition, x, y)


def finish(m):
    # World materials go on spline meshes (deck) and instanced meshes (buildings, piers, lamps); without the usage flags
    # the game silently swaps in the default material.
    for flag in ('used_with_spline_meshes', 'used_with_instanced_static_meshes'):
        try: m.set_editor_property(flag, True)
        except Exception as e: unreal.log_warning(f'{m.get_name()}: {flag}: {e}')
    mel.layout_material_expressions(m)
    mel.recompile_material(m)
    eal.save_loaded_asset(m)


# ------------------------------------------------------------------ parameter collection
MPC = unreal.load_asset(f'{MAT}/MPC_Og') or tools.create_asset('MPC_Og', MAT, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
unreal.OgEditorLib.ensure_scalar_parameter(MPC, 'Night', 1.0)
BASE = base_textures()

HASH = 'float h21(float2 p){ return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }\n'
NOISE = ('float vn(float2 p){ float2 i = floor(p), f = frac(p); f = f*f*(3-2*f);\n'
         ' return lerp(lerp(h21(i), h21(i+float2(1,0)), f.x), lerp(h21(i+float2(0,1)), h21(i+1), f.x), f.y); }\n')


def fn_block(body):
    # Custom nodes are pasted into a function body: wrap helper functions in a struct so they can be declared.
    return 'struct L { ' + HASH.replace('float h21', 'static float h21') + NOISE.replace('float vn', 'static float vn').replace('h21(', 'L::h21(') + ' };\n' + body.replace('h21(', 'L::h21(').replace('vn(', 'L::vn(')


# ------------------------------------------------------------------ world materials
def m_road():
    m = fresh('M_Road', MAT, unreal.Material, unreal.MaterialFactoryNew())
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -900, -200)
    c = custom(m, fn_block('''
float u = UV.x, v = abs(UV.y);
float2 w = WP.xy / 100.0;
float n = vn(w * 0.35) * 0.6 + vn(w * 2.1) * 0.3 + vn(w * 9.0) * 0.1;
float lw = 0.075;
float edgeIn = step(abs(v - 0.9), lw);                       // yellow median-side edge line
float edgeOut = step(abs(v - 11.4), lw);                     // white outer edge line
float dash = step(frac(u / 10.0), 0.4);                       // 4 m dash, 6 m gap
float lanes = (step(abs(v - 4.4), lw) + step(abs(v - 7.9), lw)) * dash;
float tyreTrack = exp(-pow((frac((v - 0.9) / 3.5) - 0.28) / 0.07, 2)) + exp(-pow((frac((v - 0.9) / 3.5) - 0.72) / 0.07, 2));
float3 asphalt = float3(0.05, 0.05, 0.053) * (0.75 + 0.5 * n) * (1 - 0.18 * tyreTrack);
float paint = saturate(edgeOut + lanes) * (0.7 + 0.3 * vn(w * 3.0));
float3 col = lerp(asphalt, float3(0.72, 0.72, 0.69), paint);
col = lerp(col, float3(0.78, 0.55, 0.06), edgeIn * 0.9);
float puddle = smoothstep(0.55, 0.7, vn(w * 0.22 + 7.0)) * Night;
float wet = saturate(Night * 0.55 + puddle);
Rough = lerp(lerp(0.88, 0.62, saturate(paint + edgeIn)), 0.12, wet) - tyreTrack * 0.08 * Night;
col *= lerp(1.0, 0.55, wet);
return col;
'''), [('UV', uv, ''), ('WP', world_pos(m), ''), ('Night', night(m), '')], [('Rough', F1)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    finish(m)
    return m


def m_concrete(name='M_Concrete', tint=(0.42, 0.41, 0.38), glow=0.0):
    m = fresh(name, MAT, unreal.Material, unreal.MaterialFactoryNew())
    nrm = node(m, unreal.MaterialExpressionVertexNormalWS, -900, -300)
    c = custom(m, fn_block(f'''
float3 a = abs(N);
float2 p = (a.x > a.y ? WP.yz : WP.xz) / 100.0;
if (a.z > 0.6) p = WP.xy / 100.0;
float n = vn(p * 0.8) * 0.5 + vn(p * 4.0) * 0.3 + vn(p * 17.0) * 0.2;
float streak = vn(float2(p.x * 3.0, p.y * 0.15)) * saturate(1 - a.z);      // monsoon water streaks
float3 col = float3{tint} * (0.7 + 0.5 * n) * (1 - 0.35 * streak);
Rough = lerp(0.95, 0.55, Night * 0.4) ;
Emi = float3(1.0, 0.72, 0.38) * {glow} * Night * saturate(1 - a.z) * (0.6 + 0.4 * n);
return col;
'''), [('N', nrm, ''), ('WP', world_pos(m), ''), ('Night', night(m), '')], [('Rough', F1), ('Emi', F3)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(c, 'Emi', MP.MP_EMISSIVE_COLOR)
    finish(m)
    return m


def m_simple(name, color, rough, metal=0.0, emissive=None, night_emissive=None):
    m = fresh(name, MAT, unreal.Material, unreal.MaterialFactoryNew())
    col = node(m, unreal.MaterialExpressionConstant3Vector, -500, -200, constant=unreal.LinearColor(*color, 1))
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -500, 0, r=rough), '', MP.MP_ROUGHNESS)
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -500, 100, r=metal), '', MP.MP_METALLIC)
    if emissive or night_emissive:
        e = node(m, unreal.MaterialExpressionConstant3Vector, -700, 300, constant=unreal.LinearColor(*(night_emissive or emissive), 1))
        if night_emissive:
            mul = node(m, unreal.MaterialExpressionMultiply, -400, 300)
            mel.connect_material_expressions(e, '', mul, 'A')
            mel.connect_material_expressions(night(m, -700, 450), '', mul, 'B')
            e = mul
        mel.connect_material_property(e, '', MP.MP_EMISSIVE_COLOR)
    finish(m)
    return m


def m_building():
    m = fresh('M_Building', MAT, unreal.Material, unreal.MaterialFactoryNew())
    nrm = node(m, unreal.MaterialExpressionVertexNormalWS, -900, -300)
    seed = node(m, unreal.MaterialExpressionPerInstanceCustomData, -900, 450, data_index=0)
    c = custom(m, fn_block('''
float3 a = abs(N);
float roof = step(0.6, a.z);
float2 p = (a.x > a.y ? WP.yz : WP.xz) / 100.0;
float2 cell = float2(3.0 + 1.2 * frac(Seed * 3.7), 3.2);
float2 id = floor(p / cell), f = frac(p / cell);
float win = step(0.24, f.x) * step(f.x, 0.76) * step(0.30, f.y) * step(f.y, 0.78) * (1 - roof);
float h = h21(id + Seed * 173.0);
float floorOn = step(0.35, h21(float2(id.y, Seed * 91.0)));            // whole floors dark (offices after hours)
float lit = step(0.6, h) * floorOn * win;
float3 warm = lerp(float3(1.0, 0.66, 0.36), float3(1.0, 0.85, 0.62), frac(h * 13.1));
float3 tube = float3(0.78, 0.9, 1.0);
float3 light = lerp(warm, tube, step(0.78, frac(h * 7.3)));
float age = frac(Seed * 5.13);
float3 facade = lerp(float3(0.30, 0.29, 0.27), float3(0.62, 0.58, 0.5), age) * (0.75 + 0.4 * vn(p * 0.7));
facade *= 1 - 0.3 * vn(float2(p.x * 2.0, p.y * 0.2));                  // grime streaks
float3 glass = float3(0.03, 0.035, 0.04);
Rough = lerp(0.9, 0.12, win);
Emi = light * lit * Night * (0.12 + 0.55 * frac(h * 3.1) * frac(h * 3.1));
return lerp(facade, glass, win * 0.9) * (roof > 0 ? 0.5 : 1);
'''), [('N', nrm, ''), ('WP', world_pos(m), ''), ('Night', night(m), ''), ('Seed', seed, '')], [('Rough', F1), ('Emi', F3)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(c, 'Emi', MP.MP_EMISSIVE_COLOR)
    finish(m)
    return m


def m_water():
    m = fresh('M_Water', MAT, unreal.Material, unreal.MaterialFactoryNew())
    t = node(m, unreal.MaterialExpressionTime, -900, 300)
    c = custom(m, '''
float2 p = WP.xy / 100.0;
float2 g = float2(0, 0);
float2 dirs[4] = { float2(1, 0.3), float2(-0.4, 1), float2(0.7, -0.8), float2(-1, -0.2) };
float k[4] = { 0.09, 0.17, 0.41, 0.83 };
for (int i = 0; i < 4; i++) {
  float2 d = normalize(dirs[i]);
  float ph = dot(d, p) * k[i] + T * (0.6 + i * 0.35);
  g += d * cos(ph) * k[i] * (0.32 / (1 + i));
}
Nrm = normalize(float3(-g.x, -g.y, 1));
return float3(0.006, 0.014, 0.018);
''', [('WP', world_pos(m), ''), ('T', t, '')], [('Nrm', F3)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Nrm', MP.MP_NORMAL)
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -500, 200, r=0.04), '', MP.MP_ROUGHNESS)
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -500, 260, r=0.5), '', MP.MP_SPECULAR)
    m.set_editor_property('tangent_space_normal', False)
    finish(m)
    return m


def m_ground():
    m = fresh('M_Ground', MAT, unreal.Material, unreal.MaterialFactoryNew())
    c = custom(m, fn_block('''
float2 p = WP.xy / 100.0;
float n = vn(p * 0.05) * 0.5 + vn(p * 0.4) * 0.3 + vn(p * 3.0) * 0.2;
Rough = 0.9;
return lerp(float3(0.035, 0.034, 0.03), float3(0.05, 0.06, 0.035), n);
'''), [('WP', world_pos(m), '')], [('Rough', F1)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    finish(m)
    return m


def m_traffic_paint():
    m = fresh('M_TrafficPaint', MAT, unreal.Material, unreal.MaterialFactoryNew())
    col = node(m, unreal.MaterialExpressionVectorParameter, -500, -100, parameter_name='Color', default_value=unreal.LinearColor(0.8, 0.8, 0.8, 1))
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -500, 100, r=0.3), '', MP.MP_ROUGHNESS)
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -500, 160, r=0.4), '', MP.MP_METALLIC)
    finish(m)
    return m


W = {
    'road': m_road(),
    'concrete': m_concrete(),
    'pylon': m_concrete('M_PylonConcrete', (0.55, 0.53, 0.5), glow=1.4),
    'barrier': m_concrete('M_BarrierPaint', (0.62, 0.62, 0.58)),
    'steel': m_simple('M_Steel', (0.5, 0.51, 0.53), 0.45, 1.0),
    'lamp': m_simple('M_Lamp', (1, 1, 1), 0.3, 0.0, night_emissive=(14.0, 10.0, 6.0)),
    'sign': m_simple('M_Sign', (0.0, 0.22, 0.09), 0.5, 0.0, night_emissive=(0.0, 0.08, 0.03)),
    'cable': m_simple('M_Cable', (0.75, 0.75, 0.72), 0.4, 0.6, night_emissive=(0.6, 0.45, 0.25)),
    'building': m_building(),
    'water': m_water(),
    'ground': m_ground(),
    'traffic': m_traffic_paint(),
}

# Road kit: materials per slot + drivable collision on the deck.
kit = '/Game/Og/RoadKit'
for mesh, slots in {
    'SM_Road_Elevated_3x3_20m': [W['road'], W['concrete'], W['barrier']],
    'SM_Road_Grade_3x3_20m': [W['road'], W['concrete'], W['barrier']],
    'SM_Pier_Hammerhead_12m': [W['concrete']],
    'SM_Light_Median_12m': [W['steel'], W['lamp']],
    'SM_Gantry_Sign': [W['steel'], W['sign']],
}.items():
    sm = unreal.load_asset(f'{kit}/{mesh}')
    for i, mat in enumerate(slots):
        sm.set_material(i, mat)
    if 'Road' in mesh:
        # Spline meshes bend their collision at runtime from the render triangles, which needs CPU access.
        sm.set_editor_property('allow_cpu_access', True)
        unreal.OgEditorLib.set_complex_as_simple_collision(sm)
    eal.save_loaded_asset(sm)
    log(f'ROADKIT {mesh} ok')


# ------------------------------------------------------------------ car masters
exec(open(_PROJ + '/Scripts/car_masters.py').read())   # car_master() and CM: the four car master materials


def slot_key(name):
    # Unreal sanitises slot names on import ('Material #95dfg' -> 'Material__95dfg'); compare on alphanumerics only.
    return ''.join(ch for ch in str(name).lower() if ch.isalnum())


def rough_from_exp(e):
    return max(0.04, min(0.95, (2.0 / (max(e, 1.0) + 2.0)) ** 0.25))


def setup_car(car):
    """Builds every material instance of a converted Assetto Corsa car from <car>_materials.json and assigns them.
    Texture colours come from <car>_texstats.json (SourceArt/tools/tex_stats.py): Unreal's PNG importer fills fully
    transparent textures with white, so 'blank' ones have to be recognised from the source files."""
    import re
    root = f'/Game/Og/Cars/{car}'
    d = f'{SRC}/Cars/{car}'
    mats = json.load(open(f'{d}/{car}_materials.json'))
    stats = json.load(open(f'{d}/{car}_texstats.json')) if os.path.exists(f'{d}/{car}_texstats.json') else {}
    texdir = f'{d}/textures_png'
    kinds = {}
    for m in mats.values():
        for slot, f in m['textures'].items():
            if f:
                kinds[f] = 'normal' if slot.startswith('txNormal') else ('linear' if slot in ('txMaps',) and kinds.get(f) != 'color' else kinds.get(f, 'color'))
    # A texture used both as colour and maps stays colour.
    for m in mats.values():
        for key in ('txDiffuse', 'txDetail'):
            f = m['textures'].get(key)
            if f: kinds[f] = 'color' if kinds.get(f) != 'normal' else 'normal'
    tex = {}
    for f, kind in kinds.items():
        tex[f] = import_texture(f'{texdir}/{f}', f'{root}/Textures', kind)
        if not tex[f]: unreal.log_warning(f'{car}: texture {f} did not import')
    for t in tex.values():
        if t: eal.save_loaded_asset(t)

    def instance(name):
        full = f'{root}/Materials/{name}'
        if eal.does_asset_exist(full):          # keep the asset (meshes point at it), start its overrides again
            mi = unreal.load_asset(full)
            mel.clear_all_material_instance_parameters(mi)
            return mi
        return tools.create_asset(name, f'{root}/Materials', unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    sc = lambda mi, k, v: mel.set_material_instance_scalar_parameter_value(mi, k, v)
    vec = lambda mi, k, c: mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(c[0], c[1], c[2], 1.0))
    lin = lambda u: (u / 12.92) if u <= 0.04045 else ((u + 0.055) / 1.055) ** 2.4          # sRGB byte value -> linear
    GLASS = re.compile(r'glass|gls_w|gls_clear|vetr|windsh|windsc|window|whindow|cristal|parabrezza')
    LAMP = re.compile(r'light|lamp|faro|fara_|(^|_)lens|(^|_)leds?(_|$)|drl|xenon|fanal|blinker|turnsignal')
    METAL = re.compile(r'chrome|metal|mirror|bolt|bulon|disk|disc|alumin|steel|exhaust|inox')

    mi_by_slot = {}
    report = {'glass': [], 'paint': [], 'blank': []}
    for slot_name, m in mats.items():
        n, sh, props, t = m['name'].lower(), m['shader'], m['props'], m['textures']
        P = lambda k, dflt=0.0: props.get(k, {}).get('v', dflt)
        dfile, detfile = t.get('txDiffuse'), t.get('txDetail')
        dst = stats.get(dfile) if dfile else None
        # blank = nothing in it at all (alpha 0 everywhere): AC then shows the detail texture, or it is clear glass
        blank = dst is not None and dst[3] < 0.02 and max(dst[:3]) < 0.02
        has_tex = bool(dfile and tex.get(dfile))
        use_detail = P('useDetail') >= 0.5 and bool(detfile and tex.get(detfile))
        is_glass = (m['blend'] == 1 and bool(GLASS.search(n))) or sh == 'ksWindscreen'
        is_lamp = bool(LAMP.search(n))
        is_paint = ('chassis' in n or 'paint' in n or 'body' in n or ('Reflection' in sh and P('fresnelMaxLevel') >= 0.3)) and not is_glass
        if is_glass: master = CM['glass']
        elif (m['blend'] == 1 or m['alpha_tested'] or sh.endswith('_AT')) and not (blank and not use_detail): master = CM['masked']
        elif is_paint: master = CM['paint']
        else: master = CM['lit']
        safe = ''.join(ch if ch.isalnum() or ch == '_' else '_' for ch in slot_name)[-60:]
        mi = instance(f'MI_{safe}')
        mel.set_material_instance_parent(mi, master)
        if has_tex and not (blank and is_glass): mel.set_material_instance_texture_parameter_value(mi, 'BaseTex', tex[dfile])
        if use_detail:
            mel.set_material_instance_texture_parameter_value(mi, 'DetailTex', tex[detfile])
            sc(mi, 'DetailScale', max(P('detailUVMultiplier', 1.0), 0.01)); sc(mi, 'UseDetail', 1.0)
        if t.get('txNormal') and tex.get(t['txNormal']) and kinds.get(t['txNormal']) == 'normal':
            mel.set_material_instance_texture_parameter_value(mi, 'NormalTex', tex[t['txNormal']])
        if t.get('txMaps') and tex.get(t['txMaps']) and kinds.get(t['txMaps']) == 'linear':
            mel.set_material_instance_texture_parameter_value(mi, 'MapsTex', tex[t['txMaps']])
        r = rough_from_exp(P('ksSpecularEXP', 30))
        sc(mi, 'RoughLow', r); sc(mi, 'RoughHigh', min(1.0, r + 0.35))
        metal = bool(METAL.search(n)) and not is_glass
        if metal: sc(mi, 'Metallic', 1.0)

        # ---- base colour. AC multiplies every texture by the material's ambient + diffuse levels: a white occlusion
        # map with levels near zero is a black dashboard there, and has to be one here.
        level = min(1.0, max(0.06, (P('ksAmbient', 0.4) + P('ksDiffuse', 0.4)) / 0.7))
        hexm = re.search(r'#([0-9a-f]{6})[0-9a-f]{2}$', n)
        if is_glass:
            windows = not is_lamp and 'needle' not in n and 'detail' not in n
            inner = sh == 'ksWindscreen' or re.search(r'(^|_)int(_|$)|interior|interno', n) is not None
            if windows:
                keep = has_tex and not blank and max(dst[:3]) < 0.5     # the mod's own dark glass texture (tint film, frit band)
                if keep: sc(mi, 'AlphaUse', 0.0 if inner else (1.0 if dst[3] > 0.6 else 0.6))
                else:
                    vec(mi, 'Color', (0.012, 0.016, 0.015)); sc(mi, 'AlphaUse', 0.0)
                    if has_tex and not blank: mel.set_material_instance_texture_parameter_value(mi, 'BaseTex', unreal.load_asset('/Game/Og/Materials/Base/T_White'))
                sc(mi, 'Opacity', 0.03 if inner else 0.34)
                sc(mi, 'RoughLow', 0.0); sc(mi, 'RoughHigh', 0.02)
            else:                                               # lamp covers, dial glass: clear, keep any printed detail
                sc(mi, 'Opacity', 0.10); sc(mi, 'AlphaUse', 1.0 if (dst and 0.05 < dst[3] < 0.98) else 0.0)
                sc(mi, 'RoughLow', 0.0); sc(mi, 'RoughHigh', 0.04)
                if blank or not has_tex: vec(mi, 'Color', (0.6, 0.65, 0.7))
            report['glass'].append(f"{m['name']}{' (inner)' if windows and inner else '' if windows else ' (lens)'}")
        elif is_paint and master == CM['paint']:
            detst = stats.get(detfile) if use_detail else None
            flat_white = (detst is None or min(detst[:3]) > 0.9) and (dst is None or blank or min(dst[:3]) > 0.85)
            if hexm and flat_white:                             # colour only in the material's name (e.g. carpaint_#2E77C1FF)
                vec(mi, 'Color', [lin(int(hexm.group(1)[i:i + 2], 16) / 255.0) for i in (0, 2, 4)])
            elif flat_white: vec(mi, 'Color', (0.82, 0.82, 0.82))   # white paint: keep it under the clear coat's highlights
            sc(mi, 'Metallic', 0.12); sc(mi, 'RoughLow', 0.12); sc(mi, 'RoughHigh', 0.22)
            sc(mi, 'ClearCoat', 1.0); sc(mi, 'ClearCoatRoughness', 0.02)
            report['paint'].append(m['name'])
        elif sh.startswith('ksPerPixelMultiMap') and use_detail and (blank or dst is None or min(dst[:3]) > 0.85) and min(stats.get(detfile, [0, 0, 0])[:3]) > 0.9:
            # A reflective material that is plain white underneath is bare alloy in AC (the shine does the work there): wheels, trim.
            sc(mi, 'Metallic', 1.0); vec(mi, 'Color', (0.62, 0.63, 0.65)); sc(mi, 'RoughLow', 0.16); sc(mi, 'RoughHigh', 0.36)
        elif not has_tex or (blank and not use_detail):
            # No picture at all: these are the black trim / plain metal bits.
            vec(mi, 'Color', (0.55, 0.56, 0.58) if metal else (0.025, 0.025, 0.027))
            if not metal: sc(mi, 'RoughLow', 0.45); sc(mi, 'RoughHigh', 0.6)
            report['blank'].append(m['name'])
        elif hexm and not metal and not is_lamp and max(int(hexm.group(1)[i:i + 2], 16) for i in (0, 2, 4)) < 64 \
                and max((stats.get(detfile) if (use_detail and dst and dst[3] < 0.05) else dst)[:3]) > 0.35:
            # The material's name says it is dark (e.g. leather_#090909FF) but the skin's texture is pale: follow the name,
            # keeping the texture's grain.
            src_avg = (stats.get(detfile) if (use_detail and dst[3] < 0.05) else dst)[:3]
            vec(mi, 'Color', [min(1.0, max(0.02, lin(int(hexm.group(1)[i:i + 2], 16) / 255.0) * 4.0) / max(lin(src_avg[j]), 0.05)) for j, i in enumerate((0, 2, 4))])
        elif not metal and not is_lamp and level < 0.98:
            vec(mi, 'Color', (level, level, level))
        if is_lamp and 'rpm' not in n and not is_glass:
            sc(mi, 'EmissiveNight', 3.0)
        if 'emissive' in n or 'glow' in n: sc(mi, 'EmissiveNight', 2.0)
        eal.save_loaded_asset(mi)
        mi_by_slot[slot_key(slot_name)] = mi
    log(f"CAR {car}: glass={report['glass']}")
    log(f"CAR {car}: paint={report['paint']}")
    log(f"CAR {car}: untextured={report['blank']}")

    sk = unreal.load_asset(f'{root}/SK_{car}')
    mats_sk = list(sk.get_editor_property('materials'))
    slots = {}
    # Gauge needles exported as separate parts (car_needles.py): their copies baked into the body are not drawn.
    needle_file = f'{d}/{car}_needles.json'
    needle_parts = [n['part'] for n in json.load(open(needle_file))['needles']] if os.path.exists(needle_file) else []
    have_parts = all(eal.does_asset_exist(f'{root}/Parts/SM_{car}_{p}') for p in needle_parts) and bool(needle_parts)
    hidden_keys = {slot_key(x) for x in json.load(open(needle_file))['hide']} if have_parts else set()
    for i, sm in enumerate(mats_sk):
        name = str(sm.get_editor_property('material_slot_name'))
        k = slot_key(name)
        mi = mi_by_slot.get(k)
        if not mi:   # FBX renames clashing slots ('X.001' -> 'X_ncl1_1'): fall back to the longest key that prefixes it
            cands = [key for key in mi_by_slot if k.startswith(key)]
            mi = mi_by_slot[max(cands, key=len)] if cands else None
        if k in hidden_keys and CM.get('hidden'): sm.set_editor_property('material_interface', CM['hidden']); slots[name] = 'M_CarHidden'
        elif mi: sm.set_editor_property('material_interface', mi); slots[name] = mi.get_name()
        else: unreal.log_warning(f'{car}: no material for slot {name}')
    sk.set_editor_property('materials', mats_sk)
    eal.save_loaded_asset(sk)
    old_pa = f'{root}/SK_{car}_PhysicsAsset'
    if eal.does_asset_exist(old_pa) and os.environ.get('OG_REBUILD_PA', '0') == '1':
        sk.set_editor_property('physics_asset', None)
        eal.delete_asset(old_pa)
    if os.environ.get('OG_SKIP_PA', '0') != '1':
        pa = unreal.OgEditorLib.create_vehicle_physics_asset(sk)
        log(f'CAR {car}: physics asset {pa.get_name() if pa else None}')
    part_slots = {}
    for path in [f'{root}/Wheels/SM_{car}_wheel_{w}' for w in ('fl', 'fr', 'rl', 'rr')] + [f'{root}/Parts/SM_{car}_{p}' for p in ['steer', 'brake', 'head'] + needle_parts]:
        if not eal.does_asset_exist(path): continue
        wm = unreal.load_asset(path)
        for i, sm in enumerate(wm.get_editor_property('static_materials')):
            mi = mi_by_slot.get(slot_key(sm.get_editor_property('material_slot_name')))
            if mi:
                wm.set_material(i, mi)
                part_slots.setdefault(path.split(f'SM_{car}_', 1)[-1], []).append(mi.get_name())
        eal.save_loaded_asset(wm)
    # What ended up where, for the lights file and for checking by hand.
    json.dump({'body_slots': slots, 'parts': {k: v for k, v in part_slots.items() if not k.startswith('wheel')}},
              open(f'{d}/{car}_slots.json', 'w'), indent=1)
    log(f'CAR {car}: {len(mi_by_slot)} materials, {len(tex)} textures')


for car in CARS:
    setup_car(car)

# ------------------------------------------------------------------ map
level = '/Game/Og/Maps/L_Mumbai'
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
if not eal.does_asset_exist(level):
    les.new_level(level)
else:
    les.load_level(level)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
ws = world.get_world_settings()
ws.set_editor_property('default_game_mode', unreal.load_class(None, '/Script/OgSim.OgGameMode'))
les.save_current_level()
log('MAP saved')

eal.save_directory('/Game/Og', only_if_is_dirty=False, recursive=True)
b = unreal.load_asset(f'/Game/Og/Cars/{CARS[0]}/SK_{CARS[0]}').get_bounds().box_extent
d = unreal.load_asset('/Game/Og/RoadKit/SM_Road_Elevated_3x3_20m').get_bounds().box_extent
log(f'SCALE CHECK car extent={b} deck extent={d}')
log('SETUP DONE')
if os.environ.get('OG_QUIT', '1') == '1':
    unreal.SystemLibrary.quit_editor()
