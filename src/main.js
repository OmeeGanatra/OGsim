import '@fontsource/rajdhani/500.css';
import '@fontsource/rajdhani/600.css';
import '@fontsource/rajdhani/700.css';
import * as THREE from 'three';
import { EffectComposer } from 'three/addons/postprocessing/EffectComposer.js';
import { RenderPass } from 'three/addons/postprocessing/RenderPass.js';
import { UnrealBloomPass } from 'three/addons/postprocessing/UnrealBloomPass.js';
import { OutputPass } from 'three/addons/postprocessing/OutputPass.js';
import { ShaderPass } from 'three/addons/postprocessing/ShaderPass.js';
import { createTrack } from './sim/track.js';
import { createRace, SKILL } from './sim/race.js';
import { placeCar } from './sim/physics.js';
import { SPEC, steerLimit } from './sim/spec.js';
import { buildWorld } from './render/world.js';
import { buildCar, loadCarModel } from './render/carMesh.js';
import { Skids, Smoke } from './render/fx.js';
import { GameAudio } from './audio.js';
import { createInput } from './input.js';
import { createHud, fmtTime } from './hud.js';

const $ = (id) => document.getElementById(id);
const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const wrapA = (a) => Math.atan2(Math.sin(a), Math.cos(a));
const H = 1 / 240;
const STORE = 'ogsim.v1';
try { const old = localStorage.getItem('higgsgp.v1'); if (old && !localStorage.getItem(STORE)) localStorage.setItem(STORE, old); } catch { /* storage unavailable */ }   // keep records saved under the old name
const LIVERIES = [0xff4d1c, 0x1cc8ff, 0xffd21c, 0x21e07a, 0xf2f2f2, 0xff2d6f, 0x8a3cff, 0x16181d];
const CAMS = ['CHASE', 'FAR CHASE', 'ONBOARD', 'TV'];

// ---------- Persistent settings ----------
const saved = (() => { try { return JSON.parse(localStorage.getItem(STORE)) ?? {}; } catch { return {}; } })();
const settings = { laps: 3, skill: 'pro', auto: 1, assists: 1, grid: 5, color: LIVERIES[0], ...saved.settings };
let record = saved.best?.time ? { time: saved.best.time, trace: Float32Array.from(saved.best.trace) } : null;
const persist = () => {
  try { localStorage.setItem(STORE, JSON.stringify({ settings, best: record && { time: record.time, trace: Array.from(record.trace) } })); } catch { /* storage unavailable */ }
};

// ---------- Renderer ----------
const T = createTrack();
const canvas = $('gl');
const renderer = new THREE.WebGLRenderer({ canvas, antialias: true, powerPreference: 'high-performance' });
renderer.setPixelRatio(Math.min(devicePixelRatio, 2));
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = THREE.PCFSoftShadowMap;
renderer.toneMapping = THREE.ACESFilmicToneMapping;
renderer.toneMappingExposure = 0.8;

const scene = new THREE.Scene();
const camera = new THREE.PerspectiveCamera(62, 1, 0.4, 9000);
const [world] = await Promise.all([buildWorld(scene, renderer, T), loadCarModel()]);
const skids = new Skids(scene);
const smoke = new Smoke(scene);

const target = new THREE.WebGLRenderTarget(1, 1, { type: THREE.HalfFloatType, samples: 4 });
const composer = new EffectComposer(renderer, target);
composer.addPass(new RenderPass(scene, camera));
const bloom = new UnrealBloomPass(new THREE.Vector2(1, 1), 0.16, 0.6, 1.2);
composer.addPass(bloom);
// Lens pass: speed-driven radial blur toward the frame edges plus a soft vignette.
const lens = new ShaderPass({
  uniforms: { tDiffuse: { value: null }, uBlur: { value: 0 } },
  vertexShader: 'varying vec2 vUv; void main(){ vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }',
  fragmentShader: `uniform sampler2D tDiffuse; uniform float uBlur; varying vec2 vUv;
    void main(){ vec2 c = vUv - 0.5; float r2 = dot(c, c); vec3 col = vec3(0.0);
      for (int i = 0; i < 10; i++) col += texture2D(tDiffuse, vUv - c * uBlur * r2 * 4.0 * float(i) / 9.0).rgb;
      col *= 0.1 * mix(0.74, 1.0, smoothstep(0.92, 0.3, length(c)));
      gl_FragColor = vec4(col, 1.0); }`,
});
composer.addPass(lens);
composer.addPass(new OutputPass());

