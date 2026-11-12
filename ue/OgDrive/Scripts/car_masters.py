"""The four master materials every converted car uses: M_CarPaint, M_CarLit, M_CarMasked, M_CarGlass.

exec()d by setup_world.py (after mat_lib.py), or run on its own to rebuild just these in place:
  UnrealEditor OgSim.uproject -run=pythonscript -script=Scripts/car_masters.py

Parameters (all instances):
  BaseTex, Color (multiplies it), Tint (set by the game: paint colour)
  DetailTex, DetailScale, UseDetail   Assetto Corsa "multimap" detail: shows where BaseTex alpha is 0 (paint colour, leather, carbon)
  MapsTex, RoughLow, RoughHigh, Metallic, NormalTex
  Emissive       always on (the game drives it: brake lamps, headlamps)
  EmissiveNight  only when the world is dark (dials, tail lamps)
  EmissiveTint   colour of the glow (red for clear-lens brake lamps)
Paint only:  ClearCoat, ClearCoatRoughness. A Tint other than white REPLACES the factory colour instead of multiplying it.
Glass only:  Opacity (looking straight through), AlphaUse (how much BaseTex alpha adds), and it turns mirror-like at
             grazing angles and clears when the camera is inside the car.

Damage (all four masters; set by the game on dynamic instances of the BODY mesh, never on the wheels):
  Dent0..Dent7        xyz = impact point in car space, cm (X forward, Y right, Z up, origin = the body component's
                      origin = the actor), w = radius in cm. Radius 0 = unused.
  DentDir0..DentDir7  xyz = direction the metal is pushed, car space (need not be unit length), w = depth in cm.
                      Depth sets the kind of damage, not just its size:
                        0.5-2   a contact: scratches in the clear coat, a few to primer; nothing visibly moves
                        3-8     a dent: the panel creases, scratched to primer, gloss gone inside
                        10-25   crushed: folded metal, paint flaked to steel along the fold ridges, gouges
                        30-50   the corner is gone: pushed in nearly flat across the whole radius
                      Scratches are lines along the slide (across the push, level with the road). Plastic and trim scuff
                      pale and tear dark instead of showing metal. A lamp goes dark only inside a dent of 3 cm or more.
  Glass               cracks radiate from the nearest dent of 1.5 cm or more within about 1.25 radius + 30 cm of it:
                      spider web, crazed solid at the centre, frosted only where the pane itself is pushed in 15 cm.
  Shatter (glass)     0..1 for the whole pane: fine crazing up to 0.6, frosting over above that. Leave at 0 unless
                      the glass really is smashed everywhere; local cracking needs no Shatter at all.
  Dirt                0..1 road grime rising from the sills.
"""
import os
import unreal
if 'node' not in globals():
    _here = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()).rstrip('/') + '/Scripts'
    exec(open(f'{_here}/mat_lib.py').read())
    MP = unreal.MaterialProperty
    BASE = {n: unreal.load_asset(f'{MAT}/Base/{n}') for n in ('T_White', 'T_WhiteLinear', 'T_FlatNormal')}
    if not all(BASE.values()): BASE = base_textures()
    _standalone = True
else:
    _standalone = False


