"""Headless asset import for OgSim.

UnrealEditor OgSim.uproject -ExecutePythonScript="Scripts/import_assets.py" (full editor: skeletal import needs Slate)
Options come from env OG_CARS=<car>,<car> and OG_ROAD=0/1. The editor quits when done.
Road kit FBX -> /Game/Og/RoadKit, cars -> /Game/Og/Cars/<car>/ (body skeletal mesh + physics asset, 4 wheel static meshes).
"""
import os, sys, json
import unreal

_PROJ = __import__('unreal').Paths.convert_relative_path_to_full(__import__('unreal').Paths.project_dir()).rstrip('/')   # project folder
SRC = (_PROJ + '/../SourceArt')
CARS = [c for c in os.environ.get('OG_CARS', 'bmw_m3_e92_procharged_prvvy').split(',') if c]
DO_ROAD = os.environ.get('OG_ROAD', '1') == '1'

tools = unreal.AssetToolsHelpers.get_asset_tools()
log = unreal.log


def setp(obj, name, value):
    try:
        obj.set_editor_property(name, value)
    except Exception as e:
        unreal.log_warning(f'import option {name} not set: {e}')


def fbx_task(path, dest, skeletal=False, name=None, scale=100.0):
    """scale: road kit FBX is in metres (x100); car FBX is already in centimetres (x1)."""
    ui = unreal.FbxImportUI()
    setp(ui, 'import_materials', False)
    setp(ui, 'import_textures', False)
    setp(ui, 'import_animations', False)
    setp(ui, 'automated_import_should_detect_type', False)
    if skeletal:
        setp(ui, 'import_as_skeletal', True)
        setp(ui, 'mesh_type_to_import', unreal.FBXImportType.FBXIT_SKELETAL_MESH)
        setp(ui, 'create_physics_asset', True)
        setp(ui.skeletal_mesh_import_data, 'import_morph_targets', False)
        setp(ui.skeletal_mesh_import_data, 'convert_scene', True)
        setp(ui.skeletal_mesh_import_data, 'import_uniform_scale', scale)
        setp(ui.skeletal_mesh_import_data, 'normal_import_method', unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    else:
        setp(ui, 'mesh_type_to_import', unreal.FBXImportType.FBXIT_STATIC_MESH)
        setp(ui.static_mesh_import_data, 'combine_meshes', True)
        setp(ui.static_mesh_import_data, 'generate_lightmap_u_vs', False)
        setp(ui.static_mesh_import_data, 'auto_generate_collision', True)
        setp(ui.static_mesh_import_data, 'convert_scene', True)
        setp(ui.static_mesh_import_data, 'import_uniform_scale', scale)
        setp(ui.static_mesh_import_data, 'normal_import_method', unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    t = unreal.AssetImportTask()
    t.filename = path; t.destination_path = dest; t.automated = True; t.save = True; t.replace_existing = True
    if name: t.destination_name = name
    t.options = ui
    return t


# Use the classic FBX importer so the FbxImportUI options above apply.
for cvar in ('Interchange.FeatureFlags.Import.FBX', 'Interchange.FeatureFlags.Import.FBX.ToLevel'):
    unreal.SystemLibrary.execute_console_command(None, f'{cvar} 0')

tasks = []
if DO_ROAD:
    kit = f'{SRC}/RoadKit'
    tasks += [fbx_task(f'{kit}/{f}', '/Game/Og/RoadKit') for f in sorted(os.listdir(kit)) if f.endswith('.fbx')]
for car in CARS:
    d = f'{SRC}/Cars/{car}'
    tasks.append(fbx_task(f'{d}/SK_{car}.fbx', f'/Game/Og/Cars/{car}', skeletal=True, scale=1.0))
    for w in ('fl', 'fr', 'rl', 'rr'):
        tasks.append(fbx_task(f'{d}/SM_{car}_wheel_{w}.fbx', f'/Game/Og/Cars/{car}/Wheels', scale=1.0))
    for fbx in sorted(x for x in os.listdir(d) if x.startswith(f'SM_{car}_') and x.endswith('.fbx') and '_wheel_' not in x and '_needle_' not in x):   # optional separately moving / lit parts: steer, brake, head (needle_* are imported by car_rematerial.py)
        tasks.append(fbx_task(f'{d}/{fbx}', f'/Game/Og/Cars/{car}/Parts', scale=1.0))

# Re-importing over an existing asset reuses its stored import settings (scale included): start clean.
for t in tasks:
    stem = t.destination_name or os.path.splitext(os.path.basename(t.filename))[0]
    for suffix in ('', '_Skeleton', '_PhysicsAsset'):
        path = f'{t.destination_path}/{stem}{suffix}'
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            unreal.EditorAssetLibrary.delete_asset(path)
tools.import_asset_tasks(tasks)
for t in tasks:
    log(f'IMPORTED {os.path.basename(t.filename)} -> {list(t.imported_object_paths)}')

# Wheels are visual only: no collision against the road (Chaos does the wheel raycasts).
for car in CARS:
    for path in [f'/Game/Og/Cars/{car}/Wheels/SM_{car}_wheel_{w}' for w in ('fl', 'fr', 'rl', 'rr')] + [f'/Game/Og/Cars/{car}/Parts/SM_{car}_{p}' for p in ('steer', 'brake', 'head')]:
        sm = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
        if sm:
            unreal.EditorStaticMeshLibrary.remove_collisions(sm)
            unreal.EditorAssetLibrary.save_loaded_asset(sm)
# Dependent assets (skeleton, physics asset, materials, textures) are created unsaved: save everything.
unreal.EditorAssetLibrary.save_directory("/Game/Og/Cars", only_if_is_dirty=False, recursive=True)
for p in unreal.EditorAssetLibrary.list_assets('/Game/Og', recursive=True):
    log(f'ASSET {p}')
log('IMPORT DONE')
if os.environ.get('OG_QUIT', '1') == '1':
    unreal.SystemLibrary.quit_editor()
