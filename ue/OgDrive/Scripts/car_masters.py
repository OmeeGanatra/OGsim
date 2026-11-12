"""The four master materials every converted car uses: M_CarPaint, M_CarLit, M_CarMasked, M_CarGlass.

exec()d by setup_world.py (after mat_lib.py), or run on its own to rebuild just these in place:
  UnrealEditor OgNH.uproject -run=pythonscript -script=Scripts/car_masters.py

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
"""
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
    mel.connect_material_property(out, '', MP.MP_BASE_COLOR)

    maps = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1500, 520, parameter_name='MapsTex', texture=BASE['T_WhiteLinear'],
                sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    rlo = node(m, S, -1500, 720, parameter_name='RoughLow', default_value=0.3)
    rhi = node(m, S, -1500, 800, parameter_name='RoughHigh', default_value=0.6)
    lrp = node(m, unreal.MaterialExpressionLinearInterpolate, -1100, 650)
    mel.connect_material_expressions(rhi, '', lrp, 'A'); mel.connect_material_expressions(rlo, '', lrp, 'B'); mel.connect_material_expressions(maps, 'G', lrp, 'Alpha')
    mel.connect_material_property(lrp, '', MP.MP_ROUGHNESS)
    metal = node(m, S, -1100, 850, parameter_name='Metallic', default_value=0.0)
    mel.connect_material_property(metal, '', MP.MP_METALLIC)

    nrm = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1500, 1000, parameter_name='NormalTex', texture=BASE['T_FlatNormal'],
               sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    mel.connect_material_property(nrm, 'RGB', MP.MP_NORMAL)

    emi = node(m, S, -1500, 1200, parameter_name='Emissive', default_value=0.0)
    emn = node(m, S, -1500, 1280, parameter_name='EmissiveNight', default_value=0.0)
    emt = node(m, V, -1500, 1360, parameter_name='EmissiveTint', default_value=white)
    glow = custom(m, 'return C * T * (E + EN * N);', [('C', alb, ''), ('T', emt, ''), ('E', emi, ''), ('EN', emn, ''), ('N', night(m, -1500, 1560), '')], x=-1000, y=1250)
    mel.connect_material_property(glow, '', MP.MP_EMISSIVE_COLOR)

    if coat:
        unreal.OgEditorLib.connect_clear_coat(m,
            node(m, S, -800, 1700, parameter_name='ClearCoat', default_value=1.0),
            node(m, S, -800, 1770, parameter_name='ClearCoatRoughness', default_value=0.03))
    if blend == unreal.BlendMode.BLEND_MASKED:
        mel.connect_material_property(base, 'A', MP.MP_OPACITY_MASK)
        m.set_editor_property('opacity_mask_clip_value', 0.35)
    if glass:
        op = node(m, S, -1500, 1900, parameter_name='Opacity', default_value=0.35)
        au = node(m, S, -1500, 1980, parameter_name='AlphaUse', default_value=1.0)
        fres = node(m, unreal.MaterialExpressionFresnel, -1500, 2060, exponent=3.5, base_reflect_fraction=0.0)
        depth = node(m, unreal.MaterialExpressionPixelDepth, -1500, 2200)
        # Straight on: Opacity (or the texture's own alpha if that is more). Edge on: nearly a mirror. From inside the car
        # (surface closer than about 1.5 m to the eye): almost clear, so the cockpit view is not dimmed.
        oc = custom(m, 'float o = max(Op, A * AU); o = lerp(o, 0.93, saturate(F)); float nearK = saturate((Dp - 90.0) / 160.0); return lerp(min(o, 0.07 + 0.25 * A * AU), o, nearK);',
                    [('Op', op, ''), ('A', base, 'A'), ('AU', au, ''), ('F', fres, ''), ('Dp', depth, '')], x=-1000, y=1950, out_type=F1)
        mel.connect_material_property(oc, '', MP.MP_OPACITY)
        mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -800, 2250, r=1.0), '', MP.MP_SPECULAR)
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
