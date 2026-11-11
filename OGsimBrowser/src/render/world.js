import * as THREE from 'three';
import { RGBELoader } from 'three/addons/loaders/RGBELoader.js';

// Photographic assets (CC0, Poly Haven) live in public/assets/ph.
const ASSETS = '/assets/ph/';
const smoothstep = (a, b, x) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t); };
const lerp = (a, b, t) => a + (b - a) * t;

function rng(seed) {
  let s = seed >>> 0;
  return () => { s = (s + 0x6d2b79f5) | 0; let t = Math.imul(s ^ (s >>> 15), 1 | s); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
}

// Smooth value noise for terrain tint and ridge silhouettes.
function makeNoise(rand) {
  const P = new Float32Array(4096);
  for (let i = 0; i < 4096; i++) P[i] = rand();
  const at = (x, y) => P[((x & 63) + (y & 63) * 64) & 4095];
  const n2 = (x, y) => {
    const xi = Math.floor(x), yi = Math.floor(y), fx = x - xi, fy = y - yi;
    const u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy);
    return lerp(lerp(at(xi, yi), at(xi + 1, yi), u), lerp(at(xi, yi + 1), at(xi + 1, yi + 1), u), v);
  };
  return (x, y, oct = 4) => { let a = 0.5, f = 1, s = 0, n = 0; for (let o = 0; o < oct; o++) { s += a * n2(x * f, y * f); n += a; a *= 0.5; f *= 2.03; } return s / n; };
}

function canvasTex(w, h, draw, repeat) {
  const cv = document.createElement('canvas');
  cv.width = w; cv.height = h;
  draw(cv.getContext('2d'), w, h);
  const tex = new THREE.CanvasTexture(cv);
  tex.colorSpace = THREE.SRGBColorSpace;
  tex.anisotropy = 8;
  if (repeat) tex.wrapS = tex.wrapT = THREE.RepeatWrapping;
  return tex;
}

const texLoader = new THREE.TextureLoader();
async function loadTex(name, srgb, aniso) {
  const t = await texLoader.loadAsync(ASSETS + name);
  if (srgb) t.colorSpace = THREE.SRGBColorSpace;
  t.wrapS = t.wrapT = THREE.RepeatWrapping;
  t.anisotropy = aniso;
  return t;
}
async function loadPBR(prefix, aniso, repeat) {
  const [map, normalMap, roughnessMap] = await Promise.all([
    loadTex(`${prefix}_diff.jpg`, true, aniso), loadTex(`${prefix}_nor.jpg`, false, aniso), loadTex(`${prefix}_rough.jpg`, false, aniso),
  ]);
  if (repeat) for (const t of [map, normalMap, roughnessMap]) t.repeat.set(repeat[0], repeat[1]);
  return { map, normalMap, roughnessMap };
}

/** Brightest texel of the equirect HDR = sun direction; also returns the average horizon colour for fog. */
function analyseSky(tex) {
  const { data, width: w, height: h } = tex.image;
  const val = data instanceof Float32Array ? (v) => v : THREE.DataUtils.fromHalfFloat;
  let best = -1, bx = 0, by = 0;
  for (let y = 0; y < h / 2; y += 3) {
    for (let x = 0; x < w; x += 3) {
      const i = (y * w + x) * 4, l = val(data[i]) + val(data[i + 1]) + val(data[i + 2]);
      if (l > best) { best = l; bx = x; by = y; }
    }
  }
  const el = Math.abs((0.5 - (by + 0.5) / h) * Math.PI), phi = ((bx + 0.5) / w - 0.5) * Math.PI * 2;
  const sunDir = new THREE.Vector3(Math.cos(el) * Math.cos(phi), Math.sin(el), Math.cos(el) * Math.sin(phi));
  const haze = new THREE.Color(0, 0, 0);
  const row = Math.floor(h * 0.47);
  let n = 0;
  for (let x = 0; x < w; x += 16) { const i = (row * w + x) * 4; haze.r += Math.min(4, val(data[i])); haze.g += Math.min(4, val(data[i + 1])); haze.b += Math.min(4, val(data[i + 2])); n++; }
  haze.multiplyScalar(1 / n);
  return { sunDir, haze };
}

