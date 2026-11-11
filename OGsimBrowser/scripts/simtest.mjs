// Headless check of the simulation: track geometry, an 8-car AI race, and a solo flying lap.
import { createTrack } from '../src/sim/track.js';
import { createRace } from '../src/sim/race.js';

const out = (s) => process.stdout.write(s + '\n');
const fmt = (t) => `${Math.floor(t / 60)}:${(t % 60).toFixed(3).padStart(6, '0')}`;

const T = createTrack();
let kMax = 0, vMin = Infinity, vMax = 0;
for (let i = 0; i < T.n; i++) {
  kMax = Math.max(kMax, Math.abs(T.curv[i]));
  vMin = Math.min(vMin, T.vprof[i]); vMax = Math.max(vMax, T.vprof[i]);
}
out(`track: ${T.length.toFixed(0)} m, ${T.n} samples, min radius ${(1 / kMax).toFixed(1)} m`);
out(`speed profile: ${(vMin * 3.6).toFixed(0)}-${(vMax * 3.6).toFixed(0)} km/h`);

let failed = false;
for (const skill of [0.84, 0.95, 1.0]) {
  const race = createRace(T, { laps: 3, skill, autopilot: true });
  const dt = 1 / 240;
  let hits = 0, vTop = 0, steps = 0, bad = false;
  while (race.finishers < 8 && race.time < 600) {
    race.step(dt);
    steps++;
    for (const c of race.cars) {
      if (c.hit > 6) hits++;
      c.hit = 0;
      vTop = Math.max(vTop, c.vx);
      if (!Number.isFinite(c.x + c.vx + c.r)) bad = true;
    }
    if (bad) break;
  }
  out(`\nskill ${skill}: finished ${race.finishers}/8 in ${fmt(race.time)}, top ${(vTop * 3.6).toFixed(0)} km/h, hard hits ${hits}${bad ? ', NaN!' : ''}`);
  for (const c of race.order) out(`  P${c.place} ${c.tag}  total ${fmt(c.finishTime)}  best ${fmt(c.best)}`);
  if (bad || race.finishers < 8) failed = true;
}
process.exit(failed ? 1 : 0);
