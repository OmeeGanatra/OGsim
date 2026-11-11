"""Import a car's engine recordings and effects (SourceArt/Cars/<car>/audio, listed in <car>_sound.json).
OG_CAR=<car> UnrealEditor OgNH.uproject -run=pythonscript -script=Scripts/import_car_audio.py"""
import os, json, unreal
car = os.environ.get('OG_CAR', 'nohesi_bmw_m340i_manhart_hjckd')
_PROJ = __import__('unreal').Paths.convert_relative_path_to_full(__import__('unreal').Paths.project_dir()).rstrip('/')   # project folder
D = (_PROJ + f'/../SourceArt/Cars/{car}')
J = json.load(open(f'{D}/{car}_sound.json'))
loops = {l['asset'] for v in J['on'] for l in v} | {l['asset'] for l in J['off']} | {J.get(k) for k in ('wind', 'skid', 'turbo', 'whine', 'horn')}
dest = f'/Game/Og/Cars/{car}/Audio'
files = sorted(f for f in os.listdir(f'{D}/audio') if f.endswith('.wav'))
tasks = []
for f in files:
    t = unreal.AssetImportTask(); t.filename = f'{D}/audio/{f}'; t.destination_path = dest; t.automated = True; t.replace_existing = True; t.save = False
    tasks.append(t)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
n = 0
for f in files:
    sw = unreal.load_asset(f'{dest}/{f[:-4]}')
    if not sw: unreal.log_warning(f'AUDIO failed {f}'); continue
    sw.set_editor_property('looping', f[:-4] in loops)
    unreal.EditorAssetLibrary.save_loaded_asset(sw); n += 1
unreal.log(f'AUDIO imported {n}/{len(files)} for {car}')
