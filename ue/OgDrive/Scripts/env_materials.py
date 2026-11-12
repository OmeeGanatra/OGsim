"""Environment realism pass: sea, skyline towers, asphalt and concrete. Rebuilds M_Water, M_Building, M_Road, M_Concrete,
M_PylonConcrete and M_BarrierPaint in place (same asset paths, so every mesh and the C++ that loads them by path keep
working). Everything is procedural or world-projected, so nothing repeats visibly at any distance.

UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/env_materials.py     (env OG_ENV=water,building,road,concrete)
"""
import os
import unreal
_PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()).rstrip('/')
exec(open(_PROJ + '/Scripts/mat_lib.py').read())
MP = unreal.MaterialProperty
F2 = unreal.CustomMaterialOutputType.CMOT_FLOAT2
ONLY = [s for s in os.environ.get('OG_ENV', 'water,building,road,concrete,traffic').split(',') if s]
SCAN = f'{MAT}/Scanned'


def mpc(m, name, x=-900, y=400):
    """A scalar from MPC_Og (Wet, Snow: set by the weather; see Scripts/weather_assets.py)."""
    unreal.OgEditorLib.ensure_scalar_parameter(MPC, name, 0.0)
    n = node(m, unreal.MaterialExpressionCollectionParameter, x, y)
    unreal.OgEditorLib.set_collection_parameter(n, MPC, name)
    return n


def cam(m, x=-900, y=150):
    return node(m, unreal.MaterialExpressionCameraPositionWS, x, y)


def tex_obj(m, name, x, y, normal=False, linear=False):
    t = unreal.load_asset(f'{SCAN}/{name}')
    st = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL if normal else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR if linear else unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    return node(m, unreal.MaterialExpressionTextureObject, x, y, texture=t, sampler_type=st)