N_DENTS = 8
# Shared by the vertex and pixel stages (so no screen-space derivatives in here): hashes, value noise, the cell pattern
# used for a fully shattered pane, the shape of a dent, and the fold pattern of crushed sheet metal.
DMG_LIB = """struct OgD {
 static float h(float3 p){ p = frac(p * 0.3183099 + 0.1); p *= 17.0; return frac(p.x * p.y * p.z * (p.x + p.y + p.z)); }
 static float h1(float x){ return frac(sin(x * 127.1 + 3.7) * 43758.5453); }
 static float n(float3 x){ float3 i = floor(x), f = frac(x); f = f*f*(3-2*f);
  return lerp(lerp(lerp(h(i), h(i+float3(1,0,0)), f.x), lerp(h(i+float3(0,1,0)), h(i+float3(1,1,0)), f.x), f.y),
              lerp(lerp(h(i+float3(0,0,1)), h(i+float3(1,0,1)), f.x), lerp(h(i+float3(0,1,1)), h(i+float3(1,1,1)), f.x), f.y), f.z); }
 static float crack(float3 p){ float3 i = floor(p), f = frac(p); float d1 = 9, d2 = 9;
  for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
   float3 g = float3(x, y, z); float3 o = float3(h(i + g), h(i + g + 31.7), h(i + g + 57.3));
   float d = length(g + o - f); if (d < d1) { d2 = d1; d1 = d; } else if (d < d2) d2 = d; }
  return d2 - d1; }
 // How far in a point sits, by its place in the dent (k = 1 at the centre, 0 at the rim). A light knock is a smooth
 // dish; a destroyed corner is pushed in almost flat right across.
 static float prof(float k, float dep){ float s = k*k*(3-2*k); return lerp(s, pow(saturate(k), 0.55), saturate((dep - 25.0) / 20.0)); }
 // Crushed metal folds like a concertina: ridges across the direction of the push, 6-15 cm apart, wandering a little.
 // foldU is the (warped) distance along that pattern in cm, tri its 0..1 saw between valley and ridge.
 static float foldU(float3 q, float3 dir, float3 lp){ float al = dot(q, dir); float3 pe = q - dir * al; return al + length(pe) * 0.12 + (n(lp * 0.03 + 3.1) - 0.5) * 36.0 + (n(lp * 0.11 + 9.0) - 0.5) * 8.0; }
 static float tri(float u){ return abs(frac(u / 13.0) - 0.5) * 2.0; }
 // One family of scratches: straight lines c = const, each with its own start and stop along t. freq = lines per cm,
 // wid = width in cm, dens = share of lines present, px = cm per pixel. Thinner than a pixel, the lines dissolve into
 // the tone they average to instead of sparkling.
 static float lines(float c, float t, float freq, float wid, float dens, float px, float seed){
  float v = c * freq; float id = floor(v); float f = frac(v);
  float on = step(1.0 - saturate(dens), h1(id * 1.7 + seed));
  float seg = smoothstep(0.42, 0.56, n(float3(t * 0.022 * (0.5 + h1(id + seed * 3.1)), id * 0.37, seed)) + dens * 0.35 - 0.12);
  float d = abs(f - 0.5) / freq;
  float m = 1 - smoothstep(wid * 0.5, wid * 0.5 + px, d);
  float cover = saturate(wid * freq) * saturate(dens) * 0.7;
  return lerp(m * on * seg, cover, saturate((px - wid * 0.5) / (wid * 0.8))); }
};
"""
_DENT_ARGS = [f'D{i}' for i in range(N_DENTS)] + [f'R{i}' for i in range(N_DENTS)]
# Vertex stage: how far this vertex is pushed, in car space. Depth is in cm: under about 2 a contact barely moves
# anything; from 3 the panel creases; from 10 it folds; past 30 the corner is gone.
DENT_VS = DMG_LIB + "float3 off = 0;\n" + "".join(
    f"if (D{i}.w > 0.5 && abs(R{i}.w) > 0.01) {{ float3 q = LP - D{i}.xyz; float k = saturate(1 - length(q) / D{i}.w); if (k > 0) {{"
    f" float dep = abs(R{i}.w); float3 dir = R{i}.xyz / max(length(R{i}.xyz), 1e-3) * sign(R{i}.w);"
    f" float crush = smoothstep(3.0, 10.0, dep); float p = OgD::prof(k, dep);"
    f" float lip = crush * 0.07 * dep * smoothstep(0.0, 0.1, k) * (1 - smoothstep(0.1, 0.28, k));"                      # the rim stands proud
    f" float fold = (OgD::tri(OgD::foldU(q, dir, LP)) - 0.5) * min(dep * 0.16, 3.2) * crush * smoothstep(0.05, 0.4, k);"
    f" off += dir * (dep * p * (0.75 + 0.5 * OgD::n(LP * 0.055 + {i}.3)) - lip + fold); }} }}\n" for i in range(N_DENTS)) + "return off;"
