"""Tyre-smoke and skid-mark materials.  UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/make_fx_materials.py"""
import unreal
mel = unreal.MaterialEditingLibrary; eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools(); MP = unreal.MaterialProperty

def fresh(name):
    full = f'/Game/Og/Materials/FX/{name}'
    if eal.does_asset_exist(full):
        m = unreal.load_asset(full); mel.delete_all_material_expressions(m)   # rebuilt in place: the game and the lamp materials keep their reference
    else:
        m = tools.create_asset(name, '/Game/Og/Materials/FX', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    return m

def node(m, cls, x, y, **props):
    n = mel.create_material_expression(m, cls, x, y)
    for k, v in props.items(): n.set_editor_property(k, v)
    return n

def soft(m, code):
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    c = node(m, unreal.MaterialExpressionCustom, -650, 0, code=code, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    inp = unreal.CustomInput(); inp.set_editor_property('input_name', 'UV')
    c.set_editor_property('inputs', [inp])
    mel.connect_material_expressions(uv, '', c, 'UV')
    return c

# Smoke: soft round puff, lit by the scene so it darkens at night; Opacity and Color are driven per puff from the game.
m = fresh('M_Smoke')
m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
m.set_editor_property('two_sided', True)
m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
a = soft(m, 'float2 p = UV * 2 - 1; float d = saturate(1 - dot(p, p)); float n = 0.75 + 0.25 * sin(p.x * 9 + p.y * 7) * sin(p.y * 11 - p.x * 5); return d * d * n;')
op = node(m, unreal.MaterialExpressionScalarParameter, -650, 250, parameter_name='Opacity', default_value=0.3)
mul = node(m, unreal.MaterialExpressionMultiply, -350, 120)
mel.connect_material_expressions(a, '', mul, 'A'); mel.connect_material_expressions(op, '', mul, 'B')
mel.connect_material_property(mul, '', MP.MP_OPACITY)
# Color: tyre smoke by default; the game sets it per puff (white radiator steam, dark oil smoke).
col = node(m, unreal.MaterialExpressionVectorParameter, -350, -150, parameter_name='Color', default_value=unreal.LinearColor(0.82, 0.82, 0.84, 1))
mel.connect_material_property(col, 'RGB', MP.MP_BASE_COLOR)
mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -350, 320, r=1.0), '', MP.MP_ROUGHNESS)
mel.recompile_material(m); eal.save_loaded_asset(m)

# Skid mark: dark rubber strip, soft at the edges.
m = fresh('M_Skid')
m.set_editor_property('used_with_instanced_static_meshes', True)
m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
a = soft(m, 'float e = saturate(1 - abs(UV.y * 2 - 1)); return saturate(e * 3) * 0.62;')
mel.connect_material_property(a, '', MP.MP_OPACITY)
mel.connect_material_property(node(m, unreal.MaterialExpressionConstant3Vector, -350, -150, constant=unreal.LinearColor(0.012, 0.012, 0.012, 1)), '', MP.MP_EMISSIVE_COLOR)
mel.recompile_material(m); eal.save_loaded_asset(m)
unreal.log('FX materials done')