# ------------------------------------------------------------------ sea
def m_water():
    m = fresh('M_Water', MAT, unreal.Material, unreal.MaterialFactoryNew())
    t = node(m, unreal.MaterialExpressionTime, -900, 300)
    c = custom(m, fn_block('''
float2 p = WP.xy / 100.0;                                   // metres
float3 toCam = Cam - WP;
float dist = length(toCam) / 100.0;
float3 V = toCam / max(length(toCam), 1.0);
// How much sea one pixel covers. Wave detail smaller than that is not drawn as waves (it would shimmer and band);
// it is folded into the roughness instead, which is what a far, wind-ruffled sea looks like: a soft bright sheet.
float fw = max(length(ddx(p)), length(ddy(p)));
float2 g = float2(0, 0); float energy = 0, lost = 0, crest = 0;
float2 dirs[4] = { float2(0.94, 0.34), float2(-0.42, 0.91), float2(0.64, -0.77), float2(-0.87, -0.5) };
float len[4] = { 46.0, 11.0, 3.1, 0.85 };                   // wavelengths (m): swell, chop, ripples, sparkle
float amp[4] = { 0.30, 0.34, 0.30, 0.22 };                  // slope each contributes
float spd[4] = { 1.6, 1.1, 0.75, 0.5 };
for (int i = 0; i < 4; i++) {
  float2 q = p / len[i] + dirs[i] * T * spd[i] / len[i] * 4.0 + i * 17.3;
  // rotate each layer so their grids never line up
  q = float2(q.x * dirs[i].x - q.y * dirs[i].y, q.x * dirs[i].y + q.y * dirs[i].x) * 1.7;
  float keep = saturate(1.6 - fw / len[i] * 5.0);
  float e = 0.13;
  float h0 = vn(q), hx = vn(q + float2(e, 0)), hy = vn(q + float2(0, e));
  float2 gl = float2(hx - h0, hy - h0) / e;
  // back to world axes
  gl = float2(gl.x * dirs[i].x + gl.y * dirs[i].y, -gl.x * dirs[i].y + gl.y * dirs[i].x);
  g += gl * amp[i] * keep;
  energy += amp[i]; lost += amp[i] * (1 - keep);
  if (i == 1 || i == 2) crest += h0 * keep;
}
Nrm = normalize(float3(-g.x, -g.y, 1.0));
float sheet = lost / energy;                                 // 0 near, 1 where everything has merged
Rough = lerp(0.05, 0.24, sheet * sheet);
// Body colour: deep green-blue looking down into it, lifting towards the horizon haze; slow patches of current and cloud shadow.
float down = saturate(V.z);
float patch = vn(p * 0.0021 + 3.1) * 0.6 + vn(p * 0.011) * 0.4;
float3 deep = float3(0.004, 0.022, 0.030), shallow = float3(0.012, 0.055, 0.060);
float3 col = lerp(deep, shallow, down * 0.7) * (0.75 + 0.5 * patch);
col = lerp(col, float3(0.02, 0.035, 0.045), sheet * 0.6);
// A few breaking crests close in.
float foam = smoothstep(1.52, 1.72, crest) * saturate(1 - dist / 260.0);
col = lerp(col, float3(0.55, 0.6, 0.6), foam * 0.5);
Rough = lerp(Rough, 0.6, foam * 0.6);
col *= lerp(1.0, 0.35, Night);
return col;
'''), [('WP', world_pos(m), ''), ('Cam', cam(m), ''), ('T', t, ''), ('Night', night(m), '')], [('Nrm', F3), ('Rough', F1)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Nrm', MP.MP_NORMAL)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -500, 260, r=0.3), '', MP.MP_SPECULAR)
    m.set_editor_property('tangent_space_normal', False)
    finish(m)
    return m


# ------------------------------------------------------------------ towers (scaled cubes: everything comes from here)
def m_building():
    m = fresh('M_Building', MAT, unreal.Material, unreal.MaterialFactoryNew())
    nrm = node(m, unreal.MaterialExpressionVertexNormalWS, -900, -300)
    seed = node(m, unreal.MaterialExpressionPerInstanceCustomData, -900, 450, data_index=0)
    lp = node(m, unreal.MaterialExpressionLocalPosition, -900, 600)
    c = custom(m, fn_block('''
float3 a = abs(N);
float roof = step(0.6, a.z);
float2 tdir = normalize(float2(-N.y, N.x) + 1e-4);
float s = dot(WP.xy, tdir) / 100.0;                          // metres along this wall
float z = WP.z / 100.0;                                      // metres above the ground
float Hm = WP.z / max(LP.z + 50.0, 0.25);                    // the tower's height (m): the cube is 100 units tall
float topD = max(Hm - z, 0.0);
float r1 = frac(Seed * 3.7), r2 = frac(Seed * 17.3), r3 = frac(Seed * 5.13), r4 = frac(Seed * 29.1), r5 = frac(Seed * 71.9);

// Three kinds of building: glass curtain wall (more likely the taller it is), concrete residential block with
// punched windows and balconies, and a plainer office slab with ribbon windows.
float glassT = step(0.80 - 0.45 * saturate(Hm / 180.0), r2);
float ribbon = (1 - glassT) * step(0.62, r5);
float floorH = glassT > 0.5 ? lerp(3.7, 4.2, r1) : lerp(2.9, 3.4, r1);
float bayW = glassT > 0.5 ? lerp(1.3, 2.1, r4) : ribbon > 0.5 ? lerp(5.5, 8.0, r4) : lerp(2.7, 4.3, r4);
float2 q = float2(s + r3 * 9.0, z) / float2(bayW, floorH);
float2 id = floor(q), f = frac(q);
float mx = glassT > 0.5 ? 0.035 : ribbon > 0.5 ? 0.03 : lerp(0.17, 0.30, r3);     // mullion / pier half-share
float y0 = glassT > 0.5 ? 0.20 : lerp(0.30, 0.40, r1), y1 = glassT > 0.5 ? 0.985 : lerp(0.78, 0.86, r4);
float2 fw = fwidth(q) * 0.75 + 1e-4;
float wx = smoothstep(mx - fw.x, mx + fw.x, f.x) * (1 - smoothstep(1 - mx - fw.x, 1 - mx + fw.x, f.x));
float wy = smoothstep(y0 - fw.y, y0 + fw.y, f.y) * (1 - smoothstep(y1 - fw.y, y1 + fw.y, f.y));
float cov = (1 - 2 * mx) * (y1 - y0);
// Far away a window is smaller than a pixel: blend to the average instead of a crawling grid.
float lod = saturate(max(fw.x, fw.y) * 1.15 - 0.55);
float win = lerp(wx * wy, cov, lod);
// Ground floors are a darker podium, the top is a parapet and plant floor; no windows in either.
float podium = 1 - smoothstep(5.0, 6.5, z);
float crown = 1 - smoothstep(1.2, 1.9, topD);
float plant = step(60.0, Hm) * (1 - smoothstep(floorH * 1.6, floorH * 1.7, topD)) * step(0.4, r4);
// Structure that still reads from kilometres away: solid piers / lift cores every few bays, a service floor every dozen storeys.
float Wv = lerp(9.0, 19.0, r5), fs = fwidth(s) + 1e-4;
float pier = 1 - smoothstep(0.55, 0.55 + fs * 1.5, abs(frac((s + r1 * 7.0) / Wv) - 0.5) * Wv);
pier *= step(0.35, r4);
float nf = lerp(9.0, 15.0, r3) * floorH, fz = fwidth(z) + 1e-4;
float service = 1 - smoothstep(floorH * 0.5, floorH * 0.5 + fz * 1.5, abs(frac(z / nf) - 0.5) * nf);
service *= step(40.0, Hm);
win *= (1 - roof) * (1 - podium) * (1 - crown) * (1 - plant * 0.85) * (1 - pier * (1 - glassT * 0.6)) * (1 - service * 0.9);

// Wall: one of several real concrete / render tones per building, weathered.
float pick = r3 * 5.0;
float3 tone = pick < 1 ? float3(0.52, 0.47, 0.39) : pick < 2 ? float3(0.40, 0.40, 0.40) : pick < 3 ? float3(0.64, 0.62, 0.56) : pick < 4 ? float3(0.50, 0.40, 0.35) : float3(0.33, 0.35, 0.37);
tone = lerp(tone, float3(0.10, 0.11, 0.12), glassT * 0.85);                      // curtain-wall frames are dark metal
float2 wp2 = float2(s, z);
float blot = vn(wp2 * 0.35 + Seed * 40.0) * 0.6 + vn(wp2 * 1.9) * 0.4;
float streak = vn(float2(s * 2.2 + Seed * 9.0, z * 0.10));                       // monsoon run-off
float3 wall = tone * (0.80 + 0.32 * blot) * (1 - 0.30 * streak * (1 - glassT));
wall *= lerp(0.70, 1.0, saturate(z / 22.0));                                     // street grime rises from the ground
float sill = (1 - glassT) * (1 - lod) * smoothstep(y0 - 0.09, y0 - 0.02, f.y) * (1 - step(y0, f.y)) * wx;
wall *= 1 - 0.28 * sill;                                                         // stain under each window
float slab = (1 - lod) * (1 - smoothstep(0.0, 0.045 + fw.y, f.y)) * (1 - glassT);   // floor slab edge
wall = lerp(wall, tone * 1.12, slab * 0.5 * (1 - ribbon));
wall = lerp(wall, float3(0.07, 0.07, 0.075), podium * 0.75);
wall = lerp(wall, tone * 0.55, max(crown, plant) * 0.6);
wall = lerp(wall, tone * 1.18, pier * 0.6 * (1 - glassT));
wall = lerp(wall, tone * 0.5, service * 0.7);

// Glass: dark by day and mirror-smooth so it takes the sky; a share of windows have blinds or curtains drawn.
float h = h21(id + Seed * 173.0);
float blind = step(0.70, frac(h * 9.7)) * (1 - glassT * 0.7) * (1 - lod);
float3 glass = lerp(float3(0.018, 0.022, 0.028), float3(0.020, 0.040, 0.055), glassT);
glass = lerp(glass, float3(0.30, 0.28, 0.25) * (0.6 + 0.6 * frac(h * 5.3)), blind * 0.7);
float gr = lerp(0.07, 0.45, blind) + 0.05 * frac(h * 3.3);
// Too far for the reflection to resolve: give distant glass the sky's colour directly.
glass = lerp(glass, lerp(float3(0.07, 0.11, 0.16), float3(0.10, 0.19, 0.27), glassT) * (1 - Night * 0.92), lod * 0.85);

float3 col = lerp(wall, glass, win);
Rough = lerp(lerp(0.88, 0.42, glassT), gr, win);
float3 roofCol = float3(0.15, 0.145, 0.14) * (0.7 + 0.5 * vn(WP.xy / 100.0 * 0.4 + Seed * 7.0));
col = lerp(col, roofCol, roof);
Rough = lerp(Rough, 0.9, roof);

// Night: lit rooms, with whole floors dark (offices after hours). Averaged at distance so the skyline glows, not sparkles.
float floorOn = step(0.35, h21(float2(id.y, Seed * 91.0)));
float litCell = step(0.6, h) * floorOn;
float lit = lerp(litCell, 0.26, lod) * win;
float3 warm = lerp(float3(1.0, 0.66, 0.36), float3(1.0, 0.85, 0.62), frac(h * 13.1));
float3 light = lerp(warm, float3(0.78, 0.9, 1.0), step(0.78, frac(h * 7.3)));
light = lerp(light, float3(1.0, 0.8, 0.55), lod);
Emi = light * lit * Night * lerp(0.12 + 0.55 * frac(h * 3.1) * frac(h * 3.1), 0.3, lod);
return col;
'''), [('N', nrm, ''), ('WP', world_pos(m), ''), ('Night', night(m), ''), ('Seed', seed, ''), ('LP', lp, '')], [('Rough', F1), ('Emi', F3)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(c, 'Emi', MP.MP_EMISSIVE_COLOR)
    finish(m)
    return m


# ------------------------------------------------------------------ carriageway
def m_road():
    m = fresh('M_Road', MAT, unreal.Material, unreal.MaterialFactoryNew())
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -900, -200)
    td, tn, tr = tex_obj(m, 'asphalt_diff', -900, 500), tex_obj(m, 'asphalt_nor', -900, 600, normal=True), tex_obj(m, 'asphalt_rough', -900, 700, linear=True)
    c = custom(m, fn_block('''
float u = UV.x, v = abs(1.0 - UV.y);                                // metres along the 20 m deck unit, metres from the centreline
float2 w = WP.xy / 100.0;
float dist = length(WP - Cam) / 100.0;
float nearK = saturate(1 - dist / 70.0);
// Scanned asphalt laid by world position at two sizes and angles, swapped by a slow noise: no repeat down the road.
float2 uvA = w / 2.9;
float2 uvB = float2(w.x * 0.8 - w.y * 0.6, w.x * 0.6 + w.y * 0.8) / 6.7 + 0.37;
float sw = smoothstep(0.35, 0.65, vn(w * 0.06 + 11.0));
float3 alb = lerp(Texture2DSample(TD, TDSampler, uvA).rgb, Texture2DSample(TD, TDSampler, uvB).rgb, sw);
float3 tn = lerp(UnpackNormalMap(Texture2DSample(TN, TNSampler, uvA)).xyz, UnpackNormalMap(Texture2DSample(TN, TNSampler, uvB)).xyz, sw);
float tr = lerp(Texture2DSample(TR, TRSampler, uvA).r, Texture2DSample(TR, TRSampler, uvB).r, sw);
float lum = dot(alb, float3(0.333, 0.333, 0.333));
float3 asphalt = float3(0.060, 0.060, 0.064) * (0.55 + 1.5 * lum);

// Age: broad tonal drift, darker re-laid patches with a tar seam round them, wandering sealed cracks.
float lanePos = (v - 0.9) / 3.5;
float inLanes = step(0.9, v) * step(v, 11.4);
asphalt *= 0.82 + 0.36 * (vn(w * 0.018) * 0.6 + vn(w * 0.11) * 0.4);
float2 pc = float2(dot(w, float2(0.9, 0.43)) / 31.0, lanePos);
float2 pid = floor(pc), pf = frac(pc);
float patchOn = step(0.80, h21(pid + 5.0)) * inLanes;
float pedge = min(min(pf.x, 1 - pf.x) * 31.0, min(pf.y, 1 - pf.y) * 3.5);     // metres from the patch edge
float pin = patchOn * smoothstep(0.25, 0.32, pedge);
float pseam = patchOn * smoothstep(0.20, 0.25, pedge) * (1 - smoothstep(0.32, 0.37, pedge));
asphalt = lerp(asphalt, asphalt * 0.68, pin);
asphalt = lerp(asphalt, float3(0.018, 0.018, 0.019), pseam * 0.8);
float crackMask = smoothstep(0.52, 0.66, vn(w * 0.035 + 23.0));
float crack = (1 - smoothstep(0.0, 0.022, abs(vn(w * 0.42) - 0.5))) * crackMask * nearK;
asphalt = lerp(asphalt, float3(0.015, 0.015, 0.016), crack * 0.75);

// Traffic: two polished wheel tracks per lane, a dull oil-and-rubber stripe between them.
float lf = frac(lanePos);
float track = (exp(-pow((lf - 0.27) / 0.075, 2)) + exp(-pow((lf - 0.73) / 0.075, 2))) * inLanes;
float oil = exp(-pow((lf - 0.5) / 0.085, 2)) * inLanes * (0.45 + 0.55 * vn(float2(dot(w, float2(0.9, 0.43)) * 0.06, lanePos * 3.0)));
asphalt *= 1 - 0.16 * track;
asphalt *= 1 - 0.22 * oil;

// Deck joint across the road at each end of a 20 m unit.
float ju = min(u, 20.0 - u);
float fu = fwidth(u) + 1e-4;
float joint = 1 - smoothstep(0.035, 0.035 + fu, ju);
float jdirt = (1 - smoothstep(0.03, 0.5, ju)) * 0.25;
asphalt *= 1 - jdirt;
asphalt = lerp(asphalt, float3(0.012, 0.012, 0.012), joint * 0.85);

// Markings: thermoplastic, edges softened to the pixel so they do not crawl, worn where tyres cross them.
float fv = fwidth(v) + 1e-4, lw = 0.075;
float edgeIn = 1 - smoothstep(lw - fv, lw + fv, abs(v - 0.9));
float edgeOut = 1 - smoothstep(lw - fv, lw + fv, abs(v - 11.4));
float du = frac(u / 10.0), fd = fwidth(u / 10.0) + 1e-4;
float dash = smoothstep(0.0, fd, du) * (1 - smoothstep(0.4 - fd, 0.4 + fd, du));
dash = lerp(dash, 0.4, saturate(fd * 3.0 - 0.6));
float lanes = ((1 - smoothstep(lw - fv, lw + fv, abs(v - 4.4))) + (1 - smoothstep(lw - fv, lw + fv, abs(v - 7.9)))) * dash;
float wear = smoothstep(0.18, 0.5, vn(w * 4.3) * 0.65 + vn(w * 23.0) * 0.35 + 0.22);
wear = lerp(1.0, wear, nearK * 0.85);
float paint = saturate(edgeOut + lanes) * wear;
float yel = edgeIn * wear;
float3 col = lerp(asphalt, float3(0.62, 0.62, 0.59) * (0.85 + 0.2 * lum * 3.0), paint);
col = lerp(col, float3(0.66, 0.46, 0.05), yel * 0.92);

// Water. A monsoon night leaves the surface damp; rain (Wet) soaks it: first a dark sheen, then standing water in the
// low spots and along the wheel tracks, where traffic has worn the surface into shallow ruts.
float damp = max(Night * 0.55, Wet);
float low = vn(w * 0.22 + 7.0);
float puddle = smoothstep(0.55, 0.7, low) * max(Night, Wet);
puddle = saturate(puddle + smoothstep(0.55, 1.0, Wet) * saturate(track * 1.2 + smoothstep(0.42, 0.62, low) * 0.8));
float wet = saturate(damp + puddle);
float rough = lerp(0.80, 0.97, tr) - 0.16 * track + 0.05 * oil - 0.12 * pin;
rough = lerp(rough, 0.55, saturate(paint + yel));
Rough = lerp(rough, lerp(0.12, 0.05, Wet), wet) - track * 0.05 * Night;
col *= lerp(1.0, lerp(0.55, 0.42, Wet), wet);
float bump = nearK * (1 - saturate(paint + yel) * 0.7) * (1 - puddle);
// Snow: settles first between the wheel tracks and along the edges, the tracks stay dark and slushy until it is deep.
float sn = vn(w * 1.7) * 0.5 + vn(w * 7.0) * 0.3 + 0.2 * lum * 3.0;
float cover = smoothstep(0.95 - Snow * 1.25, 1.2 - Snow * 1.1, sn + (1 - track) * 0.35 + (1 - inLanes) * 0.3);
cover *= saturate(Snow * 4.0) * (1 - 0.6 * track);            // tyres keep two dark, slushy lines open in every lane
col = lerp(col, float3(0.60, 0.62, 0.66) * (0.88 + 0.12 * vn(w * 2.3)) * lerp(1.0, 0.5, Night), cover);   // under street lamps full-white snow burns out
Rough = lerp(Rough, 0.82, cover);
bump *= 1 - cover * 0.8;
Nrm = normalize(float3(tn.xy * 1.25 * bump, 1.0));
return col;
'''), [('UV', uv, ''), ('WP', world_pos(m), ''), ('Cam', cam(m), ''), ('Night', night(m), ''), ('Wet', mpc(m, 'Wet', -900, 380), ''), ('Snow', mpc(m, 'Snow', -900, 440), ''), ('TD', td, ''), ('TN', tn, ''), ('TR', tr, '')], [('Rough', F1), ('Nrm', F3)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(c, 'Nrm', MP.MP_NORMAL)
    finish(m)
    return m


# ------------------------------------------------------------------ concrete: deck, piers, pylons, barriers
def m_concrete(name='M_Concrete', tint=(0.42, 0.41, 0.38), glow=0.0, barrier=False):
    m = fresh(name, MAT, unreal.Material, unreal.MaterialFactoryNew())
    nrm = node(m, unreal.MaterialExpressionVertexNormalWS, -900, -300)
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -900, -200)
    td, tr = tex_obj(m, 'concrete_diff', -900, 500), tex_obj(m, 'concrete_rough', -900, 700, linear=True)
    c = custom(m, fn_block(f'''
float3 a = abs(N);
float2 p = (a.x > a.y ? WP.yz : WP.xz) / 100.0;
if (a.z > 0.6) p = WP.xy / 100.0;
float side = saturate(1 - a.z * 1.4);
// Scanned concrete by world position at two sizes, swapped by noise.
float2 uvA = p / 2.3, uvB = float2(p.x * 0.8 - p.y * 0.6, p.x * 0.6 + p.y * 0.8) / 5.9 + 0.21;
float sw = smoothstep(0.35, 0.65, vn(p * 0.09 + 5.0));
float3 alb = lerp(Texture2DSample(TD, TDSampler, uvA).rgb, Texture2DSample(TD, TDSampler, uvB).rgb, sw);
float tr = lerp(Texture2DSample(TR, TRSampler, uvA).r, Texture2DSample(TR, TRSampler, uvB).r, sw);
float lum = dot(alb, float3(0.333, 0.333, 0.333));
float n = vn(p * 0.6) * 0.6 + vn(p * 3.1) * 0.4;
float3 col = float3{tint} * (0.50 + 1.1 * lum) * (0.82 + 0.3 * n);
// Weather: black run-off streaks down vertical faces, damp algae low down, pale lime bloom here and there.
float streak = smoothstep(0.45, 0.8, vn(float2(p.x * 3.4, p.y * 0.13))) * side;
col *= 1 - 0.38 * streak;
float bloom = smoothstep(0.62, 0.8, vn(p * 0.5 + 31.0)) * side;
col = lerp(col, col * 1.25 + 0.03, bloom * 0.35);
float barrier = {1.0 if barrier else 0.0};
if (barrier > 0.5) {{
  // Sweep UVs: U = metres along the 20 m unit, V = distance up the profile from the road.
  float uu = UV.x, d = saturate(1 - UV.y);
  float fu = fwidth(uu) + 1e-4;
  float jm = abs(frac(uu / 4.0 + 0.5) - 0.5) * 4.0;                      // cast in 4 m lengths
  float joint = (1 - smoothstep(0.012, 0.012 + fu, jm)) * side;
  col *= 1 - 0.12 * (1 - smoothstep(0.0, 0.25, jm)) * side;             // dirt gathers at the joints
  col = lerp(col, float3(0.03, 0.03, 0.03), joint * 0.8);
  float splash = (1 - smoothstep(0.0, 0.32, d)) * side;                  // road spray and tyre dirt along the foot
  col = lerp(col, float3(0.09, 0.08, 0.07), splash * (0.45 + 0.3 * vn(float2(uu * 1.3, 2.0))));
  float scuff = smoothstep(0.72, 0.85, vn(float2(p.x * 0.35 + p.y * 0.35, 4.0))) * smoothstep(0.25, 0.4, d) * (1 - smoothstep(0.6, 0.8, d)) * side;
  col = lerp(col, float3(0.025, 0.025, 0.025), scuff * 0.6 * (0.4 + 0.6 * vn(p * float2(6.0, 40.0))));   // tyre and bumper rubs
}}
Rough = lerp(lerp(0.78, 0.97, tr), 0.55, max(Night * 0.4, Wet * 0.8));
col *= lerp(1.0, 0.62, Wet * (0.6 + 0.4 * n));                          // rain darkens concrete
// Snow lies on anything that faces up: barrier tops, pier caps, the deck edge.
float up = smoothstep(0.45, 0.8, N.z);
float cover = up * smoothstep(0.75 - Snow * 0.9, 1.05 - Snow * 0.8, n + 0.25) * saturate(Snow * 4.0);
col = lerp(col, float3(0.62, 0.64, 0.68) * lerp(1.0, 0.5, Night), cover);
Rough = lerp(Rough, 0.85, cover);
Emi = float3(1.0, 0.72, 0.38) * {glow} * Night * saturate(1 - a.z) * (0.6 + 0.4 * n);
return col;
'''), [('N', nrm, ''), ('WP', world_pos(m), ''), ('UV', uv, ''), ('Night', night(m), ''), ('Wet', mpc(m, 'Wet', -900, 380), ''), ('Snow', mpc(m, 'Snow', -900, 440), ''), ('TD', td, ''), ('TR', tr, '')], [('Rough', F1), ('Emi', F3)])
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(c, 'Emi', MP.MP_EMISSIVE_COLOR)
    finish(m)
    return m


# ------------------------------------------------------------------ traffic vehicles
def m_traffic_body():
    """Slot 0 of every traffic model. Vertex colour RGB is the part's own colour; alpha 1 marks the panels that take the
    vehicle's paint, which is the vector parameter 'Color' (also readable as custom primitive data 0-3, so the game can
    give each vehicle its colour without a material instance)."""
    m = fresh('M_TrafficBody', MAT, unreal.Material, unreal.MaterialFactoryNew())
    vc = node(m, unreal.MaterialExpressionVertexColor, -900, -200)
    col = node(m, unreal.MaterialExpressionVectorParameter, -900, 100, parameter_name='Color', default_value=unreal.LinearColor(0.55, 0.56, 0.58, 1))
    try:
        col.set_editor_property('use_custom_primitive_data', True); col.set_editor_property('primitive_data_index', 0)
    except Exception as e: unreal.log_warning(f'M_TrafficBody: custom primitive data: {e}')
    lp = node(m, unreal.MaterialExpressionLocalPosition, -900, 300)
    nrm = node(m, unreal.MaterialExpressionVertexNormalWS, -900, 450)
    c = custom(m, fn_block('''
float paint = saturate(VA);
float lum = dot(VC, float3(0.333, 0.333, 0.333));
float grey = 1 - saturate(abs(VC.r - VC.b) * 12.0);
float chrome = (1 - paint) * grey * smoothstep(0.50, 0.58, lum) * (1 - smoothstep(0.66, 0.72, lum));     // bumpers, hubs, trim
float rubber = (1 - paint) * (1 - smoothstep(0.03, 0.07, lum));                                         // tyres, black plastic
float3 base = lerp(VC, Col, paint);
// Road film: the lower body and anything facing down is dirtier and duller.
float low = saturate((-LP.z - 15.0) / 70.0);
float under = saturate(-N.z * 1.5);
float dust = saturate(low * 0.55 + under) * (0.6 + 0.4 * vn(LP.xy * 0.05));
base = lerp(base, float3(0.09, 0.08, 0.07), dust * 0.45 * (1 - rubber));
base *= 1 - 0.6 * under;
Rough = lerp(lerp(0.55, 0.32, paint), 0.9, rubber);
Rough = lerp(Rough, 0.22, chrome);
Rough = lerp(Rough, 0.75, dust * 0.6);
Metal = saturate(paint * 0.3 + chrome * 0.9);
Coat = paint * (1 - dust * 0.7);
return base;
'''), [('VC', vc, ''), ('VA', vc, 'A'), ('Col', col, ''), ('LP', lp, ''), ('N', nrm, '')], [('Rough', F1), ('Metal', F1), ('Coat', F1)])
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_CLEAR_COAT)
    mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(c, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(c, 'Metal', MP.MP_METALLIC)
    coat = custom(m, 'return C;', [('C', c, 'Coat')], x=-200, y=300, out_type=F1)
    unreal.OgEditorLib.connect_clear_coat(m, coat, node(m, unreal.MaterialExpressionConstant, -500, 400, r=0.08))
    finish(m)
    return m


def m_traffic_glass():
    m = fresh('M_TrafficGlass', MAT, unreal.Material, unreal.MaterialFactoryNew())
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant3Vector, -500, -200, constant=unreal.LinearColor(0.012, 0.016, 0.02, 1)), '', MP.MP_BASE_COLOR)
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -500, 0, r=0.06), '', MP.MP_ROUGHNESS)
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -500, 100, r=0.75), '', MP.MP_SPECULAR)
    finish(m)
    return m


if 'traffic' in ONLY:
    m_traffic_body()
    m_traffic_glass()
if 'water' in ONLY: m_water()
if 'building' in ONLY: m_building()
if 'road' in ONLY: m_road()
if 'concrete' in ONLY:
    m_concrete()
    m_concrete('M_PylonConcrete', (0.55, 0.53, 0.5), glow=1.4)
    m_concrete('M_BarrierPaint', (0.62, 0.62, 0.58), barrier=True)
unreal.log('ENV MATERIALS DONE ' + ','.join(ONLY))