# Pixel stage, step 1: which dent this point belongs to and what the metal is doing there. Returns the slope of the
# folds in car space (for the normal); the extra outputs describe the dent: Eff = depth reached here (cm), K = place in
# the dent (1 centre .. 0 rim), Dep = the dent's full depth, Tri = 0 fold valley .. 1 ridge, Dir = push direction,
# Q = offset from the dent's centre; and for glass the nearest impact: GQ offset, GS strength 0..1, GEff depth at this point.
DENT_SEL = DMG_LIB + "float best = 0; Eff = 0; K = 0; Dep = 0; Tri = 0.5; Dir = float3(1, 0, 0); Q = 0; GQ = 0; GS = 0; GEff = 0;\n" + "".join(
    f"if (D{i}.w > 0.5 && abs(R{i}.w) > 0.01) {{ float3 q = LP - D{i}.xyz; float dist = length(q); float dep = abs(R{i}.w); float k = saturate(1 - dist / D{i}.w);"
    f" float e = dep * k * (2 - k); if (e > best) {{ best = e; K = k; Dep = dep; Dir = R{i}.xyz / max(length(R{i}.xyz), 1e-3) * sign(R{i}.w); Q = q; }}"
    f" float g = saturate(1 - dist / (D{i}.w * 1.25 + 30.0)) * saturate((dep - 1.5) / 7.0); if (g > GS) {{ GS = g; GQ = q; GEff = e; }} }}\n" for i in range(N_DENTS)) + """
Eff = best;
float3 G = 0;
if (best > 0.01) {
  float u = OgD::foldU(Q, Dir, LP); float fr = frac(u / 13.0); Tri = abs(fr - 0.5) * 2.0;
  float fw = fwidth(u);
  float crease = smoothstep(3.0, 10.0, Dep) * smoothstep(0.05, 0.4, K) * saturate(1.5 - fw / 2.2);   // folds finer than a few pixels fade out
  float al = dot(Q, Dir); float3 pe = Q - Dir * al;
  float3 gd = Dir + pe / max(length(pe), 1e-3) * 0.12;
  float edge = min(min(fr, 1 - fr), abs(fr - 0.5)) * 13.0 / max(fw * 1.5, 1e-3);                              // soften the flip at ridge and valley over a pixel
  G = gd * ((fr < 0.5) ? -1.0 : 1.0) * saturate(edge) * crease;
  float e0 = OgD::n(LP * 0.07 + 7.1);                                                                  // broad buckling on top, for crushed metal
  G += (float3(OgD::n(LP * 0.07 + 7.1 + float3(0.25, 0, 0)), OgD::n(LP * 0.07 + 7.1 + float3(0, 0.25, 0)), OgD::n(LP * 0.07 + 7.1 + float3(0, 0, 0.25))) - e0) * 3.0 * smoothstep(6.0, 20.0, Dep) * K;
}
return G;
"""
# Pixel stage, step 2: what the damage and the dirt do to the surface. KIND: 0 paint, 1 other opaque, 2 glass.
DMG_PS = DMG_LIB + """
float3 col = C; Rough = R; Metal = Mt; CC = Cc; CCR = Ccr; EmK = 1; Op = O; Nrm = NT;
if (KIND == 2) {
  float sh = saturate(Sh);
  if (GS > 0.003 || sh > 0.003) {
    float w = 0;
    if (GS > 0.003) {
      // Laminated glass cracks from the point of impact: long radial cracks, short ones joining them in rings, crazed
      // solid in the middle. It stays in its frame; beyond the web it stays clear.
      float3 nl = normalize(NL); float3 up = abs(nl.z) > 0.9 ? float3(1, 0, 0) : float3(0, 0, 1);
      float3 a1 = normalize(cross(nl, up)); float3 a2 = cross(nl, a1);
      float x = dot(GQ, a1), y = dot(GQ, a2); float r = length(float2(x, y)) + 0.001;
      float px = fwidth(r) + 0.01;
      float reach = 22.0 + 130.0 * GS;
      float fade = saturate(1 - r / reach); fade *= fade;
      float Nr = 26.0; float av = (atan2(y, x) / 6.2831853 + 0.5) * Nr + (OgD::n(float3(r * 0.06, 0.0, 3.3)) - 0.5) * 0.7;
      float bid = floor(av + 0.5); float da = abs(av - bid) / Nr * 6.2831853 * r;
      float rad = (1 - smoothstep(0.05, 0.05 + px, da)) * step(r, reach * (0.3 + 0.7 * OgD::h1(bid * 3.7 + 1.0)));
      float sid = floor(av); float sp = 4.0 + 9.0 * OgD::h1(sid + 5.0) + r * 0.08;
      float rv = r / sp + OgD::h1(sid * 1.3 + 9.0); float rid = floor(rv + 0.5);
      float ring = (1 - smoothstep(0.04, 0.04 + px, abs(rv - rid) * sp)) * step(OgD::h1(rid * 7.1 + sid * 13.3), 0.12 + 0.75 * fade) * step(r, reach * 0.8);
      float crush = (1 - smoothstep(3.0 + 14.0 * GS, 8.0 + 26.0 * GS, r)) * (0.55 + 0.45 * OgD::n(LP * 1.3));
      float frostD = smoothstep(15.0, 24.0, GEff);                                  // the pane itself is caved in here
      w = max(max(rad, ring) * saturate(fade * 3.0 + 0.3) * saturate(0.08 / px + 0.35), max(crush, frostD));
    }
    if (sh > 0.003) {
      // The whole pane, whatever hit it: fine crazing that only frosts over once it is really gone.
      float e = min(OgD::crack(LP * 0.16), OgD::crack(LP * 0.45 + 3.7) * 1.6);
      float web = (1 - smoothstep(0.0, 0.02 + 0.06 * sh, e)) * saturate(sh * 1.4);
      float frost = smoothstep(0.6, 1.0, sh) * (0.6 + 0.4 * OgD::n(LP * 0.8));
      w = max(w, max(web, frost));
    }
    w = saturate(w);
    col = lerp(col, float3(0.80, 0.84, 0.84), w); Rough = lerp(Rough, 0.8, w); Op = lerp(Op, 0.95, w);
  }
} else if (Eff > 0.003) {
  // Scratches run along the way the car and the obstacle slid past each other: across the push, level with the road.
  float3 sdir = cross(Dir, float3(0, 0, 1)); float sl = length(sdir); sdir = sl > 0.2 ? sdir / sl : float3(1, 0, 0);
  float t = dot(Q, sdir);
  float c = Q.z + 0.35 * dot(Q, Dir) + (OgD::n(float3(t * 0.02, 0.0, 1.7)) - 0.5) * 1.4;
  float px = fwidth(c);
  float zone = smoothstep(0.0, 0.45, K);
  float light = saturate(Dep / 2.0), dent = smoothstep(2.0, 6.0, Dep), crush = smoothstep(8.0, 18.0, Dep);
  float grp = OgD::n(float3(c * 0.07, t * 0.008, 4.4));                               // they come in bands
  float haze = OgD::lines(c, t, 1.5, 0.10, (0.2 + 0.55 * grp) * light, px, 1.0) * zone;
  float mid = OgD::lines(c + 3.3, t, 0.55, 0.22, (0.1 + 0.5 * grp) * max(light * 0.45, dent), px, 2.0) * zone;
  float gouge = OgD::lines(c + 7.7, t, 0.16, 0.7, (0.05 + 0.45 * grp) * dent, px, 3.0) * zone;
  // Crushed: paint flakes off along the fold ridges; the valleys sit in their own shadow.
  float flake = smoothstep(0.8, 0.97, Tri + (OgD::n(LP * 0.3) - 0.5) * 0.5) * smoothstep(0.42, 0.6, OgD::n(LP * 0.06 + 2.0)) * crush * smoothstep(0.1, 0.5, K);   // in patches, not along every ridge
  float fwTri = saturate(1.5 - fwidth(Tri) * 5.0); flake *= fwTri;
  float valley = (1 - Tri) * (1 - Tri) * smoothstep(3.0, 10.0, Dep) * smoothstep(0.05, 0.4, K) * fwTri;
  float through = max(mid, gouge);                                                    // down to what is under the paint
  if (KIND == 0) {
    float bare = max(flake, gouge * step(0.55, grp) * dent);
    col = lerp(col, lerp(col, float3(0.85, 0.85, 0.85), 0.45), haze * 0.85);          // clear coat scuffed pale
    col = lerp(col, float3(0.33, 0.33, 0.31), through);                               // primer
    col = lerp(col, float3(0.56, 0.57, 0.59), bare);                                  // steel
    col *= lerp(1.0, 0.88, zone * dent) * (1 - 0.18 * valley);
    Metal = lerp(Metal, 1.0, bare);
    Rough = lerp(lerp(lerp(Rough, Rough + 0.18, zone * dent), 0.68, max(through, haze * 0.6)), 0.36, bare);
    CC = CC * (1 - saturate(max(max(0.85 * zone * saturate(Dep / 5.0), haze), max(through, bare))));
    CCR = lerp(CCR, 0.4, zone * saturate(Dep / 4.0));
  } else {
    // Bumpers, trim, lamps: plastic scuffs dull and pale, and tears dark where it folds. No metal underneath.
    float scuff = saturate(haze * 0.7 + through);
    col = lerp(col, col * 0.45 + 0.11, scuff);
    col *= lerp(1.0, 0.8, zone * dent) * (1 - 0.5 * valley) * (1 - 0.6 * flake);
    Rough = lerp(lerp(Rough, Rough + 0.2, zone * dent), 0.86, max(scuff, flake));
  }
  EmK = 1 - smoothstep(3.0, 9.0, Eff);                                                // a lamp inside a real dent is broken
  Nrm = normalize(float3(NT.xy - GT.xy * 0.45, NT.z));
}
if (Dt > 0.003) {
  // Road film: thick along the sills, thinning upwards, thrown higher the dirtier it gets.
  float g = saturate(Dt * (1.25 - LP.z / (28.0 + 75.0 * Dt)) * (0.55 + 0.9 * OgD::n(LP * 0.07)) + Dt * 0.12 * OgD::n(LP * 0.5));
  col = lerp(col, float3(0.085, 0.072, 0.055), g * ((KIND == 2) ? 0.7 : 1.0)); Rough = lerp(Rough, 0.93, g); Metal *= 1 - g; CC *= 1 - g;
  if (KIND == 2) Op = lerp(Op, 0.9, g * 0.7);
}
return col;
"""


