import { SPEC, steerLimit } from './spec.js';

const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);

export function makeAI(skill) {
  return { skill, off: 0, react: 0.15 + Math.random() * 0.35, stuck: 0 };
}

/** Drive car `c` along the racing line: pure-pursuit steering, speed-profile throttle/brake, traffic avoidance. */
export function aiControl(c, T, cars, dt) {
  const ai = c.ai, N = T.n, inp = c.inp;
  const v = Math.hypot(c.vx, c.vy);

  // Traffic
  let offT = 0, vCap = Infinity;
  const half = T.length / 2;
  for (const o of cars) {
    if (o === c) continue;
    let dS = (o.idx - c.idx) * T.ds + (o.along - c.along);
    if (dS > half) dS -= T.length; else if (dS < -half) dS += T.length;
    const dLat = o.lat - c.lat;
    if (dS > 0 && dS < 8 + v * 0.35 && Math.abs(dLat) < 2.6) {
      const side = Math.abs(dLat) > 0.4 ? -Math.sign(dLat) : o.lat > 0 ? -1 : 1;
      const k = (c.idx + Math.round(dS / T.ds)) % N;
      offT = clamp(o.lat + side * 3.0, -(T.halfWidth - 1.2), T.halfWidth - 1.2) - T.line[k];
      const ov = Math.hypot(o.vx, o.vy);
      if (dS < 7 && Math.abs(dLat) < 2.0 && v > ov) vCap = Math.min(vCap, ov + 0.5);
    } else if (Math.abs(dS) < 5 && Math.abs(dLat) < 2.8) {
      offT += -Math.sign(dLat) * 0.9;
    }
  }
  ai.off += (offT - ai.off) * Math.min(1, dt * 2.5);

  // Steering: pure pursuit on the (offset) racing line
  const k = Math.max(3, Math.round((6 + v * 0.3) / T.ds));
  const j = (c.idx + k) % N;
  const lat = clamp(T.line[j] + ai.off, -(T.halfWidth - 1.1), T.halfWidth - 1.1);
  const dx = T.px[j] + T.rx[j] * lat - c.x, dz = T.pz[j] + T.rz[j] * lat - c.z;
  const fx = Math.sin(c.heading), fz = -Math.cos(c.heading);
  const lx = dx * fx + dz * fz, ly = -dx * fz + dz * fx;
  const d2 = dx * dx + dz * dz;
  let steerT = lx > 0 ? Math.atan2(2 * SPEC.L * ly, d2) / steerLimit(v) : Math.sign(ly);
  steerT = clamp(steerT, -1, 1);
  c.steer += clamp(steerT - c.steer, -8 * dt, 8 * dt);

  // Speed
  const jv = (c.idx + Math.round((v * 0.1) / T.ds) + 1) % N;
  const vt = Math.min(T.vprof[jv] * ai.skill, vCap);
  const err = vt - v;
  inp.handbrake = 0; inp.reverse = false;
  if (err < -0.3) { inp.brake = clamp(-err * 0.35, 0, 1); inp.throttle = 0; }
  else { inp.throttle = clamp(err * 0.6 + 0.1, 0, 1); inp.brake = 0; }
  if (c.slide > 0.5) inp.throttle *= 0.5;
}
