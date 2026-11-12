"""Replace the FBX importer's default physics asset with the single-convex-hull vehicle one.
UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/rebuild_car_physics.py   (env OG_CAR)
"""
import os, unreal
car = os.environ.get('OG_CAR', 'bmw_m4_gt3')
eal = unreal.EditorAssetLibrary
root = f'/Game/Og/Cars/{car}'
sk = unreal.load_asset(f'{root}/SK_{car}')
sk.set_editor_property('physics_asset', None)
old = f'{root}/SK_{car}_PhysicsAsset'
if eal.does_asset_exist(old):
    unreal.log(f'REPA delete old: {eal.delete_asset(old)}')
pa = unreal.OgEditorLib.create_vehicle_physics_asset(sk)
unreal.log(f'REPA {car}: {pa.get_path_name() if pa else None} mesh pa={sk.get_editor_property("physics_asset")}')