function resize() {
  const w = innerWidth, h = innerHeight;
  renderer.setSize(w, h, false);
  composer.setSize(w, h);
  camera.aspect = w / h;
  camera.updateProjectionMatrix();
}
addEventListener('resize', resize);
resize();

// ---------- Cars ----------
const vis = [];
for (let i = 0; i < 8; i++) {
  const v = buildCar(0xffffff);
  v.prev = [{ l: new THREE.Vector3(), r: new THREE.Vector3(), on: false }, { l: new THREE.Vector3(), r: new THREE.Vector3(), on: false }];
  scene.add(v.root);
  vis.push(v);
}

const audio = new GameAudio();
const input = createInput();
const hud = createHud(T);

// ---------- Game state ----------
let race = null, state = 'menu', focus = null;
let camMode = 0, camH = 0, camY = 0, camSnap = true, shake = 0, tvCam = null, attractT = 0;
let trace = new Float32Array(Math.ceil(T.n / 8)), delta = null, lastLights = -1, slowT = 0, wrongT = 0, greenT = 0;
const autopilot = new URLSearchParams(location.search).has('autopilot');

function bindRace(r) {
  race = r;
  r.cars.forEach((c, i) => { vis[i].paint.color.setHex(c.color); vis[i].prev.forEach((p) => (p.on = false)); });
  camSnap = true; lastLights = -1; delta = null; trace.fill(0);
  world.setLights(0, false);
}

function toMenu() {
  state = 'menu';
  bindRace(createRace(T, { attract: true, skill: 0.93 }));
  focus = race.cars[2];
  $('menu').classList.remove('hidden'); $('results').classList.add('hidden'); $('pause').classList.add('hidden');
  hud.show(false);
  $('menuBest').textContent = record ? fmtTime(record.time) : '–';
}

function startRace() {
  audio.start();
  state = 'race';
  bindRace(createRace(T, {
    laps: +settings.laps, skill: SKILL[settings.skill], playerGrid: +settings.grid, playerColor: +settings.color,
    auto: !!+settings.auto, assists: !!+settings.assists, autopilot,
  }));
  focus = race.player;
  if (camMode === 3) camMode = 0;
  for (const id of ['menu', 'results', 'pause']) $(id).classList.add('hidden');
  hud.show(true); hud.camera(CAMS[camMode]);
  hud.message(`BOSON RING<small>Five lights · ${race.laps} laps</small>`, 2.5);
}

function showResults() {
  if (state !== 'race') return;
  state = 'results';
  const p = race.player, lead = race.order[0];
  $('resTitle').textContent = p.place === 1 ? 'P1 — VICTORY' : `P${p.place} of ${race.cars.length}`;
  $('resTable').innerHTML = race.order.map((c) => {
    const total = c.finished ? (c === lead ? fmtTime(c.finishTime) : `+${(c.finishTime - lead.finishTime).toFixed(3)}`) : 'running';
    return `<tr class="${c === p ? 'me' : ''}"><td>${c.place}</td><td>${c.name}</td><td>${total}</td><td>${fmtTime(c.best)}</td></tr>`;
  }).join('');
  $('results').classList.remove('hidden');
  hud.show(false);
}

function setPaused(on) {
  if (on && state === 'race') { state = 'paused'; $('pause').classList.remove('hidden'); audio.suspend(); }
  else if (!on && state === 'paused') { state = 'race'; $('pause').classList.add('hidden'); audio.resume(); }
}

// ---------- Menu wiring ----------
const swatches = document.querySelector('[data-opt="color"]');
for (const c of LIVERIES) { const b = document.createElement('button'); b.dataset.v = String(c); b.style.background = '#' + c.toString(16).padStart(6, '0'); b.setAttribute('aria-label', 'Livery colour'); swatches.append(b); }
for (const seg of document.querySelectorAll('.seg')) {
  const key = seg.dataset.opt;
  const paintSel = () => seg.querySelectorAll('button').forEach((b) => b.classList.toggle('sel', b.dataset.v === String(settings[key])));
  seg.addEventListener('click', (e) => {
    const b = e.target.closest('button');
    if (!b) return;
    settings[key] = b.dataset.v; persist(); paintSel();
    if (key === 'color' && state === 'menu') vis[2].paint.color.setHex(+settings.color);
  });
  paintSel();
}
$('startBtn').onclick = startRace;
$('againBtn').onclick = startRace;
$('restartBtn').onclick = startRace;
$('menuBtn').onclick = toMenu;
$('quitBtn').onclick = () => { audio.resume(); toMenu(); };
$('resumeBtn').onclick = () => setPaused(false);

