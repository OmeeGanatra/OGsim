"""Weather assets: the cloud-deck and precipitation materials in /Game/Og/Weather, and the Wet / Snow entries of MPC_Og.

UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/weather_assets.py
(source files come from branding/make_weather_assets.py; sounds are imported by Scripts/import_ui.py)

M_Clouds   one huge horizontal sheet 2 km up that follows the camera. Unlit and translucent: coverage, colours and drift
           are parameters the game sets each frame (AOgEnvironment), so the same sheet is fair-weather cumulus, a solid
           overcast lid or a storm ceiling lit by lightning.
M_Precip   rain streaks / snowflakes. Every instance of the quad is placed by the vertex shader: a fixed cloud of drops
           in world space that wraps around a box centred ahead of the camera, each quad stretched along the drop's
           velocity relative to the camera. Nothing is moved on the CPU, and nothing pops at 300 km/h.
"""
import os
import unreal
_PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()).rstrip('/')
exec(open(_PROJ + '/Scripts/mat_lib.py').read())
MP = unreal.MaterialProperty
W = '/Game/Og/Weather'
F2 = unreal.CustomMaterialOutputType.CMOT_FLOAT2

for name, default in (('Wet', 0.0), ('Snow', 0.0)):
    unreal.OgEditorLib.ensure_scalar_parameter(MPC, name, default)
eal.save_loaded_asset(MPC)

noise = import_texture(f'{_PROJ}/UI/weather/T_CloudNoise.png', W, 'linear')
if noise:
    noise.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
    eal.save_loaded_asset(noise)


def vec(m, name, x, y, rgba=(0, 0, 0, 0)):
    return node(m, unreal.MaterialExpressionVectorParameter, x, y, parameter_name=name, default_value=unreal.LinearColor(*rgba))


def sca(m, name, x, y, v=0.0):
    return node(m, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=v)


