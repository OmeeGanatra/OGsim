import * as THREE from 'three';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
import { SPEC } from '../sim/spec.js';

const ss = (a, b, x) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t); };
const lerp = (a, b, t) => a + (b - a) * t;
const ARCH_R = 0.41, WHEEL_Z = [-SPEC.a, SPEC.b], TRACK = 0.84;

// ---------- Body surface definition (metres; -Z is the nose) ----------
function halfW(z) {
  const nose = 1 - 0.46 * (1 - ss(-2.32, -1.65, z)) ** 2;
  const tail = 1 - 0.07 * ss(1.5, 2.35, z);
  const waist = 1 - 0.045 * Math.exp(-(((z - 0.15) / 0.75) ** 2));
  return 0.97 * nose * tail * waist;
}
const deck = (z) => 0.31 + 0.27 * ss(-2.3, -0.85, z) + 0.07 * ss(-0.85, 1.2, z) - 0.07 * ss(1.6, 2.35, z);
function topY(x, z) {
  const fx = Math.exp(-(((Math.abs(x) - 0.8) / 0.3) ** 2));
  return deck(z) + 0.3 * Math.exp(-(((z + 1.5) / 0.6) ** 2)) * fx + 0.2 * Math.exp(-(((z - 1.4) / 0.72) ** 2)) * fx;
}
function bottomY(z) {
  for (const zw of WHEEL_Z) { const dz = z - zw; if (Math.abs(dz) < ARCH_R) return SPEC.r + Math.sqrt(ARCH_R * ARCH_R - dz * dz); }
  return 0.15;
}
function bodySection(z, u) {
  const phi = (1 - Math.abs(u)) * Math.PI * 0.5, n = 4.5;
  const x = Math.sign(u) * halfW(z) * Math.cos(phi) ** (2 / n);
  const yb = bottomY(z), yt = Math.max(topY(x, z), yb + 0.07);
  return [x, yb + (yt - yb) * Math.sin(phi) ** (2 / n)];
}
const cabW = (z) => 0.6 * (0.7 + 0.3 * ss(-1.0, -0.3, z)) * (1 - 0.6 * ss(0.5, 1.95, z));
const cabTop = (z) => (z < -0.05 ? lerp(0.5, 1.05, ss(-1.05, -0.05, z) ** 0.8) : 1.05 - 0.44 * ss(0.3, 1.95, z));
function cabSection(z, u) {
  const phi = (1 - Math.abs(u)) * Math.PI * 0.5, n = 2.7;
  return [Math.sign(u) * cabW(z) * Math.cos(phi) ** (2 / n), 0.42 + (cabTop(z) - 0.42) * Math.sin(phi) ** (2 / n)];
}

/** Loft an open shell over the top of the car: rows along z, columns from the left rim over the roof to the right rim. */
function shell(zs, nt, section, { pinchStart, pinchEnd, sill } = {}) {
  const rows = [];
  if (pinchStart) rows.push({ z: zs[0] - 0.05, pinch: true, src: zs[0] });
  for (const z of zs) rows.push({ z });
  if (pinchEnd) rows.push({ z: zs[zs.length - 1] + 0.03, pinch: true, src: zs[zs.length - 1] });
  const pos = [], col = [], idx = [];
  for (const r of rows) {
    const mid = r.pinch ? section(r.src, 0) : null, low = r.pinch ? section(r.src, 1) : null;
    for (let c = 0; c <= nt; c++) {
      const u = (c / nt) * 2 - 1;
      const [x, y] = r.pinch ? [0, (mid[1] + low[1]) / 2] : section(r.z, u);
      pos.push(x, y, r.z);
      const k = sill && y < 0.3 ? 0.035 : 1;
      col.push(k, k, k);
    }
  }
  const W = nt + 1;
  for (let r = 0; r < rows.length - 1; r++) for (let c = 0; c < nt; c++) { const a = r * W + c, b = a + W; idx.push(a, b, a + 1, a + 1, b, b + 1); }
  const g = new THREE.BufferGeometry();
  g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3));
  g.setAttribute('color', new THREE.Float32BufferAttribute(col, 3));
  g.setIndex(idx);
  g.computeVertexNormals();
  return g;
}