input.on('camera', () => { if (state === 'race') { camMode = (camMode + 1) % CAMS.length; camSnap = true; hud.camera(CAMS[camMode]); } });
input.on('pause', () => setPaused(state === 'race'));
input.on('mute', () => hud.message(audio.toggleMute() ? 'SOUND OFF' : 'SOUND ON', 1));
input.on('confirm', () => { if (state === 'menu' || state === 'results') startRace(); });
input.on('shiftUp', () => { if (race.player) race.player.inp.shiftUp = true; });
input.on('shiftDown', () => { if (race.player) race.player.inp.shiftDown = true; });
input.on('reset', () => {
  const p = race.player;
  if (state === 'race' && p && race.state === 'racing' && !p.finished) placeCar(p, T, p.idx, clamp(p.lat, -4, 4));
});
addEventListener('blur', () => setPaused(true));

// ---------- Per-frame logic ----------
function applyInput(dt) {
  const p = race.player;
  input.poll(dt);
  const rate = input.analog ? 12 : Math.abs(input.steer) < 0.01 || input.steer * p.steer < 0 ? 6.5 : 3.6;
  p.steer += clamp(input.steer - p.steer, -rate * dt, rate * dt);
  const i = p.inp;
  if (race.state === 'racing' && input.brake > 0.1 && input.throttle < 0.05 && p.vx < 0.8) {
    i.reverse = true; i.throttle = input.brake; i.brake = 0;
  } else {
    i.reverse = false; i.throttle = input.throttle; i.brake = input.brake;
    if (p.vx < -0.5 && input.throttle > 0) { i.brake = 1; i.throttle = 0; }
  }
  i.handbrake = input.handbrake;
}

function handleEvents() {
  const p = race.player;
  if (state !== 'menu' && race.state === 'countdown' && race.lights !== lastLights) {
    lastLights = race.lights;
    hud.lights(race.lights, true); world.setLights(race.lights, false);
    if (race.lights > 0) audio.beep(440, 0.16);
  }
  for (const e of race.events) {
    if (e.type === 'go') {
      world.setLights(0, true); greenT = 3;
      if (state !== 'menu') { hud.lights(0, false); audio.beep(880, 0.55, 0.3); hud.message('GO!', 1); }
    } else if (e.type === 'lap' && e.car === p) {
      const isRecord = !record || e.time < record.time;
      if (e.pb) { if (isRecord) { record = { time: e.time, trace: trace.slice() }; persist(); } }
      trace.fill(0);
      if (!p.finished) hud.message(`${isRecord ? 'NEW RECORD' : e.pb ? 'PERSONAL BEST' : p.lap === race.laps ? 'FINAL LAP' : 'LAP ' + p.lap}<small>${fmtTime(e.time)}</small>`, 2.4);
    } else if (e.type === 'finish' && e.car === p) {
      hud.message(`FINISH · P${p.place}`, 3);
      camMode = 3; camSnap = true;
      setTimeout(showResults, 3200);
    }
  }
  race.events.length = 0;

  if (p && state === 'race' && race.state === 'racing' && !p.finished) {
    const b = Math.floor(p.idx / 8);
    const t = race.time - p.lapStart;
    trace[b] = t;
    delta = record && p.lap >= 2 && record.trace[b] > 0 ? t - record.trace[b] : null;
    const along = Math.cos(p.heading - T.heading[p.idx]);
    if (along < -0.4 && p.vx > 4) { wrongT -= 1 / 60; if (wrongT <= 0) { hud.message('WRONG WAY', 0.9); wrongT = 1; } }
  }
}

const m4 = new THREE.Matrix4(), up = new THREE.Vector3(), fwd = new THREE.Vector3(), right = new THREE.Vector3(), up2 = new THREE.Vector3(), back = new THREE.Vector3();
const wl = new THREE.Vector3(), tmp = new THREE.Vector3();