/**
 * Strip of quads following the track between two lateral offsets.
 * latA / latB: number or (i) => number. vertical: wall at latA from y0 to y1. worldUV: tile by world position.
 */
function ribbon(T, latA, latB, o = {}) {
  const n = T.n, i0 = o.i0 ?? 0, rows = (o.i1 ?? n) - i0 + 1;
  const pos = new Float32Array(rows * 6), uv = new Float32Array(rows * 4);
  const fa = typeof latA === 'function' ? latA : () => latA;
  const fb = typeof latB === 'function' ? latB : () => latB;
  const yOff = o.yOff ?? 0, vScale = o.vScale ?? 10;
  for (let r = 0; r < rows; r++) {
    const i = (((i0 + r) % n) + n) % n;
    const a = fa(i), b = o.vertical ? a : fb(i);
    const ya = T.heightAt(i, a, 0) + (o.vertical ? o.y0 : yOff), yb = T.heightAt(i, b, 0) + (o.vertical ? o.y1 : yOff);
    const xa = T.px[i] + T.rx[i] * a, za = T.pz[i] + T.rz[i] * a, xb = T.px[i] + T.rx[i] * b, zb = T.pz[i] + T.rz[i] * b;
    pos.set([xa, ya, za, xb, yb, zb], r * 6);
    if (o.worldUV) uv.set([xa / o.worldUV, za / o.worldUV, xb / o.worldUV, zb / o.worldUV], r * 4);
    else { const v = ((i0 + r) * T.ds) / vScale; uv.set([0, v, 1, v], r * 4); }
  }
  const idx = [];
  for (let r = 0; r < rows - 1; r++) { const A = 2 * r; idx.push(A, A + 1, A + 2, A + 1, A + 3, A + 2); }
  let geo = new THREE.BufferGeometry();
  geo.setAttribute('position', new THREE.BufferAttribute(pos, 3));
  geo.setAttribute('uv', new THREE.BufferAttribute(uv, 2));
  geo.setIndex(idx);
  if (o.quadColor) {
    geo = geo.toNonIndexed();
    const col = new Float32Array((rows - 1) * 18);
    const c = new THREE.Color();
    for (let r = 0; r < rows - 1; r++) { c.set(o.quadColor(i0 + r)); for (let k = 0; k < 6; k++) col.set([c.r, c.g, c.b], r * 18 + k * 3); }
    geo.setAttribute('color', new THREE.BufferAttribute(col, 3));
  }
  geo.computeVertexNormals();
  return geo;
}

/** Two crossed upright quads using the [u0, u1] slice of a tree render. Normals point up so lighting stays even. */
function crossQuad(u0, u1) {
  const g = new THREE.BufferGeometry();
  const pos = [], uv = [], nor = [], idx = [];
  for (let k = 0; k < 2; k++) {
    const ax = k ? 0 : 0.5, az = k ? 0.5 : 0, b = k * 4;
    pos.push(-ax, 0, -az, ax, 0, az, ax, 1, az, -ax, 1, -az);
    uv.push(u0, 0, u1, 0, u1, 1, u0, 1);
    for (let j = 0; j < 4; j++) nor.push(0, 1, 0);
    idx.push(b, b + 1, b + 2, b, b + 2, b + 3);
  }
  g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3));
  g.setAttribute('uv', new THREE.Float32BufferAttribute(uv, 2));
  g.setAttribute('normal', new THREE.Float32BufferAttribute(nor, 3));
  g.setIndex(idx);
  return g;
}

