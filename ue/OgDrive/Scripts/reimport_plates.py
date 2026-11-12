"""Re-import edited car textures in place (same asset, same references).
OG_TEX="dsr_bmw_m135i:licenseplate,licenseplate_1"  UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/reimport_plates.py"""
import os, unreal
proj = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()).rstrip('/')
tools = unreal.AssetToolsHelpers.get_asset_tools(); eal = unreal.EditorAssetLibrary
for part in os.environ.get('OG_TEX', 'dsr_bmw_m135i:licenseplate,licenseplate_1').split(';'):
    car, names = part.split(':')
    for n in names.split(','):
        t = unreal.AssetImportTask()
        t.filename = f'{proj}/../SourceArt/Cars/{car}/textures_png/{n}.png'; t.destination_path = f'/Game/Og/Cars/{car}/Textures'
        t.automated = True; t.save = True; t.replace_existing = True
        tools.import_asset_tasks([t])
        unreal.log_warning(f'REPLATE {car}/{n}: {"ok" if eal.does_asset_exist(f"/Game/Og/Cars/{car}/Textures/{n}") else "MISSING"}')
