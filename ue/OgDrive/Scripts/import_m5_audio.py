"""Import the M5's recorded engine loops and effects (SourceArt/Audio/m5, cut from the mod's sound bank).
UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/import_m5_audio.py"""
import os, unreal
_PROJ = __import__('unreal').Paths.convert_relative_path_to_full(__import__('unreal').Paths.project_dir()).rstrip('/')   # project folder
SRC = (_PROJ + '/../SourceArt/Audio/m5')
tools = unreal.AssetToolsHelpers.get_asset_tools()
files = sorted(f for f in os.listdir(SRC) if f.endswith('.wav'))
tasks = []
for f in files:
    t = unreal.AssetImportTask(); t.filename = f'{SRC}/{f}'; t.destination_path = '/Game/Og/Audio/M5'; t.automated = True; t.replace_existing = True; t.save = False
    tasks.append(t)
tools.import_asset_tasks(tasks)
n = 0
for f in files:
    name = f[:-4]
    sw = unreal.load_asset(f'/Game/Og/Audio/M5/{name}')
    if not sw: unreal.log_warning(f'AUDIO failed {name}'); continue
    sw.set_editor_property('looping', any(k in name for k in ('_on_', '_off_', 'wind', 'skid', 'turbo')))
    unreal.EditorAssetLibrary.save_loaded_asset(sw); n += 1
unreal.log(f'AUDIO imported {n}/{len(files)}')
