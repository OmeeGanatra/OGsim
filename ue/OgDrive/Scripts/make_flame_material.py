"""Exhaust flame material.  UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/make_flame_material.py
A stretched, flickering tongue of fire on a quad: U runs from the tailpipe (0) to the tip (1). Unlit and additive, so
it glows by day and night. The game sets Color, Opacity and Seed on each flame."""
import unreal
mel = unreal.MaterialEditingLibrary; eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools(); MP = unreal.MaterialProperty
name, folder = 'M_Flame', '/Game/Og/Materials/FX'
full = f'{folder}/{name}'
if eal.does_asset_exist(full):
    m = unreal.load_asset(full); mel.delete_all_material_expressions(m)
else:
    m = tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
m.set_editor_property('two_sided', True)
def node(cls, x, y, **props):
    n = mel.create_material_expression(m, cls, x, y)
    for k, v in props.items(): n.set_editor_property(k, v)
    return n
uv = node(unreal.MaterialExpressionTextureCoordinate, -1100, 0)
seed = node(unreal.MaterialExpressionScalarParameter, -1100, 200, parameter_name='Seed', default_value=0.0)
rnd = node(unreal.MaterialExpressionScalarParameter, -1100, 350, parameter_name='Round', default_value=0.0)   # 1 = a round glow (the flame seen end-on)
c = node(unreal.MaterialExpressionCustom, -800, 0, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, code='''
float2 rp = UV * 2 - 1; float rr = dot(rp, rp);
if (Round > 0.5) return float3(exp(-rr * 3.5) * (0.8 + 0.2 * sin(Seed * 61)) * saturate(1 - rr), exp(-rr * 11.0), 0.3);
float x = UV.x, y = UV.y * 2 - 1;
float wob = sin(x * 9 + Seed * 37) * 0.18 * x + sin(x * 23 - Seed * 91) * 0.08 * x;      // the tongue wanders towards the tip
float w = lerp(0.55, 0.16, x) * (0.8 + 0.2 * sin(Seed * 53 + x * 5));                       // and narrows
float body = exp(-pow((y - wob) / max(w, 0.02), 2));
float along = smoothstep(0.0, 0.06, x) * pow(saturate(1 - x), 1.3);
float core = exp(-pow((y - wob) / max(w * 0.4, 0.01), 2)) * pow(saturate(1 - x * 1.6), 2);
float tear = 0.75 + 0.25 * sin(x * 41 + Seed * 17) * sin(y * 13 + Seed * 7);                // broken, not a smooth blob
float a = body * along * tear;
return float3(a, core, x);''')
i1 = unreal.CustomInput(); i1.set_editor_property('input_name', 'UV')
i2 = unreal.CustomInput(); i2.set_editor_property('input_name', 'Seed')
i3 = unreal.CustomInput(); i3.set_editor_property('input_name', 'Round')
c.set_editor_property('inputs', [i1, i2, i3])
mel.connect_material_expressions(uv, '', c, 'UV'); mel.connect_material_expressions(seed, '', c, 'Seed'); mel.connect_material_expressions(rnd, '', c, 'Round')
col = node(unreal.MaterialExpressionVectorParameter, -800, 300, parameter_name='Color', default_value=unreal.LinearColor(1.0, 0.42, 0.08, 1))
op = node(unreal.MaterialExpressionScalarParameter, -800, 500, parameter_name='Opacity', default_value=1.0)
f = node(unreal.MaterialExpressionCustom, -450, 100, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, code='''
// body in the flame colour, a hotter near-white core by the pipe, a blue fringe right at the lip
float3 hot = lerp(Col.rgb, float3(1.0, 0.92, 0.75), saturate(S.y * 1.2));
float3 lip = float3(0.25, 0.45, 1.0) * saturate(1 - S.z * 7) * S.x;
return (hot * S.x * 9.0 + lip * 5.0) * Op;''')
j1 = unreal.CustomInput(); j1.set_editor_property('input_name', 'S')
j2 = unreal.CustomInput(); j2.set_editor_property('input_name', 'Col')
j3 = unreal.CustomInput(); j3.set_editor_property('input_name', 'Op')
f.set_editor_property('inputs', [j1, j2, j3])
mel.connect_material_expressions(c, '', f, 'S'); mel.connect_material_expressions(col, '', f, 'Col'); mel.connect_material_expressions(op, '', f, 'Op')
mel.connect_material_property(f, '', MP.MP_EMISSIVE_COLOR)
mel.recompile_material(m); eal.save_loaded_asset(m)
unreal.log('M_Flame done')
