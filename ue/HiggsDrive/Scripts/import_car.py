"""Import one converted AC car and build its materials, without regenerating the world.
HIGGS_CAR=<car> UnrealEditor HiggsNH.uproject -ExecutePythonScript="Scripts/import_car.py"
"""
import os, ast, json
import unreal
here = '/Users/omeeganatra/Higgs/ue/HiggsDrive/Scripts'
car = os.environ.get('HIGGS_CAR', 'nohesi_bmw_m340i_manhart_hjckd')
os.environ['HIGGS_CARS'] = car; os.environ['HIGGS_ROAD'] = '0'; os.environ['HIGGS_QUIT'] = '0'; os.environ['HIGGS_CAR'] = car
try:
    exec(open(f'{here}/import_assets.py').read())
    SRC = '/Users/omeeganatra/Higgs/ue/SourceArt'
    mel = unreal.MaterialEditingLibrary; eal = unreal.EditorAssetLibrary
    src = open(f'{here}/setup_world.py').read()
    want = {'fresh', 'import_texture', 'slot_key', 'rough_from_exp', 'setup_car'}
    for n in ast.parse(src).body:
        if isinstance(n, ast.FunctionDef) and n.name in want:
            exec(ast.get_source_segment(src, n))
    CM = {k: unreal.load_asset(f'/Game/Higgs/Materials/Car/{v}') for k, v in {'paint': 'M_CarPaint', 'lit': 'M_CarLit', 'masked': 'M_CarMasked', 'glass': 'M_CarGlass'}.items()}
    assert all(CM.values()), CM
    setup_car(car)
    exec(open(f'{here}/car_materials.py').read())
    eal.save_directory(f'/Game/Higgs/Cars/{car}', only_if_is_dirty=False, recursive=True)
    unreal.log('IMPORTCAR DONE')
except Exception:
    import traceback
    unreal.log_error('IMPORTCAR FAILED ' + traceback.format_exc())
unreal.SystemLibrary.quit_editor()