function range(a, b, n, extra = []) {
  const out = [];
  for (let i = 0; i <= n; i++) out.push(a + ((b - a) * i) / n);
  return [...out, ...extra.filter((z) => z > a && z < b)].sort((p, q) => p - q);
}

let shared = null;
function buildShared() {
  const edges = WHEEL_Z.flatMap((zw) => [zw - ARCH_R - 0.002, zw - ARCH_R + 0.002, zw + ARCH_R - 0.002, zw + ARCH_R + 0.002]);
  const body = shell(range(-2.3, 2.35, 110, edges), 56, bodySection, { pinchStart: true, pinchEnd: true, sill: true });
  const glass = shell(range(-1.02, 0.5, 26), 28, cabSection, { pinchStart: true });
  const cover = shell(range(0.5, 1.95, 22), 28, cabSection, { pinchEnd: true });

  const tyreProfile = [[0.215, -0.16], [0.29, -0.165], [0.318, -0.14], [0.33, -0.09], [0.33, 0.09], [0.318, 0.14], [0.29, 0.165], [0.215, 0.16]]
    .map(([r, y]) => new THREE.Vector2(r, y));
  const tyre = new THREE.LatheGeometry(tyreProfile, 40).rotateZ(Math.PI / 2);
  const barrel = new THREE.CylinderGeometry(0.218, 0.218, 0.25, 32, 1, true).rotateZ(Math.PI / 2);
  const hub = new THREE.CylinderGeometry(0.055, 0.07, 0.06, 16).rotateZ(Math.PI / 2);
  const spoke = new THREE.BoxGeometry(0.035, 0.2, 0.035).translate(0, 0.118, 0);
  const disc = new THREE.CylinderGeometry(0.17, 0.17, 0.03, 28).rotateZ(Math.PI / 2);
  const flameTex = (() => {
    const cv = document.createElement('canvas'); cv.width = cv.height = 64;
    const g = cv.getContext('2d'), gr = g.createRadialGradient(32, 32, 0, 32, 32, 32);
    gr.addColorStop(0, 'rgba(255,255,255,1)'); gr.addColorStop(0.3, 'rgba(255,170,60,0.9)'); gr.addColorStop(1, 'rgba(255,60,0,0)');
    g.fillStyle = gr; g.fillRect(0, 0, 64, 64);
    return new THREE.CanvasTexture(cv);
  })();
  const blobTex = (() => {
    const cv = document.createElement('canvas'); cv.width = 64; cv.height = 128;
    const g = cv.getContext('2d');
    g.filter = 'blur(9px)'; g.fillStyle = '#000';
    g.beginPath(); g.roundRect(16, 20, 32, 88, 10); g.fill();
    return new THREE.CanvasTexture(cv);
  })();
  const blob = new THREE.PlaneGeometry(3.3, 7.2).rotateX(-Math.PI / 2);
  const blobMat = new THREE.MeshBasicMaterial({ map: blobTex, color: 0x000000, transparent: true, opacity: 0.62, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -4, polygonOffsetUnits: -4 });
  return {
    blob, blobMat,
    body, glass, cover, tyre, barrel, hub, spoke, disc, flameTex,
    carbon: new THREE.MeshStandardMaterial({ color: 0x08090b, roughness: 0.42, metalness: 0.55 }),
    matte: new THREE.MeshStandardMaterial({ color: 0x050506, roughness: 0.95 }),
    glassMat: new THREE.MeshPhysicalMaterial({ color: 0x030507, roughness: 0.03, metalness: 1, clearcoat: 1, clearcoatRoughness: 0.02, envMapIntensity: 1.3 }),
    rubber: new THREE.MeshStandardMaterial({ color: 0x0c0c0d, roughness: 0.88 }),
    alloy: new THREE.MeshStandardMaterial({ color: 0x23252a, roughness: 0.28, metalness: 1, side: THREE.DoubleSide }),
    steel: new THREE.MeshStandardMaterial({ color: 0x8d9096, roughness: 0.35, metalness: 1 }),
    caliper: new THREE.MeshStandardMaterial({ color: 0xb01212, roughness: 0.4, metalness: 0.3 }),
    head: new THREE.MeshStandardMaterial({ color: 0xffffff, emissive: 0xfff6e0, emissiveIntensity: 5 }),
  };
}

