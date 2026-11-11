"""Shared material-building helpers (exec()d by setup_world.py and import_osm.py)."""
import os, struct, zlib
import unreal
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
MAT = '/Game/Higgs/Materials'
# ------------------------------------------------------------------ helpers
def fresh(name, path, cls, factory):
    """Create the asset, or for an existing material wipe its graph in place (keeps every mesh's reference to it)."""
    full = f'{path}/{name}'
    if eal.does_asset_exist(full):
        old = unreal.load_asset(full)
        if isinstance(old, unreal.Material) and cls is unreal.Material:
            mel.delete_all_material_expressions(old)
            return old
        eal.delete_asset(full)
    return tools.create_asset(name, path, cls, factory)


def png_bytes(w, h, rgba):
    raw = b''.join(b'\x00' + bytes(rgba) * w for _ in range(h))
    chunk = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b'')


def import_texture(path, dest, kind='color'):
    t = unreal.AssetImportTask()
    t.filename = path; t.destination_path = dest; t.automated = True; t.save = False; t.replace_existing = True
    tools.import_asset_tasks([t])
    tex = unreal.load_asset(f'{dest}/{os.path.splitext(os.path.basename(path))[0]}')
    if tex:
        if kind == 'normal':
            tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property('srgb', False)
            tex.set_editor_property('flip_green_channel', False)
        elif kind == 'linear':
            tex.set_editor_property('srgb', False)
    return tex


def base_textures():
    d = unreal.Paths.project_intermediate_dir() + 'HiggsTex'
    os.makedirs(d, exist_ok=True)
    out = {}
    for name, rgba, kind in (('T_White', (255, 255, 255, 255), 'color'), ('T_WhiteLinear', (255, 255, 255, 255), 'linear'),
                             ('T_FlatNormal', (128, 128, 255, 255), 'normal')):
        p = f'{d}/{name}.png'
        open(p, 'wb').write(png_bytes(4, 4, rgba))
        out[name] = import_texture(p, f'{MAT}/Base', kind)
    return out


def node(m, cls, x, y, **props):
    n = mel.create_material_expression(m, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def custom(m, code, inputs, outputs=(), x=-400, y=0, out_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3):
    c = node(m, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property('code', code)
    c.set_editor_property('output_type', out_type)
    ins = []
    for n, _, _ in inputs:
        ci = unreal.CustomInput(); ci.set_editor_property('input_name', n); ins.append(ci)
    c.set_editor_property('inputs', ins)
    outs = []
    for name, t in outputs:
        o = unreal.CustomOutput(); o.set_editor_property('output_name', name); o.set_editor_property('output_type', t)
        outs.append(o)
    c.set_editor_property('additional_outputs', outs)
    for name, src, pin in inputs:
        mel.connect_material_expressions(src, pin, c, name)
    return c


F1, F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3


def night(m, x=-900, y=300):
    n = node(m, unreal.MaterialExpressionCollectionParameter, x, y)
    unreal.HiggsEditorLib.set_collection_parameter(n, MPC, 'Night')
    return n


def world_pos(m, x=-900, y=0):
    return node(m, unreal.MaterialExpressionWorldPosition, x, y)


def finish(m):
    # World materials go on spline meshes (deck) and instanced meshes (buildings, piers, lamps); without the usage flags
    # the game silently swaps in the default material.
    for flag in ('used_with_spline_meshes', 'used_with_instanced_static_meshes'):
        try: m.set_editor_property(flag, True)
        except Exception as e: unreal.log_warning(f'{m.get_name()}: {flag}: {e}')
    mel.layout_material_expressions(m)
    mel.recompile_material(m)
    eal.save_loaded_asset(m)


MPC = unreal.load_asset(f'{MAT}/MPC_Higgs')
HASH = 'float h21(float2 p){ return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }\n'
NOISE = ('float vn(float2 p){ float2 i = floor(p), f = frac(p); f = f*f*(3-2*f);\n'
         ' return lerp(lerp(h21(i), h21(i+float2(1,0)), f.x), lerp(h21(i+float2(0,1)), h21(i+1), f.x), f.y); }\n')


def fn_block(body):
    # Custom nodes are pasted into a function body: wrap helper functions in a struct so they can be declared.
    return 'struct L { ' + HASH.replace('float h21', 'static float h21') + NOISE.replace('float vn', 'static float vn').replace('h21(', 'L::h21(') + ' };\n' + body.replace('h21(', 'L::h21(').replace('vn(', 'L::vn(')