def car_master(name, shading=unreal.MaterialShadingModel.MSM_DEFAULT_LIT, blend=unreal.BlendMode.BLEND_OPAQUE, coat=False, glass=False):
    m = fresh(name, f'{MAT}/Car', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('shading_model', shading)
    m.set_editor_property('blend_mode', blend)
    m.set_editor_property('used_with_skeletal_mesh', True)
    m.set_editor_property('two_sided', glass)
    if glass:
        m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    S, V = unreal.MaterialExpressionScalarParameter, unreal.MaterialExpressionVectorParameter
    white = unreal.LinearColor(1, 1, 1, 1)
    base = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1500, -400, parameter_name='BaseTex', texture=BASE['T_White'])
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -2100, -150)
    dscale = node(m, S, -2100, -60, parameter_name='DetailScale', default_value=1.0)
    duv = node(m, unreal.MaterialExpressionMultiply, -1850, -120)
    mel.connect_material_expressions(uv, '', duv, 'A'); mel.connect_material_expressions(dscale, '', duv, 'B')
    detail = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1500, -150, parameter_name='DetailTex', texture=BASE['T_White'])
    mel.connect_material_expressions(duv, '', detail, 'UVs')
    use = node(m, S, -1500, 60, parameter_name='UseDetail', default_value=0.0)
    color = node(m, V, -1500, 140, parameter_name='Color', default_value=white)
    tint = node(m, V, -1500, 330, parameter_name='Tint', default_value=white)
    # Albedo before the game's tint: AC shows the detail texture wherever the diffuse texture's alpha is 0.
    alb = custom(m, 'return lerp(B, lerp(D, B, A), saturate(U)) * C;',
                 [('B', base, 'RGB'), ('A', base, 'A'), ('D', detail, 'RGB'), ('U', use, ''), ('C', color, '')], x=-1100, y=-250)
    if coat:
        # Paint: white tint = factory colour; any other tint is the new colour outright (a red tint over blue paint must be red).
        out = custom(m, 'float w = step(0.995, min(T.r, min(T.g, T.b))); return lerp(T, C, w);', [('C', alb, ''), ('T', tint, '')], x=-800, y=-250)
    else:
        out = node(m, unreal.MaterialExpressionMultiply, -800, -250)
        mel.connect_material_expressions(alb, '', out, 'A'); mel.connect_material_expressions(tint, '', out, 'B')

    maps = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1500, 520, parameter_name='MapsTex', texture=BASE['T_WhiteLinear'],
                sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    rlo = node(m, S, -1500, 720, parameter_name='RoughLow', default_value=0.3)
    rhi = node(m, S, -1500, 800, parameter_name='RoughHigh', default_value=0.6)
    lrp = node(m, unreal.MaterialExpressionLinearInterpolate, -1100, 650)
    mel.connect_material_expressions(rhi, '', lrp, 'A'); mel.connect_material_expressions(rlo, '', lrp, 'B'); mel.connect_material_expressions(maps, 'G', lrp, 'Alpha')
    metal = node(m, S, -1100, 850, parameter_name='Metallic', default_value=0.0)

    nrm = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1500, 1000, parameter_name='NormalTex', texture=BASE['T_FlatNormal'],
               sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)

    emi = node(m, S, -1500, 1200, parameter_name='Emissive', default_value=0.0)
    emn = node(m, S, -1500, 1280, parameter_name='EmissiveNight', default_value=0.0)
    emt = node(m, V, -1500, 1360, parameter_name='EmissiveTint', default_value=white)
    glow = custom(m, 'return C * T * (E + EN * N);', [('C', alb, ''), ('T', emt, ''), ('E', emi, ''), ('EN', emn, ''), ('N', night(m, -1500, 1560), '')], x=-1000, y=1250)

    one = node(m, unreal.MaterialExpressionConstant, -800, 1640, r=1.0)
    cc = node(m, S, -800, 1700, parameter_name='ClearCoat', default_value=1.0) if coat else one
    ccr = node(m, S, -800, 1770, parameter_name='ClearCoatRoughness', default_value=0.03) if coat else one
    oc = one
    if blend == unreal.BlendMode.BLEND_MASKED:
        mel.connect_material_property(base, 'A', MP.MP_OPACITY_MASK)
        m.set_editor_property('opacity_mask_clip_value', 0.35)
    if glass:
        op = node(m, S, -1500, 1900, parameter_name='Opacity', default_value=0.35)
        au = node(m, S, -1500, 1980, parameter_name='AlphaUse', default_value=1.0)
        fres = node(m, unreal.MaterialExpressionFresnel, -1500, 2060, exponent=3.5, base_reflect_fraction=0.0)
        vn_ = node(m, unreal.MaterialExpressionVertexNormalWS, -2000, 2100); sgn = node(m, unreal.MaterialExpressionTwoSidedSign, -2000, 2200)
        vnf = node(m, unreal.MaterialExpressionMultiply, -1750, 2100)   # glass is two-sided: face the normal at the viewer on back faces too
        mel.connect_material_expressions(vn_, '', vnf, 'A'); mel.connect_material_expressions(sgn, '', vnf, 'B')
        mel.connect_material_expressions(vnf, '', fres, 'Normal')   # not the pixel normal: that now depends on this opacity (damage)
        depth = node(m, unreal.MaterialExpressionPixelDepth, -1500, 2200)
        # Straight on: Opacity (or the texture's own alpha if that is more). Edge on: nearly a mirror. From inside the car
        # (surface closer than about 1.5 m to the eye): almost clear, so the cockpit view is not dimmed.
        oc = custom(m, 'float o = max(Op, A * AU); o = lerp(o, 0.93, saturate(F)); float nearK = saturate((Dp - 90.0) / 160.0); return lerp(min(o, 0.07 + 0.25 * A * AU), o, nearK);',
                    [('Op', op, ''), ('A', base, 'A'), ('AU', au, ''), ('F', fres, ''), ('Dp', depth, '')], x=-1000, y=1950, out_type=F1)
        mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -800, 2250, r=1.0), '', MP.MP_SPECULAR)
    # ---- damage and dirt (see the header). Car-space position of the undeformed surface, for both shader stages.
    wp = node(m, unreal.MaterialExpressionWorldPosition, -2600, 2500, world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    lp = node(m, unreal.MaterialExpressionTransformPosition, -2350, 2500,
              transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD, transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
    mel.connect_material_expressions(wp, '', lp, '')
    zero = unreal.LinearColor(0, 0, 0, 0)
    # OG_DENT_TEST="x,y,z,radius;dx,dy,dz,depth|x,y,z,radius;dx,dy,dz,depth|..." bakes up to eight dents in as the
    # defaults, to look at the material without the game's damage model. Rebuild without it to restore zero defaults.
    test = [[tuple(float(v) for v in part.split(',')) for part in one.split(';')] for one in os.environ.get('OG_DENT_TEST', '').split('|') if one]
    dents = []
    for i in range(N_DENTS):
        for k, pre in enumerate(('Dent', 'DentDir')):
            p = node(m, V, -2350, 2650 + (i * 2 + k) * 190, parameter_name=f'{pre}{i}', default_value=unreal.LinearColor(*test[i][k]) if i < len(test) else zero)
            ap = node(m, unreal.MaterialExpressionAppendVector, -2100, 2650 + (i * 2 + k) * 190)
            mel.connect_material_expressions(p, 'RGB', ap, 'A'); mel.connect_material_expressions(p, 'A', ap, 'B')
            dents.append((('D' if k == 0 else 'R') + str(i), ap, ''))
    dents.sort(key=lambda t: (t[0][0] != 'D', int(t[0][1:])))
    off = custom(m, DENT_VS, [('LP', lp, '')] + dents, x=-1700, y=2600)
    w_off = node(m, unreal.MaterialExpressionTransform, -1400, 2600,
                 transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL, transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    mel.connect_material_expressions(off, '', w_off, '')
    mel.connect_material_property(w_off, '', MP.MP_WORLD_POSITION_OFFSET)
    sel = custom(m, DENT_SEL, [('LP', lp, '')] + dents,
                 outputs=[('Eff', F1), ('K', F1), ('Dep', F1), ('Tri', F1), ('Dir', F3), ('Q', F3), ('GQ', F3), ('GS', F1), ('GEff', F1)], x=-1700, y=3100)
    g_t = node(m, unreal.MaterialExpressionTransform, -1400, 3100,
               transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL, transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    mel.connect_material_expressions(sel, '', g_t, '')
    if glass:
        nl = node(m, unreal.MaterialExpressionTransform, -1400, 3300,
                  transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD, transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
        mel.connect_material_expressions(vn_, '', nl, '')
    else:
        nl = node(m, unreal.MaterialExpressionConstant3Vector, -1400, 3300, constant=unreal.LinearColor(0, 0, 1, 0))
    dirt = node(m, S, -1700, 3400, parameter_name='Dirt', default_value=0.0)
    shat = node(m, S, -1700, 3480, parameter_name='Shatter', default_value=0.0) if glass else node(m, unreal.MaterialExpressionConstant, -1700, 3480, r=0.0)
    kind = 0 if coat else 2 if glass else 1
    surf = custom(m, DMG_PS.replace('KIND', str(kind)),
                  [('LP', lp, ''), ('C', out, ''), ('R', lrp, ''), ('Mt', metal, ''), ('Cc', cc, ''), ('Ccr', ccr, ''), ('O', oc, ''), ('NT', nrm, 'RGB'), ('Sh', shat, ''), ('Dt', dirt, ''),
                   ('Eff', sel, 'Eff'), ('K', sel, 'K'), ('Dep', sel, 'Dep'), ('Tri', sel, 'Tri'), ('Dir', sel, 'Dir'), ('Q', sel, 'Q'), ('GT', g_t, ''),
                   ('GQ', sel, 'GQ'), ('GS', sel, 'GS'), ('GEff', sel, 'GEff'), ('NL', nl, '')],
                  outputs=[('Rough', F1), ('Metal', F1), ('CC', F1), ('CCR', F1), ('EmK', F1), ('Op', F1), ('Nrm', F3)], x=-300, y=600)
    mel.connect_material_property(surf, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(surf, 'Rough', MP.MP_ROUGHNESS)
    mel.connect_material_property(surf, 'Metal', MP.MP_METALLIC)
    mel.connect_material_property(surf, 'Nrm', MP.MP_NORMAL)
    glow2 = node(m, unreal.MaterialExpressionMultiply, -100, 1250)
    mel.connect_material_expressions(glow, '', glow2, 'A'); mel.connect_material_expressions(surf, 'EmK', glow2, 'B')
    mel.connect_material_property(glow2, '', MP.MP_EMISSIVE_COLOR)
    if coat:
        ccm = node(m, unreal.MaterialExpressionMultiply, -100, 1700); ccrm = node(m, unreal.MaterialExpressionMultiply, -100, 1800)
        mel.connect_material_expressions(surf, 'CC', ccm, 'A'); mel.connect_material_expressions(one, '', ccm, 'B')
        mel.connect_material_expressions(surf, 'CCR', ccrm, 'A'); mel.connect_material_expressions(one, '', ccrm, 'B')
        unreal.OgEditorLib.connect_clear_coat(m, ccm, ccrm)
    if glass:
        mel.connect_material_property(surf, 'Op', MP.MP_OPACITY)
    finish(m)
    return m


CM = {
    'paint': car_master('M_CarPaint', unreal.MaterialShadingModel.MSM_CLEAR_COAT, coat=True),
    'lit': car_master('M_CarLit'),
    'masked': car_master('M_CarMasked', blend=unreal.BlendMode.BLEND_MASKED),
    'glass': car_master('M_CarGlass', blend=unreal.BlendMode.BLEND_TRANSLUCENT, glass=True),
}


def car_hidden():
    """Draws nothing. Goes on body-mesh slots whose geometry the game shows as a separate moving part (gauge needles)."""
    m = fresh('M_CarHidden', f'{MAT}/Car', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('used_with_skeletal_mesh', True)
    mel.connect_material_property(node(m, unreal.MaterialExpressionConstant, -300, 0, r=0.0), '', MP.MP_OPACITY_MASK)
    finish(m)
    return m


CM['hidden'] = car_hidden()
if _standalone:
    unreal.log('CARMASTERS rebuilt ' + ', '.join(v.get_name() for v in CM.values() if v))