def unlit_translucent(name):
    m = fresh(name, W, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('two_sided', True)
    for prop, val in (('use_translucency_vertex_fog', False), ('compute_fog_per_pixel', False), ('disable_depth_test', False)):
        try: m.set_editor_property(prop, val)
        except Exception as e: unreal.log_warning(f'{name}: {prop}: {e}')
    return m


def m_clouds():
    m = unlit_translucent('M_Clouds')
    tex = node(m, unreal.MaterialExpressionTextureObject, -900, 500, texture=noise, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    c = custom(m, '''
float3 toP = WP - Cam;
float dist = length(toP);
float2 p = WP.xy / 100.0;                                  // metres
// Three layers of the same tiling noise at different sizes and drifts: big shapes, their lumps, and frayed edges.
float2 d = Scroll.xy;
float a = Texture2DSample(T, TSampler, p / 9000.0 + d * 0.6).r;
float b = Texture2DSample(T, TSampler, p / 3100.0 + d * 1.3 + 0.37).g;
float e = Texture2DSample(T, TSampler, p / 700.0 + d * 2.4).b;
float n = a * 0.58 + b * 0.30 + e * 0.12;
// Coverage: 0 = empty sky, 0.5 = broken cloud, 1 = a closed lid with only its texture left.
float thr = lerp(0.92, 0.12, Cover);
float soft = lerp(0.16, 0.34, Cover);
float dens = smoothstep(thr, thr + soft, n);
dens = saturate(dens + saturate(Cover - 0.8) * 5.0 * 0.9);  // the last gaps close
// Thick parts are darker underneath; thin edges catch the light.
float thick = smoothstep(thr, thr + soft * 2.2, n);
float3 col = lerp(Lit.rgb, Shade.rgb, saturate(thick * (0.55 + 0.45 * Cover)));
col *= 0.9 + 0.2 * e;
col += Glow.rgb * (0.4 + 0.6 * a);                          // lightning inside the cloud, city glow on the base
// Towards the horizon the sheet is seen edge-on through a lot of air: it thickens visually and sinks into the haze.
float flat = saturate(dist / 2800000.0);
dens = saturate(dens + flat * flat * Cover * 0.6);
col = lerp(col, Haze.rgb, smoothstep(0.25, 1.0, flat));
Alpha = dens * (1 - smoothstep(0.82, 1.0, flat)) * saturate(Cover * 30.0);
return col;
''', [('WP', world_pos(m), ''), ('Cam', node(m, unreal.MaterialExpressionCameraPositionWS, -900, 150), ''), ('T', tex, ''),
      ('Scroll', vec(m, 'Scroll', -900, 650), ''), ('Cover', sca(m, 'Cover', -900, 800, 0.4), ''),
      ('Lit', vec(m, 'Lit', -900, 900, (1, 1, 1, 1)), ''), ('Shade', vec(m, 'Shade', -900, 1050, (0.4, 0.42, 0.46, 1)), ''),
      ('Glow', vec(m, 'Glow', -900, 1200), ''), ('Haze', vec(m, 'Haze', -900, 1350, (0.6, 0.66, 0.74, 1)), '')], [('Alpha', F1)])
    mel.connect_material_property(c, '', MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(c, 'Alpha', MP.MP_OPACITY)
    mel.layout_material_expressions(m); mel.recompile_material(m); eal.save_loaded_asset(m)


def m_precip():
    m = unlit_translucent('M_Precip')
    m.set_editor_property('used_with_instanced_static_meshes', True)
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -900, -200)
    # Each instance carries its own three random numbers (per-instance custom data 0-2, written by AOgEnvironment).
    r3 = node(m, unreal.MaterialExpressionAppendVector, -700, -100)
    r2 = node(m, unreal.MaterialExpressionAppendVector, -800, -100)
    rs = [node(m, unreal.MaterialExpressionPerInstanceCustomData, -950, -160 + 40 * i, data_index=i, const_default_value=0.37 * (i + 1)) for i in range(3)]
    mel.connect_material_expressions(rs[0], '', r2, 'A'); mel.connect_material_expressions(rs[1], '', r2, 'B')
    mel.connect_material_expressions(r2, '', r3, 'A'); mel.connect_material_expressions(rs[2], '', r3, 'B')
    rnd = r3
    wp0 = node(m, unreal.MaterialExpressionWorldPosition, -900, 0, world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    cam = node(m, unreal.MaterialExpressionCameraPositionWS, -900, 150)
    centre, off, streak = vec(m, 'Centre', -900, 300), vec(m, 'Offset', -900, 450), vec(m, 'Streak', -900, 600, (0, 0, -30, 0))
    box, width = sca(m, 'Box', -900, 750, 3000.0), sca(m, 'Width', -900, 850, 1.5)
    wpo = custom(m, '''
// Where this drop is: a fixed random spot in a repeating block of world, moved by the fall so far, wrapped round the box.
float3 seed = Rnd;
float3 bx = float3(Box, Box, Box * 0.6);
float3 rel = seed * bx + Off.xyz - Centre.xyz;
float3 local = (frac(rel / bx) - 0.5) * bx;
float3 c = Centre.xyz + local;
// The quad: stretched along the drop's velocity relative to the camera, turned to face the camera.
float len = max(length(Streak.xyz), 0.01);
float3 dir = Streak.xyz / len;
float3 toCam = normalize(Cam - c);
float3 right = cross(dir, toCam);
right = right / max(length(right), 1e-4);
float3 target = c + right * (UV.x - 0.5) * Width + dir * (UV.y - 0.5) * len;
return target - WP;
''', [('Rnd', rnd, ''), ('Box', box, ''), ('Off', off, ''), ('Centre', centre, ''), ('Streak', streak, ''), ('Cam', cam, ''), ('UV', uv, ''), ('Width', width, ''), ('WP', wp0, '')])
    mel.connect_material_property(wpo, '', MP.MP_WORLD_POSITION_OFFSET)
    col = vec(m, 'Color', -900, 1000, (0.7, 0.75, 0.8, 0.35))
    a = custom(m, '''
float2 q = abs(UV * 2 - 1);
float shape = lerp((1 - q.x * q.x) * (1 - q.y * q.y * q.y), saturate(1 - dot(q, q)) * 1.6, Flake);   // streak, or a soft dot
float d = length(WP - Centre.xyz) / (Box * 0.5);
float near = smoothstep(120.0, 420.0, length(WP - Cam));      // not on the lens
return saturate(shape) * Color.a * (1 - smoothstep(0.7, 1.0, d)) * near;
''', [('UV', uv, ''), ('WP', world_pos(m, -900, 1150), ''), ('Centre', centre, ''), ('Box', box, ''), ('Cam', cam, ''), ('Color', col, 'A' if False else ''), ('Flake', sca(m, 'Flake', -900, 1300, 0.0), '')],
               out_type=F1)
    # Color.a must reach the custom node: feed the parameter through an append of its RGB and A pins.
    app = node(m, unreal.MaterialExpressionAppendVector, -650, 1000)
    mel.connect_material_expressions(col, '', app, 'A'); mel.connect_material_expressions(col, 'A', app, 'B')
    mel.connect_material_expressions(app, '', a, 'Color')
    mel.connect_material_property(col, '', MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(a, '', MP.MP_OPACITY)
    mel.layout_material_expressions(m); mel.recompile_material(m); eal.save_loaded_asset(m)


m_clouds()
m_precip()
unreal.log_warning('OGW weather assets built: noise=%s' % bool(noise))