export async function buildWorld(scene, renderer, T) {
  const rand = rng(1337);
  const noise = makeNoise(rand);
  const { halfWidth: hw, kerbWidth: kw, wallLat, n } = T;
  const aniso = Math.min(16, renderer.capabilities.getMaxAnisotropy());

  const [sky, asphalt, grass, concrete, firTex, pineTex, leafTex] = await Promise.all([
    new RGBELoader().loadAsync(ASSETS + 'sky_4k.hdr'),
    loadPBR('asphalt', aniso, [3.5, 1]), loadPBR('grass', aniso), loadPBR('concrete', aniso),
    loadTex('fir_tree_01.png', true, 4), loadTex('pine_tree_01.png', true, 4), loadTex('tree_small_02.png', true, 4),
  ]);

  // ---------- Sky, sun, atmosphere ----------
  sky.mapping = THREE.EquirectangularReflectionMapping;
  const { sunDir, haze } = analyseSky(sky);
  scene.background = sky;
  const pmrem = new THREE.PMREMGenerator(renderer);
  scene.environment = pmrem.fromEquirectangular(sky).texture;
  pmrem.dispose();
  scene.environmentIntensity = 0.85;
  scene.fog = new THREE.FogExp2(haze, 0.00042);

  const sun = new THREE.DirectionalLight(0xfff0dc, 3.4);
  sun.castShadow = true;
  sun.shadow.mapSize.set(4096, 4096);
  const sc = sun.shadow.camera;
  sc.left = -55; sc.right = 55; sc.top = 55; sc.bottom = -55; sc.near = 10; sc.far = 340;
  sun.shadow.bias = -0.0003; sun.shadow.normalBias = 0.03;
  scene.add(sun, sun.target);

  // ---------- Materials ----------
  const roadMat = new THREE.MeshStandardMaterial({ ...asphalt, color: 0xffffff, roughness: 1, metalness: 0, normalScale: new THREE.Vector2(1.2, 1.2) });
  const grassTint = 0x9fbf6a;
  const vergeMat = new THREE.MeshStandardMaterial({ ...grass, color: grassTint, roughness: 1 });
  const terrainMat = new THREE.MeshStandardMaterial({ ...grass, color: grassTint, roughness: 1, vertexColors: true });
  const overlay = { polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -2 };
  const paintMaps = { normalMap: asphalt.normalMap, roughnessMap: asphalt.roughnessMap };
  const lineMat = new THREE.MeshStandardMaterial({ color: 0xdcdcd6, roughness: 0.9, ...paintMaps, ...overlay });
  const kerbMat = new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.85, normalMap: concrete.normalMap });
  const wallMat = new THREE.MeshStandardMaterial({ ...concrete, vertexColors: true, roughness: 1, side: THREE.DoubleSide });
  const rubberMat = new THREE.MeshBasicMaterial({ color: 0x050505, transparent: true, opacity: 0.3, depthWrite: false, ...overlay });

  const add = (geo, mat, shadow = true) => { const m = new THREE.Mesh(geo, mat); m.receiveShadow = shadow; scene.add(m); return m; };

  // ---------- Track surface ----------
  add(ribbon(T, -hw, hw, { vScale: 4 }), roadMat);
  add(ribbon(T, (i) => T.line[i] - 1.6, (i) => T.line[i] + 1.6, { yOff: 0.012 }), rubberMat, false);
  add(ribbon(T, -hw + 0.2, -hw + 0.4, { yOff: 0.015, vScale: 4 }), lineMat);
  add(ribbon(T, hw - 0.4, hw - 0.2, { yOff: 0.015, vScale: 4 }), lineMat);
  const kerbCol = (i) => (Math.floor(i / 2) % 2 ? 0xcfcfc8 : 0xa81d14);
  add(ribbon(T, -hw - kw, -hw, { quadColor: kerbCol, yOff: 0.01, vScale: 2 }), kerbMat);
  add(ribbon(T, hw, hw + kw, { quadColor: kerbCol, yOff: 0.01, vScale: 2 }), kerbMat);
  add(ribbon(T, -wallLat - 1, -hw - kw, { worldUV: 5 }), vergeMat);
  add(ribbon(T, hw + kw, wallLat + 1, { worldUV: 5 }), vergeMat);

  const PANELS = [0xffffff, 0xffffff, 0xffffff, 0xd9480f, 0xffffff, 0xffffff, 0x22252b, 0xffffff, 0x1790c4, 0xffffff];
  const wallCol = (i) => PANELS[Math.floor(i / 6) % PANELS.length];
  const fenceTex = canvasTex(64, 64, (g) => {
    g.clearRect(0, 0, 64, 64);
    g.strokeStyle = 'rgba(190,195,200,0.95)'; g.lineWidth = 2.2;
    for (let k = -64; k < 128; k += 16) { g.beginPath(); g.moveTo(k, 0); g.lineTo(k + 64, 64); g.moveTo(k + 64, 0); g.lineTo(k, 64); g.stroke(); }
  }, true);
  fenceTex.repeat.set(10, 1);
  const fenceMat = new THREE.MeshStandardMaterial({ map: fenceTex, transparent: true, depthWrite: false, side: THREE.DoubleSide, metalness: 0.7, roughness: 0.45 });
  const posts = new THREE.InstancedMesh(new THREE.CylinderGeometry(0.05, 0.05, 3.1, 6), new THREE.MeshStandardMaterial({ color: 0x8b9096, metalness: 0.8, roughness: 0.45 }), Math.ceil(n / 3) * 2);
  const M = new THREE.Matrix4(), Q = new THREE.Quaternion(), V = new THREE.Vector3(), Sc = new THREE.Vector3(1, 1, 1);
  let pc = 0;
  for (const s of [-1, 1]) {
    add(ribbon(T, s * wallLat, 0, { vertical: true, y0: -0.6, y1: 1.15, quadColor: wallCol, vScale: 2.2 }), wallMat).castShadow = true;
    add(ribbon(T, s * (wallLat + 0.15), 0, { vertical: true, y0: 1.15, y1: 3.6, vScale: 2.45 }), fenceMat, false);
    for (let i = 0; i < n; i += 3) {
      const lat = s * (wallLat + 0.15);
      M.compose(V.set(T.px[i] + T.rx[i] * lat, T.heightAt(i, lat, 0) + 2.1, T.pz[i] + T.rz[i] * lat), Q.identity(), Sc.set(1, 1, 1));
      posts.setMatrixAt(pc++, M);
    }
  }
  posts.count = pc;
  scene.add(posts);

  const chk = canvasTex(128, 32, (g) => {
    for (let x = 0; x < 16; x++) for (let y = 0; y < 4; y++) { g.fillStyle = (x + y) % 2 ? '#e4e4e0' : '#0d0e10'; g.fillRect(x * 8, y * 8, 8, 8); }
  });
  add(ribbon(T, -hw, hw, { i0: 0, i1: 2, yOff: 0.02, vScale: 4 }), new THREE.MeshStandardMaterial({ map: chk, roughness: 0.9, ...paintMaps, ...overlay }));

  // ---------- Terrain ----------
  const coarse = [];
  for (let i = 0; i < n; i += 6) coarse.push(i);
  const meanY = 8, farY = -6;
  const nearest = (x, z) => {
    let bi = 0, bd = Infinity;
    for (const i of coarse) { const dx = x - T.px[i], dz = z - T.pz[i], d = dx * dx + dz * dz; if (d < bd) { bd = d; bi = i; } }
    if (bd < 90000) for (let j = -6; j <= 6; j++) { const i = (bi + j + n) % n; const dx = x - T.px[i], dz = z - T.pz[i], d = dx * dx + dz * dz; if (d < bd) { bd = d; bi = i; } }
    return [bi, Math.sqrt(bd)];
  };
  const B = T.bounds, pad = 1500;
  const terrainH = (x, z) => {
    const [i, d] = nearest(x, z);
    const lat = Math.max(-wallLat, Math.min(wallLat, (x - T.px[i]) * T.rx[i] + (z - T.pz[i]) * T.rz[i]));
    const base = T.py[i] - lat * T.bank[i] - 0.9;
    const t1 = smoothstep(wallLat + 4, 80, d), t2 = smoothstep(wallLat + 6, 170, d);
    const hills = 46 * (noise(x * 0.0035 + 40, z * 0.0035 + 40, 5) - 0.5) + 60 * smoothstep(250, 900, d) * (noise(x * 0.0012, z * 0.0012, 3) - 0.35);
    const out = Math.max(B.minX - x, x - B.maxX, B.minZ - z, z - B.maxZ);
    return lerp(lerp(base, meanY, t1) + hills * t2, farY, smoothstep(pad - 450, pad - 40, out));
  };
  const tw = B.maxX - B.minX + pad * 2, th = B.maxZ - B.minZ + pad * 2;
  const tGeo = new THREE.PlaneGeometry(tw, th, Math.round(tw / 11), Math.round(th / 11));
  tGeo.rotateX(-Math.PI / 2);
  tGeo.translate((B.minX + B.maxX) / 2, 0, (B.minZ + B.maxZ) / 2);
  const tp = tGeo.attributes.position, tuv = tGeo.attributes.uv;
  const tcol = new Float32Array(tp.count * 3);
  for (let i = 0; i < tp.count; i++) {
    const x = tp.getX(i), z = tp.getZ(i);
    tp.setY(i, terrainH(x, z));
    tuv.setXY(i, x / 5, z / 5);
    // Macro colour variation hides the texture tiling: lusher and drier patches.
    const a = noise(x * 0.012, z * 0.012, 3), b = noise(x * 0.05 + 9, z * 0.05 + 9, 2);
    const k = 0.72 + 0.5 * a;
    tcol.set([k * (1.0 + 0.25 * (b - 0.5)), k, k * (0.82 + 0.3 * a)], i * 3);
  }
  tGeo.setAttribute('color', new THREE.BufferAttribute(tcol, 3));
  tGeo.computeVertexNormals();
  add(tGeo, terrainMat);

  const ground = new THREE.Mesh(new THREE.CircleGeometry(5200, 48).rotateX(-Math.PI / 2), new THREE.MeshStandardMaterial({ color: 0x4d5a36, roughness: 1 }));
  ground.position.set((B.minX + B.maxX) / 2, farY - 0.5, (B.minZ + B.maxZ) / 2);
  scene.add(ground);

  // Distant ridgelines, left to the fog for aerial perspective
  const ridge = (radius, base, amp, seed, color) => {
    const segs = 420, pos = [], idx = [];
    for (let i = 0; i <= segs; i++) {
      const a = (i / segs) * Math.PI * 2, wrap = Math.cos(a) * 3 + seed, wrapz = Math.sin(a) * 3 + seed;
      const hgt = base + amp * (0.25 + noise(wrap * 2.2, wrapz * 2.2, 5)) ** 1.6;
      const x = ground.position.x + Math.cos(a) * radius, z = ground.position.z + Math.sin(a) * radius;
      pos.push(x, farY - 20, z, x - Math.cos(a) * hgt * 0.9, farY + hgt, z - Math.sin(a) * hgt * 0.9);
      if (i < segs) { const k = i * 2; idx.push(k, k + 1, k + 2, k + 1, k + 3, k + 2); }
    }
    const g = new THREE.BufferGeometry();
    g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3));
    g.setIndex(idx); g.computeVertexNormals();
    scene.add(new THREE.Mesh(g, new THREE.MeshStandardMaterial({ color, roughness: 1, side: THREE.DoubleSide })));
  };
  ridge(2700, 60, 300, 11, 0x3d4a35);
  ridge(3900, 120, 620, 47, 0x4a5346);

  // ---------- Trees (photo billboards) ----------
  // No mipmaps: averaged alpha turns distant billboards into solid rectangles. MSAA alpha-to-coverage smooths the edges instead.
  const treeMat = (map) => {
    map.generateMipmaps = false; map.minFilter = THREE.LinearFilter;
    return new THREE.MeshStandardMaterial({ map, alphaTest: 0.5, alphaToCoverage: true, side: THREE.DoubleSide, roughness: 1, color: 0xf2f4ea });
  };
  const firMat = treeMat(firTex), pineMat = treeMat(pineTex), leafMat = treeMat(leafTex);
  const KINDS = [
    { mat: firMat, u: [0.0, 0.37], h: [19, 29], aspect: 0.35 }, { mat: firMat, u: [0.35, 0.67], h: [14, 22], aspect: 0.31 },
    { mat: firMat, u: [0.66, 1.0], h: [14, 22], aspect: 0.33 }, { mat: pineMat, u: [0.0, 0.36], h: [15, 24], aspect: 0.38 },
    { mat: pineMat, u: [0.33, 0.68], h: [13, 20], aspect: 0.37 }, { mat: pineMat, u: [0.64, 1.0], h: [14, 22], aspect: 0.38 },
    { mat: leafMat, u: [0, 1], h: [8, 13], aspect: 0.68 },
  ];
  const PER = 620;
  const groves = KINDS.map((k) => {
    const m = new THREE.InstancedMesh(crossQuad(k.u[0], k.u[1]), k.mat, PER);
    m.castShadow = true; m.count = 0;
    scene.add(m);
    return m;
  });
  const E = new THREE.Euler();
  let guard = 0, total = 0;
  while (total < PER * KINDS.length && guard++ < 90000) {
    const x = B.minX - 420 + rand() * (B.maxX - B.minX + 840), z = B.minZ - 420 + rand() * (B.maxZ - B.minZ + 840);
    const d = nearest(x, z)[1];
    if (d < wallLat + 8) continue;
    const density = noise(x * 0.009 + 5, z * 0.009 + 5, 3);
    if (density < 0.46 && !(d < 60 && rand() < 0.12)) continue; // forests in clumps, a few loners near the track
    const ki = density > 0.6 ? Math.floor(rand() * 6) : Math.floor(rand() * 7);
    const g = groves[ki], k = KINDS[ki];
    if (g.count >= PER) continue;
    const h = k.h[0] + rand() * (k.h[1] - k.h[0]), wdt = h * k.aspect;
    M.compose(V.set(x, terrainH(x, z) - h * 0.04, z), Q.setFromEuler(E.set(0, rand() * Math.PI, 0)), Sc.set(wdt, h, wdt));
    g.setMatrixAt(g.count++, M);
    total++;
  }

  // ---------- Trackside structures ----------
  const frame = (i, lat = 0) => {
    const g = new THREE.Group();
    const k = ((i % n) + n) % n;
    g.position.set(T.px[k] + T.rx[k] * lat, T.py[k], T.pz[k] + T.rz[k] * lat);
    g.rotation.y = -T.heading[k];
    scene.add(g);
    return g;
  };
  const steel = new THREE.MeshStandardMaterial({ color: 0x2a2d33, roughness: 0.45, metalness: 0.8 });
  const box = (g, w, h, d, x, y, z, mat) => { const m = new THREE.Mesh(new THREE.BoxGeometry(w, h, d), mat); m.position.set(x, y, z); m.castShadow = m.receiveShadow = true; g.add(m); return m; };
  const signTex = (text, bg, fg) => canvasTex(1024, 128, (g, w, h) => {
    g.fillStyle = bg; g.fillRect(0, 0, w, h);
    g.fillStyle = fg; g.font = 'italic 800 80px system-ui, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
    const reps = Math.max(1, Math.floor(w / (g.measureText(text).width + 120)));
    for (let k = 0; k < reps; k++) g.fillText(text, (w * (k + 0.5)) / reps, h / 2 + 4);
  });
  const gantry = (i, text, bg, fg) => {
    const g = frame(i), span = wallLat - 0.6;
    for (const s of [-1, 1]) { box(g, 0.5, 9.4, 0.5, s * span, 4.7, 0, steel); box(g, 0.5, 9.4, 0.5, s * span, 4.7, 1.6, steel); }
    box(g, span * 2 + 0.5, 0.35, 0.35, 0, 9.2, 0, steel); box(g, span * 2 + 0.5, 0.35, 0.35, 0, 9.2, 1.6, steel);
    box(g, span * 2 + 0.5, 0.35, 0.35, 0, 7.4, 0, steel); box(g, span * 2 + 0.5, 0.35, 0.35, 0, 7.4, 1.6, steel);
    const mat = new THREE.MeshStandardMaterial({ map: signTex(text, bg, fg), roughness: 0.55 });
    box(g, hw * 2 + 6, 1.6, 0.12, 0, 8.3, -0.2, [steel, steel, steel, steel, mat, mat]);
    box(g, hw * 2 + 6, 1.6, 0.12, 0, 8.3, 1.8, [steel, steel, steel, steel, mat, mat]);
    return g;
  };

  const sg = gantry(6, 'OGSIM', '#101216', '#ff5a1f');
  const lightMats = [];
  box(sg, 7.4, 1.5, 0.3, 0, 6.3, 1.85, steel);
  for (let k = 0; k < 5; k++) {
    const m = new THREE.MeshStandardMaterial({ color: 0x1a0505, emissive: 0xff1205, emissiveIntensity: 0 });
    for (const y of [6.0, 6.6]) { const s = new THREE.Mesh(new THREE.SphereGeometry(0.24, 14, 10), m); s.position.set((k - 2) * 1.35, y, 2.0); sg.add(s); }
    lightMats.push(m);
  }
  gantry(Math.round(n * 0.33), 'BOSON RING', '#f2f0ea', '#16181d');
  gantry(Math.round(n * 0.62), 'QUARK · LEPTON · GLUON', '#1cc8ff', '#0c1014');
  gantry(Math.round(n * 0.86), 'OGSIM', '#ff5a1f', '#101216');

  const crowd = canvasTex(512, 128, (g, w, h) => {
    g.fillStyle = '#23252b'; g.fillRect(0, 0, w, h);
    const cols = ['#c7502a', '#2a8fb5', '#d8d6cf', '#c9a52a', '#b53258', '#3d9c66', '#6d727e', '#3a3e48', '#8a6a55', '#1c1e23'];
    for (let i = 0; i < 9000; i++) { g.fillStyle = cols[Math.floor(rand() * cols.length)]; g.fillRect(rand() * w, rand() * h, 2, 3); }
  }, true);
  crowd.repeat.set(3, 1);
  const crowdMat = new THREE.MeshStandardMaterial({ map: crowd, roughness: 0.95 });
  const concMat = new THREE.MeshStandardMaterial({ ...concrete, roughness: 1 });
  const roofMat = new THREE.MeshStandardMaterial({ color: 0xd9d7d0, roughness: 0.4, metalness: 0.5, side: THREE.DoubleSide });
  const stand = (i, side) => {
    const g = frame(i, side * (wallLat + 6));
    for (let k = 0; k < 7; k++) box(g, 1.7, 1.2 + k * 1.05, 56, side * k * 1.7, (1.2 + k * 1.05) / 2, 0, [concMat, concMat, crowdMat, concMat, concMat, concMat]);
    box(g, 0.5, 11, 56, side * 12.2, 5.5, 0, concMat);
    const roof = box(g, 15, 0.25, 58, side * 5.2, 11.6, 0, roofMat); roof.rotation.z = side * 0.14;
    for (const z of [-27, -9, 9, 27]) box(g, 0.35, 12.4, 0.35, side * 11.6, 6.2, z, steel);
  };
  stand(n - 70, -1); stand(n - 38, -1); stand(n - 6, -1); stand(30, -1); stand(70, 1);
  const pitTex = canvasTex(1024, 128, (g, w, h) => {
    g.fillStyle = '#d6d4cd'; g.fillRect(0, 0, w, h);
    g.fillStyle = '#12161c'; g.fillRect(0, 10, w, 30);
    g.fillStyle = 'rgba(120,160,190,0.35)'; for (let k = 0; k < 64; k++) g.fillRect(k * 16 + 1, 12, 13, 26);
    for (let k = 0; k < 16; k++) { g.fillStyle = k % 2 ? '#30343c' : '#b8431a'; g.fillRect(k * 64 + 6, 62, 52, 66); }
  });
  const pitMat = new THREE.MeshStandardMaterial({ map: pitTex, roughness: 0.55, metalness: 0.1 });
  box(frame(n - 30, wallLat + 13), 12, 7.5, 150, 0, 3.75, 0, [pitMat, pitMat, roofMat, roofMat, concMat, concMat]);

  // ---------- TV camera positions ----------
  const tvCams = [];
  for (let i = 62, k = 0; i < n; i += 95, k++) {
    const s = k % 2 ? 1 : -1, lat = s * (wallLat - 0.5);
    tvCams.push({ idx: i, pos: new THREE.Vector3(T.px[i] + T.rx[i] * lat, T.py[i] + 4.2, T.pz[i] + T.rz[i] * lat) });
  }

  return {
    sun, sunDir, tvCams, terrainH,
    setLights(count, go) {
      lightMats.forEach((m, k) => {
        m.emissive.setHex(go ? 0x10ff30 : 0xff1205);
        m.emissiveIntensity = go || k < count ? 6 : 0;
      });
    },
  };
}
