import { SPEC, G, torque, steerLimit } from './spec.js';

const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const RPM_PER_RADS = 9.5493;
const P = { idx: 0, lat: 0, along: 0, dist: 0 };

/**
 * @param {{id:number, name:string, tag:string, color:number, isPlayer?:boolean}} o
 */
export function makeCar(o) {
  return {
    id: o.id, name: o.name, tag: o.tag, color: o.color, isPlayer: !!o.isPlayer,
    x: 0, y: 0, z: 0, heading: 0, vx: 0, vy: 0, r: 0,
    steer: 0, gear: 1, rpm: SPEC.idle, shiftT: 0, axF: 0, ayF: 0, fyF: 0, fyR: 0,
    idx: 0, lat: 0, along: 0,
    inp: { throttle: 0, brake: 0, handbrake: 0, reverse: false, shiftUp: false, shiftDown: false },
    tcs: true, abs: true, auto: true, hold: false,
    slide: 0, spin: 0, lock: 0, surface: 0, hit: 0, shifted: 0,
    // race bookkeeping
    cross: 0, maxCross: 0, lap: 0, lapStart: 0, last: 0, best: 0, finished: false, finishTime: 0, place: 0, prog: 0,
    ai: null,
  };
}

export function placeCar(c, T, idx, lat) {
  const i = ((idx % T.n) + T.n) % T.n;
  c.x = T.px[i] + T.rx[i] * lat;
  c.z = T.pz[i] + T.rz[i] * lat;
  c.heading = T.heading[i];
  c.vx = c.vy = c.r = 0;
  c.steer = 0; c.gear = 1; c.rpm = SPEC.idle; c.axF = c.ayF = c.fyF = c.fyR = 0;
  c.idx = i; c.lat = lat; c.along = 0;
  c.y = T.heightAt(i, lat, 0);
}

/** Limit a longitudinal tyre force. Returns [force, lateralScale, saturation]. */
function limitFx(fx, cap, avail, assisted) {
  const mag = Math.abs(fx);
  if (assisted) return [Math.sign(fx) * Math.min(mag, avail * 0.96), 1, 0];
  if (mag > cap * 0.92) return [Math.sign(fx) * cap * 0.84, 0.35, clamp(mag / (cap * 0.92) - 1, 0.2, 1)];
  return [fx, 1, 0];
}

