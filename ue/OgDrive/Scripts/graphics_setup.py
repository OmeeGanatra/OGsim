"""Graphics pass: scanned textures (Poly Haven, CC0) on roads/concrete/ground and richer building facades.
Rebuilds the materials in place, so every placed tile picks them up.  (env OG_QUIT)"""
import os
import unreal
_PROJ = __import__('unreal').Paths.convert_relative_path_to_full(__import__('unreal').Paths.project_dir()).rstrip('/')   # project folder
exec(open((_PROJ + '/Scripts/mat_lib.py')).read())
MP = unreal.MaterialProperty
PH = (_PROJ + '/../../public/assets/ph')
TEX = f'{MAT}/Scanned'
T = {n: import_texture(f'{PH}/{n}.jpg', TEX, 'normal' if n.endswith('_nor') else 'linear' if n.endswith('_rough') else 'color')
     for n in ('asphalt_diff', 'asphalt_nor', 'asphalt_rough', 'concrete_diff', 'concrete_nor', 'concrete_rough', 'grass_diff', 'grass_nor')}
for t in T.values(): eal.save_loaded_asset(t)

def tex(m, name, uv, x, y, normal=False, linear=False):
    st = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL if normal else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR if linear else unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    n = node(m, unreal.MaterialExpressionTextureSample, x, y, texture=T[name], sampler_type=st)
    mel.connect_material_expressions(uv, '', n, 'UVs')
    return n

def scaled_uv(m, idx, scale, x, y):
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, x, y, coordinate_index=idx, u_tiling=scale, v_tiling=scale)
    return uv

# ------------------------------------------------------------- road: scanned asphalt + painted markings + monsoon wet
def m_road():
    m = fresh('M_RoadOSM', MAT, unreal.Material, unreal.MaterialFactoryNew())
    uv0 = node(m, unreal.MaterialExpressionTextureCoordinate, -1200, -300, coordinate_index=0)
    uv1 = node(m, unreal.MaterialExpressionTextureCoordinate, -1200, -200, coordinate_index=1)
    tuv = scaled_uv(m, 0, 0.22, -1200, 100)
    ad, an, ar = tex(m, 'asphalt_diff', tuv, -900, 0), tex(m, 'asphalt_nor', tuv, -900, 250, normal=True), tex(m, 'asphalt_rough', tuv, -900, 500, linear=True)
    c = custom(m, fn_block('''
float u = UV.x, v = 1.0 - UV.y;
float lanes = max(1.0, floor(LN.x + 0.5));
bool oneway = (1.0 - LN.y) > 0.5;
float sh = 0.75, width = lanes * 3.5 + 2 * sh, lw = 0.075;
float2 w2 = WP.xy / 100.0;
float edges = step(abs(v - sh), lw) + step(abs(v - (width - sh)), lw);
float dash = step(frac(u / 10.0), 0.4);
float lanesM = 0, yellow = 0;
for (int k = 1; k < 8; k++) {
  if (k >= lanes) break;
  float x = sh + 3.5 * k;
  bool centre = !oneway && abs(k - lanes * 0.5) < 0.01;
  if (centre) yellow += step(abs(v - x - 0.12), lw) + step(abs(v - x + 0.12), lw);
  else lanesM += step(abs(v - x), lw) * dash;
}
float tyre = exp(-pow((frac((v - sh) / 3.5) - 0.28) / 0.08, 2)) + exp(-pow((frac((v - sh) / 3.5) - 0.72) / 0.08, 2));
float wear = vn(w2 * 0.05) * 0.5 + vn(w2 * 0.4) * 0.5;
float3 asphalt = AD.rgb * lerp(0.55, 1.1, wear) * (1 - 0.18 * tyre) * float3(0.95, 0.95, 1.0);
float patch = smoothstep(0.62, 0.66, vn(w2 * 0.08 + 3.0));                        // Mumbai: resurfaced patches
asphalt = lerp(asphalt, asphalt * 0.55, patch);
float paint = saturate(edges + lanesM) * (0.55 + 0.45 * smoothstep(0.2, 0.7, vn(w2 * 2.5)));
float3 col = lerp(asphalt, float3(0.75, 0.75, 0.72), paint);
col = lerp(col, float3(0.8, 0.58, 0.08), saturate(yellow) * 0.85);
float puddle = smoothstep(0.58, 0.72, vn(w2 * 0.18 + 7.0)) * (1 - paint) ;
float wet = saturate(Night * (0.45 + puddle));                                    // dry by day, wet & reflective at night
Rough = lerp(lerp(AR.r * 1.05, 0.55, saturate(paint + yellow)), 0.06, wet);
NBlend = 1 - wet * 0.85;
return col * lerp(1.0, 0.6, wet);
'''), [('UV', uv0, ''), ('LN', uv1, ''), ('WP', world_pos(m), ''), ('Night', night(m), ''), ('AD', ad, 'RGB'), ('AR', ar, 'RGB')], [('Rough', F1), ('NBlend', F1)])
    flat = node(m, unreal.MaterialExpressionConstant3Vector, -500, 600, constant=unreal.LinearColor(0, 0, 1, 1))
    lerpn = node(m, unreal.MaterialExpressionLinearInterpolate, -300, 500)
    mel.connect_material_expressions(flat, '', lerpn, 'A'); mel.connect_material_expressions(an, 'RGB', lerpn, 'B'); mel.connect_material_expressions(c, 'NBlend', lerpn, 'Alpha')
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(lerpn, '', MP.MP_NORMAL)
    finish(m)

