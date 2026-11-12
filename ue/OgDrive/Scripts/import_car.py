"""Import one converted AC car and build its materials, without regenerating the world.
OG_CAR=<car> UnrealEditor OgNH.uproject -ExecutePythonScript="Scripts/import_car.py"
"""
import os, ast, json
import unreal
_PROJ = __import__('unreal').Paths.convert_relative_path_to_full(__import__('unreal').Paths.project_dir()).rstrip('/')   # project folder
here = (_PROJ + '/Scripts')
car = os.environ.get('OG_CAR', 'nohesi_bmw_m340i_manhart_hjckd')
os.environ['OG_CARS'] = car; os.environ['OG_ROAD'] = '0'; os.environ['OG_QUIT'] = '0'; os.environ['OG_CAR'] = car
try:
    exec(open(f'{here}/import_assets.py').read())
    SRC = (_PROJ + '/../SourceArt')
    mel = unreal.MaterialEditingLibrary; eal = unreal.EditorAssetLibrary
    src = open(f'{here}/setup_world.py').read()
    want = {'fresh', 'import_texture', 'slot_key', 'rough_from_exp', 'setup_car'}
    for n in ast.parse(src).body:
        if isinstance(n, ast.FunctionDef) and n.name in want:
            exec(ast.get_source_segment(src, n))
    CM = {k: unreal.load_asset(f'/Game/Og/Materials/Car/{v}') for k, v in {'paint': 'M_CarPaint', 'lit': 'M_CarLit', 'masked': 'M_CarMasked', 'glass': 'M_CarGlass', 'hidden': 'M_CarHidden'}.items()}
    assert all(CM.values()), CM
    setup_car(car)
    exec(open(f'{here}/car_materials.py').read())
    eal.save_directory(f'/Game/Og/Cars/{car}', only_if_is_dirty=False, recursive=True)
    unreal.log('IMPORTCAR DONE')
except Exception:
    import traceback
    unreal.log_error('IMPORTCAR FAILED ' + traceback.format_exc())
unreal.SystemLibrary.quit_editor()
