"""Interface sounds (UI/audio/*.wav -> /Game/Og/UI) and the glowing lamp materials traffic uses for brake lights and
indicators.  UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/import_ui.py"""
import os, unreal
_PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()).rstrip('/')
mel = unreal.MaterialEditingLibrary; eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools(); MP = unreal.MaterialProperty

src = f'{_PROJ}/UI/audio'
files = sorted(f for f in os.listdir(src) if f.endswith('.wav'))
tasks = []
for f in files:
    t = unreal.AssetImportTask(); t.filename = f'{src}/{f}'; t.destination_path = '/Game/Og/UI'; t.automated = True; t.replace_existing = True; t.save = True
    tasks.append(t)
tools.import_asset_tasks(tasks)
unreal.log(f'UI audio imported {sum(1 for f in files if eal.does_asset_exist("/Game/Og/UI/" + f[:-4]))}/{len(files)}')

for name, rgb in (('M_LampRed', (1.0, 0.03, 0.02)), ('M_LampAmber', (1.0, 0.45, 0.02))):
    full = f'/Game/Og/Materials/FX/{name}'
    if eal.does_asset_exist(full): eal.delete_asset(full)
    m = tools.create_asset(name, '/Game/Og/Materials/FX', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    c = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -350, 0)
    c.set_editor_property('constant', unreal.LinearColor(rgb[0] * 28, rgb[1] * 28, rgb[2] * 28, 1))
    mel.connect_material_property(c, '', MP.MP_EMISSIVE_COLOR)
    mel.recompile_material(m); eal.save_loaded_asset(m)
unreal.log('UI import done')
