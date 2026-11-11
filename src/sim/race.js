import { makeCar, placeCar, stepCar, trackUpdate, collideCars } from './physics.js';
import { makeAI, aiControl } from './ai.js';

export const TEAMS = [
  { tag: 'QRK', name: 'Quark', color: 0xff4d1c },
  { tag: 'LPT', name: 'Lepton', color: 0x1cc8ff },
  { tag: 'GLU', name: 'Gluon', color: 0xffd21c },
  { tag: 'MUO', name: 'Muon', color: 0x8a3cff },
  { tag: 'TAU', name: 'Tau', color: 0x21e07a },
  { tag: 'PHO', name: 'Photon', color: 0xf2f2f2 },
  { tag: 'NEU', name: 'Neutrino', color: 0xff2d6f },
  { tag: 'BOS', name: 'Boson', color: 0x2d5bff },
];

export const SKILL = { rookie: 0.84, pro: 0.9, elite: 0.95, alien: 1.0 };

/**
 * @param {object} T track
 * @param {{laps?:number, skill?:number, attract?:boolean, playerColor?:number, playerGrid?:number,
 *   auto?:boolean, assists?:boolean, autopilot?:boolean}} o
 */
export function createRace(T, o = {}) {
  const laps = o.attract ? Infinity : o.laps ?? 3;
  const base = o.skill ?? SKILL.pro;
  const grid = o.attract ? -1 : o.playerGrid ?? 5;
  const cars = [];
  let aiN = 0;
  for (let k = 0; k < 8; k++) {
    const isPlayer = k === grid;
    const team = isPlayer ? { tag: 'YOU', name: 'You', color: o.playerColor ?? 0xff4d1c } : TEAMS[aiN++];
    const c = makeCar({ id: k, ...team, isPlayer });
    // The grid is ordered fastest-first; each row back is slightly slower.
    c.ai = makeAI(base * (1 - (isPlayer ? 0 : k) * 0.006));
    if (isPlayer) { c.auto = o.auto ?? true; c.tcs = c.abs = o.assists ?? true; }
    placeCar(c, T, T.n - 8 - k * 5, k % 2 ? 2.6 : -2.6);
    c.hold = true;
    cars.push(c);
  }

  const race = {
    T, cars, laps, player: grid >= 0 ? cars[grid] : null,
    state: o.attract ? 'racing' : 'countdown',
    cd: 0, goAt: 5 + 0.5 + Math.random() * 0.9, lights: 0, time: 0,
    order: cars.slice(), finishers: 0, autopilot: !!o.autopilot, events: [],

    step(dt) {
      if (race.state === 'countdown') {
        race.cd += dt;
        race.lights = Math.max(0, Math.min(5, Math.floor(race.cd)));
        if (race.cd >= race.goAt) { race.state = 'racing'; race.lights = 0; race.events.push({ type: 'go' }); }
      }
      const live = race.state !== 'countdown';
      if (live) race.time += dt;

      for (const c of cars) {
        const driven = !c.isPlayer || c.finished || race.autopilot;
        if (!live) {
          c.hold = true;
          if (driven) { c.inp.throttle = race.lights >= 4 ? 0.75 : race.lights >= 2 ? 0.35 : 0; c.inp.brake = 0; }
        } else {
          if (c.hold && (!driven || race.time >= c.ai.react || o.attract)) c.hold = false;
          if (driven) {
            aiControl(c, T, cars, dt);
            // Unstick: back on the centreline if parked for too long
            if (!c.hold && Math.abs(c.vx) < 1.5) {
              c.ai.stuck += dt;
              if (c.ai.stuck > 2.5) { placeCar(c, T, c.idx, 0); c.ai.stuck = 0; }
            } else c.ai.stuck = 0;
          }
        }
        stepCar(c, T, dt);
        if (c.hold) continue;
        const cross = trackUpdate(c, T);
        if (cross) onCross(c, cross);
        c.prog = c.cross * T.n + c.idx + c.along / T.ds;
      }
      collideCars(cars);

      race.order.sort((a, b) =>
        a.finished || b.finished
          ? (a.finished ? a.finishTime : Infinity) - (b.finished ? b.finishTime : Infinity)
          : b.prog - a.prog,
      );
      for (let i = 0; i < race.order.length; i++) race.order[i].place = i + 1;
    },
  };

  function onCross(c, dir) {
    c.cross += dir;
    if (c.cross <= c.maxCross) return;
    c.maxCross = c.cross;
    c.lap = c.cross;
    if (c.cross >= 2) {
      const t = race.time - c.lapStart;
      c.last = t;
      const pb = !c.best || t < c.best;
      if (pb) c.best = t;
      c.lapStart = race.time;
      race.events.push({ type: 'lap', car: c, time: t, pb });
    }
    if (c.cross > laps && !c.finished) {
      c.finished = true;
      c.finishTime = race.time;
      c.ai.skill = 0.6;
      race.finishers++;
      race.events.push({ type: 'finish', car: c });
      if (c.isPlayer) race.state = 'finished';
    }
  }

  for (const c of cars) c.prog = c.idx; // grid order before the first step
  cars.forEach((c, i) => { c.place = i + 1; c.lap = 0; });
  return race;
}
