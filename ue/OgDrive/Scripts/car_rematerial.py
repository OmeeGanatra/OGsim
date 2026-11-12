"""Rebuild one or more cars' material instances (no mesh re-import): masters first if asked, then setup_car + car_materials.
OG_CARS=a,b,c [OG_MASTERS=1] UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/car_rematerial.py
Needs SourceArt/Cars/<car>/<car>_texstats.json (SourceArt/tools/tex_stats.py)."""
import os, ast, json, traceback
import unreal
_PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()).rstrip('/')
here = _PROJ + '/Scripts'
SRC = _PROJ + '/../SourceArt'
try:
    exec(open(f'{here}/mat_lib.py').read())          # tools, mel, eal, MAT, node(), custom(), finish(), ...
    log = unreal.log
    MP = unreal.MaterialProperty
    if os.environ.get('OG_MASTERS', '0') == '1':
        BASE = {n: unreal.load_asset(f'{MAT}/Base/{n}') for n in ('T_White', 'T_WhiteLinear', 'T_FlatNormal')}
        exec(open(f'{here}/car_masters.py').read())
    else:
        CM = {k: unreal.load_asset(f'/Game/Og/Materials/Car/{v}') for k, v in {'paint': 'M_CarPaint', 'lit': 'M_CarLit', 'masked': 'M_CarMasked', 'glass': 'M_CarGlass', 'hidden': 'M_CarHidden'}.items()}
    assert all(CM.values()), CM
    src = open(f'{here}/setup_world.py').read()
    for n in ast.parse(src).body:
        if isinstance(n, ast.FunctionDef) and n.name in {'import_texture', 'slot_key', 'rough_from_exp', 'setup_car'}:
            exec(ast.get_source_segment(src, n))
    os.environ['OG_QUIT'] = '0'; os.environ.setdefault('OG_SKIP_PA', '1')
    # Gauge needle parts (SourceArt/tools/car_needles.py) that are not imported yet, or all of them with OG_REIMPORT_PARTS=1. The classic FBX
    # importer needs the editor's UI and asserts in a commandlet, so these small parts go through Interchange with its
    # defaults (the FBX is already in centimetres, +X forward, +Z up).
    for car in [c for c in os.environ.get('OG_CARS', '').split(',') if c]:
        d = f'{SRC}/Cars/{car}'
        new = []
        for fbx in sorted(x for x in os.listdir(d) if x.startswith(f'SM_{car}_needle_') and x.endswith('.fbx')):   # needles only: they are exported at the scale Interchange expects
            stem = fbx[:-4]
            if not eal.does_asset_exist(f'/Game/Og/Cars/{car}/Parts/{stem}') or os.environ.get('OG_REIMPORT_PARTS', '0') == '1':
                if eal.does_asset_exist(f'/Game/Og/Cars/{car}/Parts/{stem}'): eal.delete_asset(f'/Game/Og/Cars/{car}/Parts/{stem}')
                t = unreal.AssetImportTask()
                t.filename = f'{d}/{fbx}'; t.destination_path = f'/Game/Og/Cars/{car}/Parts'; t.automated = True; t.save = True; t.replace_existing = True
                new.append(t)
        if new:
            tools.import_asset_tasks(new)
            for t in new:
                stem = os.path.splitext(os.path.basename(t.filename))[0]
                sm = unreal.load_asset(f'/Game/Og/Cars/{car}/Parts/{stem}')
                if isinstance(sm, unreal.StaticMesh):
                    unreal.EditorStaticMeshLibrary.remove_collisions(sm); eal.save_loaded_asset(sm)
                    bb = sm.get_bounding_box()
                    unreal.log_warning(f'REMAT PART {stem} bounds min {bb.min} max {bb.max}')
                else: unreal.log_error(f'REMAT part {stem} did not import as a static mesh: {sm}')
            unreal.log(f'REMAT {car}: imported parts {[os.path.basename(t.filename) for t in new]}')
        setup_car(car)
        os.environ['OG_CAR'] = car
        exec(open(f'{here}/car_materials.py').read())
        eal.save_directory(f'/Game/Og/Cars/{car}', only_if_is_dirty=True, recursive=True)
        unreal.log(f'REMAT DONE {car}')
except Exception:
    unreal.log_error('REMAT FAILED ' + traceback.format_exc())