export function stepCar(c, T, dt) {
  const S = SPEC, inp = c.inp;
  c.shifted = Math.max(0, c.shifted - dt);

  if (c.hold) {
    // On the grid: free-rev the engine, stay put.
    const target = S.idle + inp.throttle * (S.redline - S.idle - 600);
    c.rpm += (target - c.rpm) * Math.min(1, dt * 7);
    c.vx = c.vy = c.r = 0; c.gear = 1; c.slide = c.spin = c.lock = 0;
    return;
  }

  const sgn = c.vx >= 0 ? 1 : -1;
  const speed = Math.hypot(c.vx, c.vy);
  const delta = c.steer * steerLimit(speed);
  const W = S.m * G;

  // Surface
  const alat = Math.abs(c.lat);
  let grip = 1, roll = 0.012;
  c.surface = 0;
  if (alat > T.halfWidth + T.kerbWidth) { grip = 0.58; roll = 0.16; c.surface = 2; }
  else if (alat > T.halfWidth) { grip = 0.96; c.surface = 1; }

  // Axle loads: static + longitudinal transfer + downforce
  const df = S.kDf * c.vx * c.vx;
  const Fzf = Math.max(200, (W * S.b) / S.L - (S.m * c.axF * S.h) / S.L + df * S.dfFront);
  const Fzr = Math.max(200, (W * S.a) / S.L + (S.m * c.axF * S.h) / S.L + df * (1 - S.dfFront));
  const capF = S.mu * grip * Fzf;
  const capR = S.mu * grip * 1.07 * Fzr;

  // Gearbox
  c.shiftT = Math.max(0, c.shiftT - dt);
  let ratio = S.ratios[c.gear - 1];
  const wheelRpm = (Math.abs(c.vx) / S.r) * RPM_PER_RADS;
  if (!inp.reverse && c.shiftT <= 0) {
    let ng = c.gear;
    if (c.auto) {
      if (wheelRpm * ratio > 12100 && c.gear < 7) ng++;
      else if (c.gear > 1 && wheelRpm * S.ratios[c.gear - 2] < 10400) ng--;
    } else {
      if (inp.shiftUp && c.gear < 7) ng++;
      else if (inp.shiftDown && c.gear > 1 && wheelRpm * S.ratios[c.gear - 2] < S.redline + 400) ng--;
    }
    if (ng !== c.gear) { c.shifted = ng > c.gear ? 0.18 : 0.1; c.gear = ng; c.shiftT = 0.07; ratio = S.ratios[ng - 1]; }
  }
  inp.shiftUp = inp.shiftDown = false;

  let rpm = wheelRpm * ratio;
  if (c.gear === 1 && inp.throttle > 0.05 && !inp.reverse) rpm = Math.max(rpm, 5500 + inp.throttle * 2500);
  rpm = clamp(rpm, S.idle, S.redline + 300);

  let Fdrive = 0;
  if (inp.reverse) {
    Fdrive = c.vx > -12 ? -inp.throttle * 7000 : 0;
    rpm = S.idle + inp.throttle * 3000;
  } else if (c.shiftT <= 0) {
    const engBrake = c.vx > 0.5 ? 45 * (rpm / S.redline) : 0;
    const drive = rpm >= S.redline ? 0 : torque(rpm) * inp.throttle;
    Fdrive = ((drive - (1 - inp.throttle) * engBrake) * ratio * 0.92) / S.r;
  }

  // Brakes
  const moving = Math.abs(c.vx) > 0.3;
  const Fbf = moving ? inp.brake * S.brakeMax * S.bias : 0;
  const Fbr = moving ? inp.brake * S.brakeMax * (1 - S.bias) + inp.handbrake * W * 1.3 : 0;

  // Combined slip: longitudinal demand eats into the friction circle
  const uF = Math.min(0.95, Math.abs(c.fyF) / capF);
  const uR = Math.min(0.95, Math.abs(c.fyR) / capR);
  const driveDominant = Math.abs(Fdrive) > Fbr;
  // Assists leave 30% lateral headroom so power/brake never saturates a cornering tyre.
  const hF = Math.min(0.98, uF * 1.3), hR = Math.min(0.98, uR * 1.3);
  const [FxR, latR, satR] = limitFx(
    Fdrive - sgn * Fbr, capR, capR * Math.sqrt(1 - hR * hR),
    driveDominant ? c.tcs : c.abs && inp.handbrake < 0.1,
  );
  const [FxF, latF, satF] = limitFx(-sgn * Fbf, capF, capF * Math.sqrt(1 - hF * hF), c.abs);
  c.spin = driveDominant ? satR : 0;
  c.lock = Math.max(satF, driveDominant ? 0 : satR);
  if (c.spin > 0) rpm = Math.min(S.redline + 200, rpm + c.spin * 1800);
  c.rpm += (rpm - c.rpm) * Math.min(1, dt * 30);

  // Lateral tyre forces (simplified Pacejka on the remaining friction budget)
  const vxa = Math.max(Math.abs(c.vx), 3);
  const aF = Math.atan2(c.vy + S.a * c.r - c.vx * Math.tan(delta), vxa);
  const aR = Math.atan2(c.vy - S.b * c.r, vxa);
  const FyF = -Math.sqrt(Math.max(0, capF * capF - FxF * FxF)) * latF * Math.sin(S.C * Math.atan(S.B * aF));
  const FyR = -Math.sqrt(Math.max(0, capR * capR - FxR * FxR)) * latR * Math.sin(S.C * Math.atan(S.B * aR));
  c.fyF = FyF; c.fyR = FyR;

  // Gravity along the road surface
  const i = c.idx;
  const dH = c.heading - T.heading[i];
  const cH = Math.cos(dH), sH = Math.sin(dH);
  const gx = -G * (T.grade[i] * cH - T.bank[i] * sH);
  const gy = -G * (-T.grade[i] * sH - T.bank[i] * cH);

  const cd = Math.cos(delta), sd = Math.sin(delta);
  const drag = S.kDrag * c.vx * Math.abs(c.vx) + (moving ? sgn * roll * W : 0);
  const ax = (FxF * cd - FyF * sd + FxR - drag) / S.m + gx;
  const ay = (FyF * cd + FxF * sd + FyR) / S.m + gy;
  const rdot = (S.a * (FyF * cd + FxF * sd) - S.b * FyR) / S.Iz;

  const vx0 = c.vx;
  c.vx += (ax + c.vy * c.r) * dt;
  c.vy += (ay - vx0 * c.r) * dt;
  c.r += rdot * dt;

  if (!inp.reverse && inp.throttle < 0.02 && speed < 0.8) { c.vx *= 0.9; c.vy *= 0.9; c.r *= 0.9; }

  const k = Math.min(1, dt * 8);
  c.axF += (ax - c.axF) * k;
  c.ayF += (ay - c.ayF) * k;

  c.heading += c.r * dt;
  const fx = Math.sin(c.heading), fz = -Math.cos(c.heading);
  c.x += (c.vx * fx - c.vy * fz) * dt;
  c.z += (c.vx * fz + c.vy * fx) * dt;

  const slip = Math.max(Math.abs(aF), Math.abs(aR));
  c.slide = clamp((slip - 0.11) / 0.22, 0, 1) * Math.min(1, speed / 8);
}

