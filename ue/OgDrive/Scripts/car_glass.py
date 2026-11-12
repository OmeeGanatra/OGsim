"""OBSOLETE: M_CarGlass now clears by itself when the camera is inside the car (see car_masters.py). Running this makes the
glass invisible from outside. Kept for reference only.
Old purpose: make a car's glass clear enough to drive from the cockpit (the import default is tinted for exterior shots).
OG_CAR=<car> UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/car_glass.py"""
import os, unreal
car = os.environ.get('OG_CAR', 'gbe_bmw_f10_m5_fbo')
mel = unreal.MaterialEditingLibrary
n = 0
for path in unreal.EditorAssetLibrary.list_assets(f'/Game/Og/Cars/{car}/Materials', recursive=False):
    mi = unreal.load_asset(path)
    if not isinstance(mi, unreal.MaterialInstanceConstant): continue
    name = mi.get_name().lower()
    parent = mi.get_editor_property('parent')
    if parent and parent.get_name() == 'M_CarGlass':
        mel.set_material_instance_scalar_parameter_value(mi, 'Opacity', 0.07 if ('int' in name or 'wind' in name or 'glass' in name) else 0.12)
        unreal.EditorAssetLibrary.save_loaded_asset(mi); n += 1
        unreal.log(f'GLASS {mi.get_name()}')
unreal.log(f'GLASS cleared {n} materials')
