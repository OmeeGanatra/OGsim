import { CatmullRomCurve3, Vector3 } from 'three';
import { SPEC, G } from './spec.js';

// Boson Ring control points [x, y, z] in metres. Counter-clockwise, start/finish on the long straight.
const PTS = [
  [-100, 0, 250], [150, 0, 250], [330, 1, 240], [400, 3, 180], [390, 6, 90], [300, 9, 40],
  [220, 10, 70], [140, 11, 30], [60, 13, -40], [80, 16, -140], [190, 18, -200], [310, 17, -180],
  [420, 14, -230], [430, 11, -330], [340, 9, -380], [220, 8, -340], [60, 7, -330], [-150, 5, -320],
  [-330, 3, -300], [-420, 2, -220], [-400, 2, -110], [-300, 3, -60], [-215, 4, -30], [-190, 4, 20], [-270, 3, 70],
  [-400, 2, 80], [-470, 1, 160], [-420, 0, 240], [-300, 0, 250],
];

const wrapA = (a) => {
  while (a > Math.PI) a -= 2 * Math.PI;
  while (a < -Math.PI) a += 2 * Math.PI;
  return a;
};
const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);

function smooth(src, win, passes) {
  const n = src.length;
  let a = Float32Array.from(src);
  let b = new Float32Array(n);
  for (let p = 0; p < passes; p++) {
    let sum = 0;
    for (let j = -win; j <= win; j++) sum += a[(j + n) % n];
    for (let i = 0; i < n; i++) {
      b[i] = sum / (2 * win + 1);
      sum += a[(i + win + 1) % n] - a[(i - win + n) % n];
    }
    [a, b] = [b, a];
  }
  return a;
}

export function createTrack() {
  const curve = new CatmullRomCurve3(PTS.map((p) => new Vector3(p[0], p[1], p[2])), true, 'centripetal');
  curve.arcLengthDivisions = 6000;
  const length = curve.getLength();
  const n = Math.round(length / 2);
  const ds = length / n;
  const pts = curve.getSpacedPoints(n);

  const px = new Float32Array(n), py = new Float32Array(n), pz = new Float32Array(n);
  const tx = new Float32Array(n), tz = new Float32Array(n), rx = new Float32Array(n), rz = new Float32Array(n);
  const heading = new Float32Array(n), grade = new Float32Array(n);
  for (let i = 0; i < n; i++) { px[i] = pts[i].x; py[i] = pts[i].y; pz[i] = pts[i].z; }
  for (let i = 0; i < n; i++) {
    const a = (i - 1 + n) % n, b = (i + 1) % n;
    const dx = px[b] - px[a], dy = py[b] - py[a], dz = pz[b] - pz[a];
    const hl = Math.hypot(dx, dz);
    tx[i] = dx / hl; tz[i] = dz / hl;
    rx[i] = -tz[i]; rz[i] = tx[i]; // right = tangent x up
    heading[i] = Math.atan2(tx[i], -tz[i]);
    grade[i] = dy / hl;
  }
  let curv = new Float32Array(n);
  for (let i = 0; i < n; i++) {
    curv[i] = wrapA(heading[(i + 1) % n] - heading[(i - 1 + n) % n]) / (2 * ds);
  }
  curv = smooth(curv, 3, 2);
  const bank = new Float32Array(n); // lateral slope; +lat side drops in right-handers
  const bankS = smooth(curv, 10, 2);
  for (let i = 0; i < n; i++) bank[i] = clamp(bankS[i] * 3.0, -0.05, 0.05);

  const halfWidth = 7, kerbWidth = 1.4, wallLat = 18.4;

  // --- Racing line: inside at the apex, outside on entry and exit ---
  const kn = smooth(curv, 15, 3), kw = smooth(curv, 60, 3);
  let line = new Float32Array(n);
  const maxOff = halfWidth - 1.5;
  for (let i = 0; i < n; i++) line[i] = clamp(900 * (kn[i] - 1.3 * kw[i]), -maxOff, maxOff);
  line = smooth(line, 8, 2);

  const lx = new Float32Array(n), lz = new Float32Array(n);
  for (let i = 0; i < n; i++) { lx[i] = px[i] + rx[i] * line[i]; lz[i] = pz[i] + rz[i] * line[i]; }
  let lcurv = new Float32Array(n);
  for (let i = 0; i < n; i++) {
    const a = (i - 2 + n) % n, b = (i + 2) % n;
    const h0 = Math.atan2(lx[i] - lx[a], -(lz[i] - lz[a]));
    const h1 = Math.atan2(lx[b] - lx[i], -(lz[b] - lz[i]));
    const d = Math.hypot(lx[b] - lx[a], lz[b] - lz[a]) / 2;
    lcurv[i] = wrapA(h1 - h0) / d;
  }
  lcurv = smooth(lcurv, 4, 2);

  // --- Speed profile along the racing line ---
  const muLat = 1.5, aBrake = 12.5, vTop = 92;
  const vprof = new Float32Array(n);
  for (let i = 0; i < n; i++) {
    const den = Math.abs(lcurv[i]) - (muLat * SPEC.kDf) / SPEC.m;
    vprof[i] = den > 1e-4 ? Math.min(vTop, Math.sqrt((muLat * G) / den)) : vTop;
  }
  for (let pass = 0; pass < 2; pass++) {
    for (let i = n - 1; i >= 0; i--) {
      const nx = vprof[(i + 1) % n];
      vprof[i] = Math.min(vprof[i], Math.sqrt(nx * nx + 2 * aBrake * ds));
    }
  }

  let minX = Infinity, maxX = -Infinity, minZ = Infinity, maxZ = -Infinity;
  for (let i = 0; i < n; i++) {
    minX = Math.min(minX, px[i]); maxX = Math.max(maxX, px[i]);
    minZ = Math.min(minZ, pz[i]); maxZ = Math.max(maxZ, pz[i]);
  }

  const T = {
    n, ds, length, px, py, pz, tx, tz, rx, rz, heading, grade, curv, bank, line, vprof,
    halfWidth, kerbWidth, wallLat,
    bounds: { minX, maxX, minZ, maxZ },

    // Nearest centreline sample to (x, z). `hint` is the previous index (or -1).
    project(x, z, hint, out) {
      let best = -1, bd = Infinity;
      if (hint >= 0) {
        for (let j = -10; j <= 30; j++) {
          const i = (hint + j + n) % n;
          const dx = x - px[i], dz = z - pz[i], d = dx * dx + dz * dz;
          if (d < bd) { bd = d; best = i; }
        }
      }
      if (bd > 2500) {
        for (let i = 0; i < n; i++) {
          const dx = x - px[i], dz = z - pz[i], d = dx * dx + dz * dz;
          if (d < bd) { bd = d; best = i; }
        }
      }
      const dx = x - px[best], dz = z - pz[best];
      out.idx = best;
      out.lat = dx * rx[best] + dz * rz[best];
      out.along = dx * tx[best] + dz * tz[best];
      out.dist = Math.sqrt(bd);
      return out;
    },

    heightAt(i, lat, along) {
      return py[i] + grade[i] * along - clamp(lat, -wallLat, wallLat) * bank[i];
    },
  };
  return T;
}