/** Sculpted closed-cockpit prototype. Local frame: -Z forward, +X right, origin on the ground under the CG. */
function buildProceduralCar(color) {
  const S = (shared ??= buildShared());
  const root = new THREE.Group();
  const body = new THREE.Group();
  root.add(body);

  const paint = new THREE.MeshPhysicalMaterial({
    color, vertexColors: true, metalness: 0.55, roughness: 0.36, clearcoat: 1, clearcoatRoughness: 0.035, side: THREE.DoubleSide,
  });
  const tail = new THREE.MeshStandardMaterial({ color: 0x2a0303, emissive: 0xff1608, emissiveIntensity: 1.2 });
  const mesh = (geo, mat, x = 0, y = 0, z = 0) => { const m = new THREE.Mesh(geo, mat); m.position.set(x, y, z); m.castShadow = true; body.add(m); return m; };
  const bx = (w, h, d, mat, x, y, z) => mesh(new THREE.BoxGeometry(w, h, d), mat, x, y, z);

  mesh(S.body, paint).receiveShadow = true;
  mesh(S.glass, S.glassMat);
  mesh(S.cover, paint);
  bx(1.26, 0.2, 4.1, S.matte, 0, 0.25, 0.15); // underbody tub, blocks the view through the arches
  bx(1.86, 0.025, 0.42, S.carbon, 0, 0.13, -2.14); // splitter
  bx(1.62, 0.2, 0.36, S.carbon, 0, 0.26, 2.2); // diffuser
  bx(1.5, 0.045, 0.04, tail, 0, 0.5, 2.375); // full-width light bar
  bx(0.34, 0.1, 0.7, paint, 0, 1.06, 0.45); // roof intake
  bx(0.03, 0.26, 1.0, paint, 0, 0.92, 1.45); // shark fin
  const wing = bx(1.78, 0.03, 0.42, S.carbon, 0, 1.06, 2.2); wing.rotation.x = 0.16;
  const flap = bx(1.78, 0.02, 0.16, S.carbon, 0, 1.13, 2.4); flap.rotation.x = 0.5;
  for (const sx of [-1, 1]) {
    bx(0.025, 0.36, 0.6, paint, sx * 0.9, 1.0, 2.24); // wing endplates
    bx(0.045, 0.5, 0.2, S.carbon, sx * 0.36, 0.82, 2.14); // swan-neck pylons
    const lamp = bx(0.2, 0.05, 0.1, S.head, sx * 0.63, 0.41, -2.08); lamp.rotation.y = sx * -0.5;
    bx(0.13, 0.07, 0.11, paint, sx * 0.72, 0.84, -0.62); // mirrors
    bx(0.03, 0.05, 0.14, S.carbon, sx * 0.63, 0.79, -0.62);
  }

  const wheels = [];
  const mkWheel = (x, z, front) => {
    const side = Math.sign(x);
    const pivot = new THREE.Group(); pivot.position.set(x, SPEC.r, z);
    const spin = new THREE.Group(); pivot.add(spin);
    const t = new THREE.Mesh(S.tyre, S.rubber); t.castShadow = true; spin.add(t);
    spin.add(new THREE.Mesh(S.barrel, S.alloy));
    const face = new THREE.Group(); face.position.x = side * 0.1; spin.add(face);
    face.add(new THREE.Mesh(S.hub, S.steel));
    for (let k = 0; k < 10; k++) { const sp = new THREE.Mesh(S.spoke, S.alloy); sp.rotation.x = (k * Math.PI) / 5; face.add(sp); }
    const d = new THREE.Mesh(S.disc, S.steel); d.position.x = side * 0.02; spin.add(d);
    const cal = new THREE.Mesh(new THREE.BoxGeometry(0.06, 0.09, 0.16), S.caliper); cal.position.set(side * 0.03, 0.02, 0.15); pivot.add(cal);
    root.add(pivot);
    wheels.push({ pivot, spin, front });
  };
  mkWheel(-TRACK, -SPEC.a, true); mkWheel(TRACK, -SPEC.a, true);
  mkWheel(-TRACK, SPEC.b, false); mkWheel(TRACK, SPEC.b, false);

  // Soft contact shadow so the car sits on the road even where the sun shadow is faint
  const contact = new THREE.Mesh(S.blob, S.blobMat); contact.position.y = 0.025; root.add(contact);

  const flame = new THREE.Sprite(new THREE.SpriteMaterial({ map: S.flameTex, blending: THREE.AdditiveBlending, depthWrite: false, transparent: true, opacity: 0 }));
  flame.position.set(0, 0.3, 2.55); flame.scale.setScalar(0.9);
  body.add(flame);

  return { root, body, wheels, paint, tail, flame };
}