/** Re-project onto the track, resolve walls. Returns +1/-1 when the start line is crossed. */
export function trackUpdate(c, T) {
  const prev = c.idx;
  T.project(c.x, c.z, c.idx, P);
  c.idx = P.idx; c.lat = P.lat; c.along = P.along;

  const maxLat = T.wallLat - 1.0;
  if (Math.abs(c.lat) > maxLat) {
    const i = c.idx, s = Math.sign(c.lat);
    const nx = T.rx[i] * s, nz = T.rz[i] * s;
    const fx = Math.sin(c.heading), fz = -Math.cos(c.heading);
    let wx = c.vx * fx - c.vy * fz, wz = c.vx * fz + c.vy * fx;
    const vn = wx * nx + wz * nz;
    if (vn > 0) {
      wx -= 1.3 * vn * nx; wz -= 1.3 * vn * nz;
      const scrub = Math.max(0.55, 1 - vn * 0.035);
      wx *= scrub; wz *= scrub;
      c.vx = wx * fx + wz * fz;
      c.vy = -wx * fz + wz * fx;
      c.r *= 0.4;
      c.hit = Math.max(c.hit, vn);
    }
    const over = Math.abs(c.lat) - maxLat;
    c.x -= nx * over; c.z -= nz * over; c.lat = s * maxLat;
  }
  c.y = T.heightAt(c.idx, c.lat, c.along);

  const N = T.n;
  if (prev > N * 0.75 && c.idx < N * 0.25) return 1;
  if (prev < N * 0.25 && c.idx > N * 0.75) return -1;
  return 0;
}

const R = 1.0, OFF = 1.15;

/** Car-to-car contact: two circles per car, equal masses. */
export function collideCars(cars) {
  for (let a = 0; a < cars.length; a++) {
    for (let b = a + 1; b < cars.length; b++) {
      const A = cars[a], B = cars[b];
      const dx0 = B.x - A.x, dz0 = B.z - A.z;
      if (dx0 * dx0 + dz0 * dz0 > 30) continue;
      const afx = Math.sin(A.heading), afz = -Math.cos(A.heading);
      const bfx = Math.sin(B.heading), bfz = -Math.cos(B.heading);
      for (let i = -1; i <= 1; i += 2) {
        for (let j = -1; j <= 1; j += 2) {
          const ax = A.x + afx * OFF * i, az = A.z + afz * OFF * i;
          const bx = B.x + bfx * OFF * j, bz = B.z + bfz * OFF * j;
          const dx = bx - ax, dz = bz - az;
          const d = Math.hypot(dx, dz);
          if (d >= 2 * R || d < 1e-4) continue;
          const nx = dx / d, nz = dz / d, pen = 2 * R - d;
          A.x -= nx * pen * 0.5; A.z -= nz * pen * 0.5;
          B.x += nx * pen * 0.5; B.z += nz * pen * 0.5;
          const awx = A.vx * afx - A.vy * afz, awz = A.vx * afz + A.vy * afx;
          const bwx = B.vx * bfx - B.vy * bfz, bwz = B.vx * bfz + B.vy * bfx;
          const vrel = (bwx - awx) * nx + (bwz - awz) * nz;
          if (vrel < 0) {
            const jn = -0.6 * vrel; // (1 + e) / 2 with e = 0.2
            const nawx = awx - jn * nx, nawz = awz - jn * nz;
            const nbwx = bwx + jn * nx, nbwz = bwz + jn * nz;
            A.vx = nawx * afx + nawz * afz; A.vy = -nawx * afz + nawz * afx;
            B.vx = nbwx * bfx + nbwz * bfz; B.vy = -nbwx * bfz + nbwz * bfx;
            // yaw kick from the off-centre contact
            const la = OFF * i * (afx * nz - afz * nx), lb = OFF * j * (bfx * nz - bfz * nx);
            A.r -= clamp(la * jn * 0.05, -0.6, 0.6);
            B.r += clamp(lb * jn * 0.05, -0.6, 0.6);
            A.hit = Math.max(A.hit, jn); B.hit = Math.max(B.hit, jn);
          }
        }
      }
    }
  }
}