function syncCar(v, c, dt, near) {
  const i = c.idx;
  const gx = T.grade[i] * T.tx[i] - T.bank[i] * T.rx[i], gz = T.grade[i] * T.tz[i] - T.bank[i] * T.rz[i];
  const fx = Math.sin(c.heading), fz = -Math.cos(c.heading);
  up.set(-gx, 1, -gz).normalize();
  fwd.set(fx, gx * fx + gz * fz, fz).normalize();
  right.crossVectors(fwd, up).normalize();
  up2.crossVectors(right, fwd);
  back.copy(fwd).negate();
  v.root.quaternion.setFromRotationMatrix(m4.makeBasis(right, up2, back));
  v.root.position.set(c.x, c.y, c.z);

  const k = 1 - Math.exp(-dt * 10);
  v.body.rotation.z += (clamp(c.ayF * 0.0016, -0.06, 0.06) - v.body.rotation.z) * k;
  v.body.rotation.x += (clamp(c.axF * 0.0016, -0.04, 0.04) - v.body.rotation.x) * k;
  const speed = Math.hypot(c.vx, c.vy);
  const steerA = -c.steer * steerLimit(speed);
  for (const w of v.wheels) {
    w.spin.rotation.x -= ((c.vx / SPEC.r) * (w.front ? 1 : 1 + c.spin * 2) * (c.lock && w.front ? 0.1 : 1)) * dt;
    if (w.front) w.pivot.rotation.y = steerA;
  }
  v.tail.emissiveIntensity = c.inp.brake > 0.05 && !c.inp.reverse ? 8 : 1.2;
  v.flame.material.opacity = c.shifted > 0 ? Math.min(1, c.shifted * 9) : 0;

  if (!near) { v.prev[0].on = v.prev[1].on = false; return; }
  v.root.updateMatrixWorld();
  const sliding = (c.slide > 0.45 || c.lock > 0 || c.spin > 0.2) && speed > 4;
  for (let s = 0; s < 2; s++) {
    const pr = v.prev[s];
    wl.set(s ? 0.84 : -0.84, 0.035, SPEC.b).applyMatrix4(v.root.matrixWorld);
    const lx = wl.x - right.x * 0.16, lz = wl.z - right.z * 0.16, rx = wl.x + right.x * 0.16, rz = wl.z + right.z * 0.16;
    if (sliding && c.surface < 2) {
      if (pr.on) skids.quad(pr.l, pr.r, tmp.set(lx, wl.y, lz), up2.set(rx, wl.y, rz));
      pr.l.set(lx, wl.y, lz); pr.r.set(rx, wl.y, rz); pr.on = true;
    } else pr.on = false;
    if (c.surface === 2 && speed > 8 && Math.random() < 0.5) smoke.emit(wl.x, wl.y + 0.2, wl.z, fx * speed * 0.2, 1.2, fz * speed * 0.2, 0.9, 0.45, 0.38, 0.26);
    else if (sliding && (c.slide > 0.6 || c.lock || c.spin) && Math.random() < 0.6) smoke.emit(wl.x, wl.y + 0.2, wl.z, fx * speed * 0.25, 1.5, fz * speed * 0.25, 1.1, 0.8, 0.8, 0.82);
  }
}

