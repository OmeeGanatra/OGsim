"""Tune the converted AC car's material instances toward real-world PBR values."""
import os, unreal
mel = unreal.MaterialEditingLibrary
CAR = os.environ.get('HIGGS_CAR', 'bmw_m3_e92_procharged_prvvy')
root = f'/Game/Higgs/Cars/{CAR}/Materials'
paint = unreal.load_asset('/Game/Higgs/Materials/Car/M_CarPaint')
lit = unreal.load_asset('/Game/Higgs/Materials/Car/M_CarLit')
def setp(mi, k, v): mel.set_material_instance_scalar_parameter_value(mi, k, v)
n = 0
for path in unreal.EditorAssetLibrary.list_assets(root, recursive=False):
    mi = unreal.load_asset(path)
    if not isinstance(mi, unreal.MaterialInstanceConstant): continue
    name = mi.get_name().lower().split('__')[-1]
    if 'chassis' in name and 'glass' not in name:
        mel.set_material_instance_parent(mi, paint)
        setp(mi, 'Metallic', 0.12); setp(mi, 'RoughLow', 0.1); setp(mi, 'RoughHigh', 0.2)   # solid paint under a glossy clear coat
        setp(mi, 'ClearCoat', 1.0); setp(mi, 'ClearCoatRoughness', 0.015)
    elif 'glass' in name or 'vetro' in name:
        setp(mi, 'Opacity', 0.28 if 'int' not in name else 0.35)
        setp(mi, 'RoughLow', 0.01); setp(mi, 'RoughHigh', 0.03)
    elif 'mirror' in name:
        setp(mi, 'Metallic', 1.0); setp(mi, 'RoughLow', 0.02); setp(mi, 'RoughHigh', 0.05)
    elif 'chrome' in name or 'exhaust' in name or name.startswith('metal'):
        setp(mi, 'Metallic', 1.0); setp(mi, 'RoughLow', 0.05); setp(mi, 'RoughHigh', 0.12)
    elif 'carbon' in name:
        setp(mi, 'Metallic', 0.15); setp(mi, 'RoughLow', 0.18); setp(mi, 'RoughHigh', 0.3)
    elif 'tyre' in name or 'tire' in name or 'rubber' in name:
        setp(mi, 'Metallic', 0.0); setp(mi, 'RoughLow', 0.82); setp(mi, 'RoughHigh', 0.95)
    elif 'light' in name and 'rpm' not in name:
        setp(mi, 'Emissive', 6.0); setp(mi, 'RoughLow', 0.05); setp(mi, 'RoughHigh', 0.1)
    elif 'bbs' in name or 'rim' in name:
        setp(mi, 'Metallic', 0.9); setp(mi, 'RoughLow', 0.18); setp(mi, 'RoughHigh', 0.3)
    else:
        continue
    unreal.EditorAssetLibrary.save_loaded_asset(mi); n += 1
unreal.log(f'CARMAT tuned {n} materials')
if os.environ.get('HIGGS_QUIT', '1') == '1': unreal.SystemLibrary.quit_editor()
