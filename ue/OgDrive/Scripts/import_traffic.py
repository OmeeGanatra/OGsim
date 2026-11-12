"""Traffic vehicles: SourceArt/Traffic/SM_*.fbx -> /Game/Og/Traffic, with materials, LODs and a box collision.

UnrealEditor OgSim.uproject -ExecutePythonScript="Scripts/import_traffic.py" -stdout   (full editor: the FBX importer needs Slate; OG_TRAFFIC=Name,Name to do only some)
The FBX come from SourceArt/tools/traffic_from_cars.py (the converted cars, cut down) and traffic_models.py (everything
else). Slot names in the FBX say which material goes where: M_TrafficBody / M_TrafficGlass / M_TrafficLights.
"""
import os, json
import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()).rstrip('/')
SRC = PROJ + '/../SourceArt/Traffic'
DEST = '/Game/Og/Traffic'
ONLY = [n for n in os.environ.get('OG_TRAFFIC', '').split(',') if n]
eal = unreal.EditorAssetLibrary
sms = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
tools = unreal.AssetToolsHelpers.get_asset_tools()
for cvar in ('Interchange.FeatureFlags.Import.FBX', 'Interchange.FeatureFlags.Import.FBX.ToLevel'):
    unreal.SystemLibrary.execute_console_command(None, f'{cvar} 0')
MATS = {k: unreal.load_asset(f'/Game/Og/Materials/{k}') for k in ('M_TrafficBody', 'M_TrafficGlass', 'M_TrafficLights')}


def setp(obj, name, value):
    try: obj.set_editor_property(name, value)
    except Exception as e: unreal.log_warning(f'import option {name} not set: {e}')


def do_import(path, name, scale):
    if eal.does_asset_exist(f'{DEST}/{name}'): eal.delete_asset(f'{DEST}/{name}')
    ui = unreal.FbxImportUI()
    for k, v in (('import_materials', False), ('import_textures', False), ('import_animations', False), ('automated_import_should_detect_type', False),
                 ('mesh_type_to_import', unreal.FBXImportType.FBXIT_STATIC_MESH)): setp(ui, k, v)
    d = ui.static_mesh_import_data
    for k, v in (('combine_meshes', True), ('generate_lightmap_u_vs', False), ('auto_generate_collision', False), ('convert_scene', True), ('import_uniform_scale', scale),
                 ('normal_import_method', unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS), ('vertex_color_import_option', unreal.VertexColorImportOption.REPLACE)): setp(d, k, v)
    t = unreal.AssetImportTask()
    t.filename = path; t.destination_path = DEST; t.destination_name = name; t.automated = True; t.save = True; t.replace_existing = True; t.options = ui
    tools.import_asset_tasks([t])
    return unreal.load_asset(f'{DEST}/{name}')


for f in sorted(os.listdir(SRC)):
    if not f.endswith('.fbx'): continue
    name = f[:-4]
    if ONLY and name[3:] not in ONLY and name not in ONLY: continue
    info = {}
    try: info = json.load(open(f'{SRC}/{name}.json'))
    except Exception: pass
    want = (info.get('size_m') or [0, 0, 0])[0] * 100.0
    mesh = do_import(f'{SRC}/{f}', name, 1.0)
    if not mesh: unreal.log_error(f'OG TRAFFIC import failed: {name}'); continue
    ext = mesh.get_bounds().box_extent
    got = max(ext.x, ext.y) * 2.0
    if want > 0 and (got > want * 5 or got < want / 5):
        mesh = do_import(f'{SRC}/{f}', name, want / got)      # the file's unit did not come through: bring it to its real size
        ext = mesh.get_bounds().box_extent
    # materials by slot name
    sm = mesh.get_editor_property('static_materials')
    for i, m in enumerate(sm):
        key = str(m.material_slot_name)
        key = next((k for k in MATS if key.startswith(k)), None)
        if key and MATS[key]: mesh.set_material(i, MATS[key])
    # LODs: the full model near, a third of it in the middle distance, a shell far away
    tris = info.get('tris', 3000)
    steps = [(1.0, 1.0), (0.32, 0.10), (0.09, 0.04), (0.03, 0.015)] if tris > 9000 else [(1.0, 1.0), (0.5, 0.05), (0.2, 0.02)]
    opt = unreal.EditorScriptingMeshReductionOptions()
    opt.auto_compute_lod_screen_size = False
    opt.reduction_settings = [unreal.EditorScriptingMeshReductionSettings(percent_triangles=p, screen_size=s) for p, s in steps]
    sms.set_lods_with_notification(mesh, opt, True)
    sms.remove_collisions_with_notification(mesh, True)
    sms.add_simple_collisions_with_notification(mesh, unreal.ScriptingCollisionShapeType.BOX, True)
    eal.save_loaded_asset(mesh)
    lods = [sms.get_number_verts(mesh, i) for i in range(sms.get_lod_count(mesh))]
    unreal.log(f'OG TRAFFIC {name}: {ext.x * 2 / 100:.2f} x {ext.y * 2 / 100:.2f} x {ext.z * 2 / 100:.2f} m, slots {[str(m.material_slot_name) for m in sm]}, verts per LOD {lods}')
unreal.log('OG TRAFFIC IMPORT DONE')
if os.environ.get('OG_QUIT', '1') == '1':
    unreal.SystemLibrary.quit_editor()