// ---------- Blender-built model (tools/build_car.py -> public/assets/car/car.glb) ----------
let model = null;

/** Load the sculpted GLB once. Falls back to the procedural car if it can't be fetched. */
export async function loadCarModel() {
  try {
    const gltf = await new GLTFLoader().loadAsync(import.meta.env.BASE_URL + 'assets/car/car.glb');
    model = gltf.scene;
  } catch (err) {
    console.warn('car.glb failed to load, using procedural car', err);
  }
}

function addFx(root, body) {
  const S = (shared ??= buildShared());
  const contact = new THREE.Mesh(S.blob, S.blobMat); contact.position.y = 0.025; root.add(contact);
  const flame = new THREE.Sprite(new THREE.SpriteMaterial({ map: S.flameTex, blending: THREE.AdditiveBlending, depthWrite: false, transparent: true, opacity: 0 }));
  flame.position.set(0, 0.32, 2.6); flame.scale.setScalar(0.9);
  body.add(flame);
  return flame;
}

/** Local frame: -Z forward, +X right, origin on the ground under the CG. */
export function buildCar(color) {
  if (!model) return buildProceduralCar(color);
  const src = model.clone(true);
  const root = new THREE.Group();
  const body = new THREE.Group();
  root.add(body);

  // Per-car copies of the materials that change per car; everything else stays shared.
  const own = new Map();
  const ownMat = (m) => { if (!own.has(m)) own.set(m, m.clone()); return own.get(m); };
  let paint = null, tail = null;
  src.traverse((o) => {
    if (!o.isMesh) return;
    o.castShadow = true; o.receiveShadow = true;
    const fix = (m) => {
      if (m.name === 'paint') { m = ownMat(m); paint = m; m.color.setHex(color); m.side = THREE.DoubleSide; }
      else if (m.name === 'tail') { m = ownMat(m); tail = m; }
      else if (m.name === 'glass') m.envMapIntensity = 1.3;
      return m;
    };
    o.material = Array.isArray(o.material) ? o.material.map(fix) : fix(o.material);
  });

  const wheels = [];
  const byName = (n) => src.getObjectByName(n);
  for (const tag of ['fl', 'fr', 'rl', 'rr']) {
    const w = byName('wheel_' + tag), hub = byName('hub_' + tag);
    const pivot = new THREE.Group(); pivot.position.copy(w.position);
    const spin = new THREE.Group(); pivot.add(spin);
    w.position.set(0, 0, 0); spin.add(w);
    if (hub) { hub.position.sub(pivot.position); pivot.add(hub); } // calipers steer but don't spin
    root.add(pivot);
    wheels.push({ pivot, spin, front: tag[0] === 'f' });
  }
  body.add(byName('car_body'));

  paint ??= new THREE.MeshPhysicalMaterial({ color });
  tail ??= new THREE.MeshStandardMaterial({ emissive: 0xff1608 });
  const flame = addFx(root, body);
  return { root, body, wheels, paint, tail, flame };
}
