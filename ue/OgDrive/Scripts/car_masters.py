"""The four master materials every converted car uses: M_CarPaint, M_CarLit, M_CarMasked, M_CarGlass.

exec()d by setup_world.py (after mat_lib.py), or run on its own to rebuild just these in place:
  UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/car_masters.py

Parameters (all instances):
  BaseTex, Color (multiplies it), Tint (set by the game: paint colour)
  DetailTex, DetailScale, UseDetail   Assetto Corsa "multimap" detail: shows where BaseTex alpha is 0 (paint colour, leather, carbon)
  MapsTex, RoughLow, RoughHigh, Metallic, NormalTex
  Emissive       always on (the game drives it: brake lamps, headlamps)
  EmissiveNight  only when the world is dark (dials, tail lamps)
  EmissiveTint   colour of the glow (red for clear-lens brake lamps)
Paint only:  ClearCoat, ClearCoatRoughness. A Tint other than white REPLACES the factory colour instead of multiplying it.
Glass only:  Opacity (looking straight through), AlphaUse (how much BaseTex alpha adds), and it turns mirror-like at
             grazing angles and clears when the camera is inside the car.

Damage (all four masters; set by the game on dynamic instances of the BODY mesh, never on the wheels):
  Dent0..Dent7        xyz = impact point in car space, cm (X forward, Y right, Z up, origin = the body component's
                      origin = the actor), w = radius in cm. Radius 0 = unused.
  DentDir0..DentDir7  xyz = direction the metal is pushed, car space (need not be unit length), w = depth in cm.
                      Vertices inside the radius move along it with a smooth falloff and a crumple noise; the surface
                      inside is scuffed down to primer and bare metal, loses its clear coat, and lamps there go dark.
  Shatter (glass)     0..1 crazes the whole pane; glass inside a dent crazes by itself.
  Dirt                0..1 road grime rising from the sills.
"""
import os
import unreal
if 'node' not in globals():
    _here = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()).rstrip('/') + '/Scripts'
    exec(open(f'{_here}/mat_lib.py').read())
    MP = unreal.MaterialProperty
    BASE = {n: unreal.load_asset(f'{MAT}/Base/{n}') for n in ('T_White', 'T_WhiteLinear', 'T_FlatNormal')}
    if not all(BASE.values()): BASE = base_textures()
    _standalone = True
else:
    _standalone = False


N_DENTS = 8
# 3D value noise + a cell (cracked glass) pattern, wrapped in a struct so a Custom node can declare functions.
DMG_LIB = """struct OgD {
 static float h(float3 p){ p = frac(p * 0.3183099 + 0.1); p *= 17.0; return frac(p.x * p.y * p.z * (p.x + p.y + p.z)); }
 static float n(float3 x){ float3 i = floor(x), f = frac(x); f = f*f*(3-2*f);
  return lerp(lerp(lerp(h(i), h(i+float3(1,0,0)), f.x), lerp(h(i+float3(0,1,0)), h(i+float3(1,1,0)), f.x), f.y),
              lerp(lerp(h(i+float3(0,0,1)), h(i+float3(1,0,1)), f.x), lerp(h(i+float3(0,1,1)), h(i+float3(1,1,1)), f.x), f.y), f.z); }
 static float fall(float3 lp, float4 d){ float k = saturate(1 - length(lp - d.xyz) / max(d.w, 1e-3)); return k*k*(3-2*k); }
 static float crack(float3 p){ float3 i = floor(p), f = frac(p); float d1 = 9, d2 = 9;
  for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
   float3 g = float3(x, y, z); float3 o = float3(h(i + g), h(i + g + 31.7), h(i + g + 57.3));
   float d = length(g + o - f); if (d < d1) { d2 = d1; d1 = d; } else if (d < d2) d2 = d; }
  return d2 - d1; }
};
"""
_DENT_ARGS = [f'D{i}' for i in range(N_DENTS)] + [f'R{i}' for i in range(N_DENTS)]
# Vertex stage: how far this vertex is pushed, in car space.
DENT_VS = DMG_LIB + "float3 off = 0;\n" + "".join(
    f"if (D{i}.w > 0.5 && abs(R{i}.w) > 0.01) {{ float k = OgD::fall(LP, D{i}); if (k > 0) {{ float3 dir = R{i}.xyz / max(length(R{i}.xyz), 1e-3);"
    f" float3 j = float3(OgD::n(LP * 0.21 + 7.1), OgD::n(LP * 0.21 + 13.7), OgD::n(LP * 0.21 + 29.3)) - 0.5;"
    f" off += (dir * (0.6 + 0.8 * OgD::n(LP * 0.09 + {i}.3)) + j * 0.6) * R{i}.w * k; }} }}\n" for i in range(N_DENTS)) + "return off;"