# ------------------------------------------------------------- concrete (decks, piers, barriers, pylons)
def m_concrete(name, tint, glow=0.0, painted=False):
    m = fresh(name, MAT, unreal.Material, unreal.MaterialFactoryNew())
    tuv = scaled_uv(m, 0, 0.35, -1200, 100)
    cd, cn, cr = tex(m, 'concrete_diff', tuv, -900, 0), tex(m, 'concrete_nor', tuv, -900, 250, normal=True), tex(m, 'concrete_rough', tuv, -900, 500, linear=True)
    nrm = node(m, unreal.MaterialExpressionVertexNormalWS, -1200, -300)
    c = custom(m, fn_block(f'''
float3 a = abs(N);
float2 p = (a.x > a.y ? WP.yz : WP.xz) / 100.0;
float streak = vn(float2(p.x * 2.5, p.y * 0.12)) * saturate(1 - a.z);           // monsoon water streaks
float grime = vn(p * 0.15);
float3 col = CD.rgb * float3{tint} * 2.2 * (0.8 + 0.4 * grime) * (1 - 0.45 * streak);
{"col = lerp(col, float3(0.85, 0.84, 0.8), 0.45) * (1 - 0.35 * streak);" if painted else ""}
Rough = saturate(CR.r * lerp(1.0, 0.55, Night * 0.5));
Emi = float3(1.0, 0.72, 0.38) * {glow} * Night * saturate(1 - a.z) * (0.6 + 0.4 * grime);
return col;
'''), [('N', nrm, ''), ('WP', world_pos(m), ''), ('Night', night(m), ''), ('CD', cd, 'RGB'), ('CR', cr, 'RGB')], [('Rough', F1), ('Emi', F3)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(c, 'Emi', MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(cn, 'RGB', MP.MP_NORMAL)
    finish(m)

# ------------------------------------------------------------- ground
def m_ground():
    m = fresh('M_Ground', MAT, unreal.Material, unreal.MaterialFactoryNew())
    guv = scaled_uv(m, 0, 0.12, -1200, 100)
    gd, gn = tex(m, 'grass_diff', guv, -900, 0), tex(m, 'grass_nor', guv, -900, 250, normal=True)
    cuv = scaled_uv(m, 0, 0.2, -1200, 400)
    cd = tex(m, 'concrete_diff', cuv, -900, 500)
    c = custom(m, fn_block('''
float2 p = WP.xy / 100.0;
float m = smoothstep(0.45, 0.6, vn(p * 0.02) * 0.7 + vn(p * 0.1) * 0.3);
Rough = 0.92;
return lerp(CD.rgb * float3(0.55, 0.5, 0.45), GD.rgb * float3(0.6, 0.7, 0.45), m);         // dusty urban ground / maidan grass
'''), [('WP', world_pos(m), ''), ('GD', gd, 'RGB'), ('CD', cd, 'RGB')], [('Rough', F1)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(gn, 'RGB', MP.MP_NORMAL)
    finish(m)

# ------------------------------------------------------------- buildings: Mumbai facades
def m_building():
    m = fresh('M_BuildingOSM', MAT, unreal.Material, unreal.MaterialFactoryNew())
    nrm = node(m, unreal.MaterialExpressionVertexNormalWS, -1200, -300)
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -1200, -200, coordinate_index=0)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1200, 450)
    tuv = scaled_uv(m, 0, 0.3, -1200, 650)
    cd = tex(m, 'concrete_diff', tuv, -900, 650)
    c = custom(m, fn_block('''
float roof = step(0.6, abs(N.z));
float seed = VC.r, tall = VC.g;
float2 p = float2(UV.x, 1.0 - UV.y);
// Mumbai palette: whitewash, cream, salmon, sea-green, pale blue, grey concrete; towers mostly glass/grey.
float k = frac(seed * 7.13);
float3 paint = k < 0.25 ? float3(0.82, 0.8, 0.74) : k < 0.42 ? float3(0.86, 0.78, 0.6) : k < 0.55 ? float3(0.82, 0.62, 0.52)
             : k < 0.66 ? float3(0.55, 0.72, 0.66) : k < 0.76 ? float3(0.62, 0.72, 0.82) : float3(0.52, 0.52, 0.5);
bool glassTower = tall > 0.25 && frac(seed * 3.1) < 0.6;
float2 cell = float2(lerp(2.4, 4.0, frac(seed * 3.7)), 3.1);
float2 id = floor(p / cell), f = frac(p / cell);
float frameW = glassTower ? 0.04 : 0.2;
float win = step(frameW, f.x) * step(f.x, 1 - frameW) * step(0.28, f.y) * step(f.y, 0.82) * (1 - roof) * step(3.4, p.y);
float sill = step(0.18, f.y) * step(f.y, 0.26) * step(0.12, f.x) * step(f.x, 0.88) * (1 - roof) * step(3.4, p.y) * (glassTower ? 0 : 1);
float h = h21(id + seed * 173.0);
float ac = (glassTower ? 0 : 1) * step(0.78, h) * step(0.84, f.x) * step(0.36, f.y) * step(f.y, 0.62) * (1 - roof) * step(3.4, p.y);   // window AC units
float floorOn = step(0.3, h21(float2(id.y, seed * 91.0)));
float lit = step(0.56 - 0.15 * tall, h) * floorOn * win;
float3 light = lerp(lerp(float3(1.0, 0.66, 0.36), float3(1.0, 0.86, 0.64), frac(h * 13.1)), float3(0.78, 0.9, 1.0), step(0.72, frac(h * 7.3)));
float stain = vn(float2(p.x * 1.2, p.y * 0.08 + seed * 9)) * saturate(1 - p.y / 60.0 + 0.3);  // black monsoon mould, worse low down
float3 wall = paint * CD.rgb * 2.0 * (1 - 0.55 * stain * (glassTower ? 0.2 : 1));
if (glassTower) wall = lerp(float3(0.3, 0.36, 0.4), float3(0.55, 0.57, 0.6), frac(seed * 5.0));
float3 glass = glassTower ? float3(0.06, 0.09, 0.12) : float3(0.03, 0.035, 0.04);
float shop = (1 - roof) * step(p.y, 3.3) * step(0.08, frac(p.x / 5.0)) * step(frac(p.x / 5.0), 0.92);
float3 col = lerp(wall, glass, win * 0.92);
col = lerp(col, float3(0.62, 0.62, 0.6), sill * 0.8);
col = lerp(col, float3(0.75, 0.75, 0.72), ac);
col = lerp(col, float3(0.08, 0.08, 0.08), shop * 0.7);
Rough = lerp(lerp(0.9, 0.35, glassTower ? 1 : 0), 0.08, win);
float signHue = frac(seed * 17.0 + floor(p.x / 5.0) * 0.37);
float3 sign = signHue < 0.3 ? float3(1.0, 0.75, 0.45) : signHue < 0.5 ? float3(0.9, 0.95, 1.0) : signHue < 0.7 ? float3(1.0, 0.3, 0.2) : float3(0.3, 1.0, 0.5);
Emi = light * lit * Night * (0.12 + 0.55 * frac(h * 3.1) * frac(h * 3.1))
    + sign * shop * Night * 0.5 * step(0.35, frac(seed * 31.0 + floor(p.x / 5.0) * 0.61));
return col * (roof > 0 ? 0.42 : 1);
'''), [('N', nrm, ''), ('UV', uv, ''), ('VC', vc, ''), ('Night', night(m), ''), ('CD', cd, 'RGB')], [('Rough', F1), ('Emi', F3)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(c, 'Emi', MP.MP_EMISSIVE_COLOR)
    finish(m)

m_road()
m_concrete('M_Concrete', (0.42, 0.41, 0.38))
m_concrete('M_BarrierPaint', (0.5, 0.5, 0.47), painted=True)
m_concrete('M_PylonConcrete', (0.52, 0.5, 0.47), glow=1.2)
m_ground()
m_building()
unreal.log('GRAPHICS DONE')
if os.environ.get('OG_QUIT', '1') == '1':
    unreal.SystemLibrary.quit_editor()