function updateCamera(c, dt) {
  const sp = Math.hypot(c.vx, c.vy);
  const fx = Math.sin(c.heading), fz = -Math.cos(c.heading);
  const mode = state === 'menu' ? 3 : camMode;
  let fov = 60;
  if (mode <= 1) {
    const far = mode === 1;
    const velH = Math.atan2(c.vx * fx - c.vy * fz, -(c.vx * fz + c.vy * fx));
    const tgt = c.vx > 3 ? c.heading + wrapA(velH - c.heading) * 0.45 : c.heading;
    if (camSnap) { camH = c.heading; camY = c.y; }
    camH += wrapA(tgt - camH) * (1 - Math.exp(-dt * 6));
    camY += (c.y - camY) * (1 - Math.exp(-dt * 12));
    const dist = (far ? 9.8 : 6.2) + sp * 0.014 - clamp(c.axF, -20, 20) * 0.02;
    camera.position.set(c.x - Math.sin(camH) * dist, camY + (far ? 3.5 : 1.95), c.z + Math.cos(camH) * dist);
    camera.lookAt(c.x + fx * 4, c.y + 0.95, c.z + fz * 4);
    fov = 60 + 24 * Math.min(1, sp / 90) ** 1.3;
  } else if (mode === 2) {
    const v = vis[race.cars.indexOf(c)];
    v.root.updateMatrixWorld();
    camera.position.set(0, 0.98, -1.3).applyMatrix4(v.root.matrixWorld);
    camera.quaternion.copy(v.root.quaternion);
    fov = 68 + 14 * Math.min(1, sp / 90);
  } else {
    let best = tvCam, bd = Infinity;
    tmp.set(c.x, c.y, c.z);
    for (const t of world.tvCams) { const d = t.pos.distanceToSquared(tmp); if (d < bd) { bd = d; best = t; } }
    if (!tvCam || camSnap || bd < tvCam.pos.distanceToSquared(tmp) * 0.6) tvCam = best;
    camera.position.copy(tvCam.pos);
    camera.lookAt(c.x, c.y + 0.7, c.z);
    const d = camera.position.distanceTo(tmp.set(c.x, c.y, c.z));
    fov = clamp((2 * Math.atan(9 / d) * 180) / Math.PI, 9, 52);
  }
  camSnap = false;

  shake = Math.max(0, shake - dt * 3);
  const amp = (mode <= 2 ? 0.012 * (sp / 90) ** 2 + (c.surface === 2 ? 0.035 : c.surface === 1 ? 0.018 : 0) * Math.min(1, sp / 30) : 0) + shake * 0.12;
  if (amp > 0) { camera.position.x += (Math.random() - 0.5) * amp; camera.position.y += (Math.random() - 0.5) * amp; camera.position.z += (Math.random() - 0.5) * amp; }
  if (Math.abs(camera.fov - fov) > 0.01) { camera.fov += (fov - camera.fov) * (mode === 3 ? 1 : 1 - Math.exp(-dt * 5)); camera.updateProjectionMatrix(); }
  lens.uniforms.uBlur.value = mode === 3 ? 0 : 0.085 * Math.min(1, sp / 85) ** 2;
  smoke.mat.uniforms.uScale.value = innerHeight / (2 * Math.tan((camera.fov * Math.PI) / 360));
}

let last = performance.now(), acc = 0;
function frame(now) {
  requestAnimationFrame(frame);
  const dt = Math.min(0.05, (now - last) / 1000);
  last = now;
  if (state !== 'paused') {
    const p = race.player;
    if (p && !p.finished && !race.autopilot && state === 'race') applyInput(dt);
    acc += dt;
    let steps = 0;
    while (acc >= H && steps < 14) { race.step(H); acc -= H; steps++; }
    if (steps === 14) acc = 0;
    handleEvents();

    if (state === 'menu' && (attractT += dt) > 14) { attractT = 0; focus = race.cars[Math.floor(Math.random() * 8)]; camSnap = true; }
    if (greenT > 0 && (greenT -= dt) <= 0) world.setLights(0, false);

    let near = null;
    race.cars.forEach((c, i) => {
      const d2 = (c.x - focus.x) ** 2 + (c.z - focus.z) ** 2;
      syncCar(vis[i], c, dt, d2 < 200 * 200);
      if (c !== focus && (!near || d2 < near.d2)) near = { d2, c };
      if (c.hit > 3 && c === focus) { shake = Math.min(1, shake + c.hit * 0.06); audio.thump(c.hit); }
      c.hit = 0;
    });
    updateCamera(focus, dt); // after the cars are posed, so the onboard view never trails a frame behind
    smoke.update(dt);
    audio.update(focus, near && { rpm: near.c.rpm, dist: Math.sqrt(near.d2), closing: near.c.vx - focus.vx }, state === 'race');

    world.sun.target.position.set(focus.x, focus.y, focus.z);
    world.sun.position.copy(world.sun.target.position).addScaledVector(world.sunDir, 160);

    if (state === 'race') {
      hud.frame(focus, race, dt, delta);
      if ((slowT -= dt) <= 0) { slowT = 0.1; hud.slow(focus, race); }
    }
  }
  composer.render();
}

$('loading').classList.add('hidden');
toMenu();
requestAnimationFrame(frame);

// Debug handle for automated checks.
window.__hg = { get race() { return race; }, get state() { return state; }, start: startRace, menu: toMenu, T, scene, camera, THREE };