# Pixel stage: 0..1 how damaged this point is (depth of the dent it sits in, 12 cm = fully wrecked).
DENT_MASK = "float m = 0;\n" + "".join(
    f"if (D{i}.w > 0.5 && abs(R{i}.w) > 0.01) {{ float k = saturate(1 - length(LP - D{i}.xyz) / D{i}.w); m = max(m, k * (2 - k) * saturate(abs(R{i}.w) / 12.0)); }}\n" for i in range(N_DENTS)) + "return saturate(m);"
# Pixel stage: what damage and dirt do to the surface. KIND: 0 paint, 1 other opaque, 2 glass.
DMG_PS = DMG_LIB + """
float3 col = C; Rough = R; Metal = Mt; CC = Cc; CCR = Ccr; EmK = 1; Op = O; Nrm = NT;
float a = (KIND == 2) ? max(M, saturate(Sh)) : M;
if (a > 0.003) {
  if (KIND == 2) {
    // Laminated glass: a web of cracks that thickens until the pane is opaque white.
    float e = min(OgD::crack(LP * 0.16), OgD::crack(LP * 0.45 + 3.7) * 1.6);
    float web = 1 - smoothstep(0.0, 0.035 + 0.11 * a, e);
    float frost = a * a * (0.55 + 0.45 * OgD::n(LP * 0.8));
    float w = saturate(web * saturate(a * 3) + frost);
    col = lerp(col, float3(0.78, 0.82, 0.82), w); Rough = lerp(Rough, 0.85, w); Op = lerp(Op, 0.94, w);
  } else {
    float streak = OgD::n(LP * float3(0.035, 0.7, 0.7)) * 0.65 + OgD::n(LP * float3(0.12, 1.9, 1.9) + 5.0) * 0.35;   // gouges run along the car
    float bare = smoothstep(1.0 - 0.6 * a, 1.04 - 0.6 * a, streak + 0.2 * a);
    float metalK = step(0.5, OgD::n(LP * 0.05 + 11.0));
    float3 under = (KIND == 0) ? lerp(float3(0.30, 0.30, 0.28), float3(0.40, 0.41, 0.43), metalK) : col * 0.35 + 0.05;
    col = lerp(col * lerp(1.0, 0.6, a), under, bare);
    Rough = lerp(lerp(Rough, 0.6, a), (KIND == 0) ? lerp(0.75, 0.5, metalK) : 0.8, bare);
    Metal = (KIND == 0) ? lerp(Metal, metalK, bare) : Metal;
    CC = CC * (1 - saturate(a * 1.6)); CCR = lerp(CCR, 0.45, a);
    EmK = 1 - saturate(a * 2.5);
  }
  // Crumpled sheet metal catches the light on every fold: tilt the normal with the same noise that moved the vertices.
  float e0 = OgD::n(LP * 0.21 + 7.1), s = 2.2 * a;
  Nrm = normalize(float3(NT.xy + float2(OgD::n(LP * 0.21 + 7.1 + float3(0.35, 0, 0)) - e0, OgD::n(LP * 0.21 + 7.1 + float3(0, 0.35, 0.35)) - e0) * s, NT.z));
}
if (Dt > 0.003) {
  // Road film: thick along the sills, thinning upwards, thrown higher the dirtier it gets.
  float g = saturate(Dt * (1.25 - LP.z / (28.0 + 75.0 * Dt)) * (0.55 + 0.9 * OgD::n(LP * 0.07)) + Dt * 0.12 * OgD::n(LP * 0.5));
  col = lerp(col, float3(0.085, 0.072, 0.055), g * ((KIND == 2) ? 0.7 : 1.0)); Rough = lerp(Rough, 0.93, g); Metal *= 1 - g; CC *= 1 - g;
  if (KIND == 2) Op = lerp(Op, 0.9, g * 0.7);
}
return col;
"""


def car_master(name, shading=unreal.MaterialShadingModel.MSM_DEFAULT_LIT, blend=unreal.BlendMode.BLEND_OPAQUE, coat=False, glass=False):
    m = fresh(name, f'{MAT}/Car', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('shading_model', shading)
    m.set_editor_property('blend_mode', blend)
    m.set_editor_property('used_with_skeletal_mesh', True)
    m.set_editor_property('two_sided', glass)
    if glass:
        m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    S, V = unreal.MaterialExpressionScalarParameter, unreal.MaterialExpressionVectorParameter
    white = unreal.LinearColor(1, 1, 1, 1)
    base = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1500, -400, parameter_name='BaseTex', texture=BASE['T_White'])
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -2100, -150)
    dscale = node(m, S, -2100, -60, parameter_name='DetailScale', default_value=1.0)
    duv = node(m, unreal.MaterialExpressionMultiply, -1850, -120)
    mel.connect_material_expressions(uv, '', duv, 'A'); mel.connect_material_expressions(dscale, '', duv, 'B')
    detail = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1500, -150, parameter_name='DetailTex', texture=BASE['T_White'])
    mel.connect_material_expressions(duv, '', detail, 'UVs')
    use = node(m, S, -1500, 60, parameter_name='UseDetail', default_value=0.0)
    color = node(m, V, -1500, 140, parameter_name='Color', default_value=white)
    tint = node(m, V, -1500, 330, parameter_name='Tint', default_value=white)
    # Albedo before the game's tint: AC shows the detail texture wherever the diffuse texture's alpha is 0.
    alb = custom(m, 'return lerp(B, lerp(D, B, A), saturate(U)) * C;',
                 [('B', base, 'RGB'), ('A', base, 'A'), ('D', detail, 'RGB'), ('U', use, ''), ('C', color, '')], x=-1100, y=-250)
    if coat:
        # Paint: white tint = factory colour; any other tint is the new colour outright (a red tint over blue paint must be red).
        out = custom(m, 'float w = step(0.995, min(T.r, min(T.g, T.b))); return lerp(T, C, w);', [('C', alb, ''), ('T', tint, '')], x=-800, y=-250)
    else:
        out = node(m, unreal.MaterialExpressionMultiply, -800, -250)
        mel.connect_material_expressions(alb, '', out, 'A'); mel.connect_material_expressions(tint, '', out, 'B')

    maps = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1500, 520, parameter_name='MapsTex', texture=BASE['T_WhiteLinear'],
                sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    rlo = node(m, S, -1500, 720, parameter_name='RoughLow', default_value=0.3)
    rhi = node(m, S, -1500, 800, parameter_name='RoughHigh', default_value=0.6)
    lrp = node(m, unreal.MaterialExpressionLinearInterpolate, -1100, 650)
    mel.connect_material_expressions(rhi, '', lrp, 'A'); mel.connect_material_expressions(rlo, '', lrp, 'B'); mel.connect_material_expressions(maps, 'G', lrp, 'Alpha')
    metal = node(m, S, -1100, 850, parameter_name='Metallic', default_value=0.0)

    nrm = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1500, 1000, parameter_name='NormalTex', texture=BASE['T_FlatNormal'],
               sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)

    emi = node(m, S, -1500, 1200, parameter_name='Emissive', default_value=0.0)
    emn = node(m, S, -1500, 1280, parameter_name='EmissiveNight', default_value=0.0)
    emt = node(m, V, -1500, 1360, parameter_name='EmissiveTint', default_value=white)
    glow = custom(m, 'return C * T * (E + EN * N);', [('C', alb, ''), ('T', emt, ''), ('E', emi, ''), ('EN', emn, ''), ('N', night(m, -1500, 1560), '')], x=-1000, y=1250)

    one = node(m, unreal.MaterialExpressionConstant, -800, 1640, r=1.0)
    cc = node(m, S, -800, 1700, parameter_name='ClearCoat', default_value=1.0) if coat else one
    ccr = node(m, S, -800, 1770, parameter_name='ClearCoatRoughness', default_value=0.03) if coat else one
    oc = one
    if blend == unreal.BlendMode.BLEND_MASKED:
        mel.connect_material_property(base, 'A', MP.MP_OPACITY_MASK)
        m.set_editor_property('opacity_mask_clip_value', 0.35)
    if glass:
        op = node(m, S, -1500, 1900, parameter_name='Opacity', default_value=0.35)
        au = node(m, S, -1500, 1980, parameter_name='AlphaUse', default_value=1.0)
        fres = node(m, unreal.MaterialExpressionFresnel, -1500, 2060, exponent=3.5, base_reflect_fraction=0.0)
        vn_ = node(m, unreal.MaterialExpressionVertexNormalWS, -2000, 2100); sgn = node(m, unreal.MaterialExpressionTwoSidedSign, -2000, 2200)
        vnf = node(m, unreal.MaterialExpressionMultiply, -1750, 2100)   # glass is two-sided: face the normal at the viewer on back faces too
        mel.connect_material_expressions(vn_, '', vnf, 'A'); mel.connect_material_expressions(sgn, '', vnf, 'B')
        mel.connect_material_expressions(vnf, '', fres, 'Normal')   # not the pixel normal: that now depends on this opacity (damage)
        depth = node(m, unreal.MaterialExpressionPixelDepth, -1500, 2200)
        # Straight on: Opacity (or the texture's own alpha if that is more). Edge on: nearly a mirror. From inside the car
        # (surface closer than about 1.5 m to the eye): almost clear, so the cockpit view is not dimmed.
        oc = custom(m, 'float o = max(Op, A * AU); o = lerp(o, 0.93, saturate(F)); float nearK = saturate((Dp - 90.0) / 160.0); return lerp(min(o, 0.07 + 0.25 * A * AU), o, nearK);',
                    [('Op', op, ''), ('A', base, 'A'), ('AU', au, ''), ('F', fres, ''), ('Dp', depth, '')], x=-1000, y=1950, out_type=F1)
        mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -800, 2250, r=1.0), '', MP.MP_SPECULAR)
    # ---- damage and dirt (see the header). Car-space position of the undeformed surface, for both shader stages.
    wp = node(m, unreal.MaterialExpressionWorldPosition, -2600, 2500, world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    lp = node(m, unreal.MaterialExpressionTransformPosition, -2350, 2500,
              transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD, transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
    mel.connect_material_expressions(wp, '', lp, '')
    zero = unreal.LinearColor(0, 0, 0, 0)
    test = [tuple(float(v) for v in part.split(',')) for part in os.environ.get('OG_DENT_TEST', '').split(';') if part]   # "x,y,z,radius;dx,dy,dz,depth": bake one dent in as the default, to look at
    dents = []
    for i in range(N_DENTS):
        for k, pre in enumerate(('Dent', 'DentDir')):
            p = node(m, V, -2350, 2650 + (i * 2 + k) * 190, parameter_name=f'{pre}{i}', default_value=unreal.LinearColor(*test[k]) if (i == 0 and len(test) == 2) else zero)
            ap = node(m, unreal.MaterialExpressionAppendVector, -2100, 2650 + (i * 2 + k) * 190)
            mel.connect_material_expressions(p, 'RGB', ap, 'A'); mel.connect_material_expressions(p, 'A', ap, 'B')
            dents.append((('D' if k == 0 else 'R') + str(i), ap, ''))
    dents.sort(key=lambda t: (t[0][0] != 'D', int(t[0][1:])))
    off = custom(m, DENT_VS, [('LP', lp, '')] + dents, x=-1700, y=2600)
    w_off = node(m, unreal.MaterialExpressionTransform, -1400, 2600,
                 transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL, transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    mel.connect_material_expressions(off, '', w_off, '')
    mel.connect_material_property(w_off, '', MP.MP_WORLD_POSITION_OFFSET)
    mask = custom(m, DENT_MASK, [('LP', lp, '')] + dents, x=-1700, y=3100, out_type=F1)
    dirt = node(m, S, -1700, 3400, parameter_name='Dirt', default_value=0.0)
    shat = node(m, S, -1700, 3480, parameter_name='Shatter', default_value=0.0) if glass else node(m, unreal.MaterialExpressionConstant, -1700, 3480, r=0.0)
    kind = 0 if coat else 2 if glass else 1
    surf = custom(m, DMG_PS.replace('KIND', str(kind)),
                  [('LP', lp, ''), ('M', mask, ''), ('C', out, ''), ('R', lrp, ''), ('Mt', metal, ''), ('Cc', cc, ''), ('Ccr', ccr, ''), ('O', oc, ''), ('NT', nrm, 'RGB'), ('Sh', shat, ''), ('Dt', dirt, '')],
                  outputs=[('Rough', F1), ('Metal', F1), ('CC', F1), ('CCR', F1), ('EmK', F1), ('Op', F1), ('Nrm', F3)], x=-300, y=600)
    mel.connect_material_property(surf, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(surf, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(surf, 'Metal', MP.MP_METALLIC)
    mel.connect_material_property(surf, 'Nrm', MP.MP_NORMAL)
    glow2 = node(m, unreal.MaterialExpressionMultiply, -100, 1250)
    mel.connect_material_expressions(glow, '', glow2, 'A'); mel.connect_material_expressions(surf, 'EmK', glow2, 'B')
    mel.connect_material_property(glow2, '', MP.MP_EMISSIVE_COLOR)
    if coat:
        ccm = node(m, unreal.MaterialExpressionMultiply, -100, 1700); ccrm = node(m, unreal.MaterialExpressionMultiply, -100, 1800)
        mel.connect_material_expressions(surf, 'CC', ccm, 'A'); mel.connect_material_expressions(one, '', ccm, 'B')
        mel.connect_material_expressions(surf, 'CCR', ccrm, 'A'); mel.connect_material_expressions(one, '', ccrm, 'B')
        unreal.OgEditorLib.connect_clear_coat(m, ccm, ccrm)
    if glass:
        mel.connect_material_property(surf, 'Op', MP.MP_OPACITY)
    finish(m)
    return m


CM = {
    'paint': car_master('M_CarPaint', unreal.MaterialShadingModel.MSM_CLEAR_COAT, coat=True),
    'lit': car_master('M_CarLit'),
    'masked': car_master('M_CarMasked', blend=unreal.BlendMode.BLEND_MASKED),
    'glass': car_master('M_CarGlass', blend=unreal.BlendMode.BLEND_TRANSLUCENT, glass=True),
}


def car_hidden():
    """Draws nothing. Goes on body-mesh slots whose geometry the game shows as a separate moving part (gauge needles)."""
    m = fresh('M_CarHidden', f'{MAT}/Car', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('used_with_skeletal_mesh', True)
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -300, 0, r=0.0), '', MP.MP_OPACITY_MASK)
    finish(m)
    return m


CM['hidden'] = car_hidden()
if _standalone:
    unreal.log('CARMASTERS rebuilt ' + ', '.join(v.get_name() for v in CM.values() if v))
