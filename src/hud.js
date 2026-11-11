import { SPEC } from './sim/spec.js';

const $ = (id) => document.getElementById(id);
const hex = (c) => '#' + c.toString(16).padStart(6, '0');

export function fmtTime(t) {
  if (!t || !Number.isFinite(t)) return '–';
  const m = Math.floor(t / 60);
  return `${m}:${(t - m * 60).toFixed(3).padStart(6, '0')}`;
}

export function createHud(T) {
  const el = {};
  for (const id of ['hud', 'posN', 'posT', 'lapN', 'lapT', 'tower', 'tCur', 'tLast', 'tBest', 'delta', 'minimap', 'rpmbar', 'gear', 'speed', 'pT', 'pB', 'assists', 'lights', 'msg', 'camName']) el[id] = $(id);
  const set = (node, v) => { if (node.textContent !== v) node.textContent = v; };

  const leds = [];
  for (let i = 0; i < 18; i++) { const d = document.createElement('i'); if (i >= 15) d.className = 'hi'; else if (i >= 10) d.className = 'mid'; el.rpmbar.append(d); leds.push(d); }
  const lamps = [...el.lights.children];

  // Minimap: static outline, redrawn dots
  const mm = el.minimap, g = mm.getContext('2d');
  const B = T.bounds, pad = 14;
  const sc = Math.min((mm.width - pad * 2) / (B.maxX - B.minX), (mm.height - pad * 2) / (B.maxZ - B.minZ));
  const ox = (mm.width - (B.maxX - B.minX) * sc) / 2, oz = (mm.height - (B.maxZ - B.minZ) * sc) / 2;
  const mx = (x) => ox + (x - B.minX) * sc, mz = (z) => oz + (z - B.minZ) * sc;
  const outline = new Path2D();
  for (let i = 0; i < T.n; i += 3) { if (i) outline.lineTo(mx(T.px[i]), mz(T.pz[i])); else outline.moveTo(mx(T.px[i]), mz(T.pz[i])); }
  outline.closePath();

  let msgT = 0, ledN = -1;

  return {
    show(v) { el.hud.classList.toggle('hidden', !v); },
    lights(n, visible) {
      el.lights.classList.toggle('show', visible);
      lamps.forEach((l, i) => l.classList.toggle('on', i < n));
    },
    message(html, secs = 2) { el.msg.innerHTML = html; el.msg.classList.add('show'); msgT = secs; },
    camera(name) { set(el.camName, name); },

    frame(c, race, dt, delta) {
      if (msgT > 0 && (msgT -= dt) <= 0) el.msg.classList.remove('show');
      set(el.speed, String(Math.round(Math.abs(c.vx) * 3.6)));
      set(el.gear, c.inp.reverse ? 'R' : String(c.gear));
      const n = Math.round(((c.rpm - 5000) / (SPEC.redline - 5000)) * 18);
      if (n !== ledN) { ledN = n; leds.forEach((l, i) => l.classList.toggle('on', i < n)); }
      el.rpmbar.classList.toggle('shift', c.rpm > 12050);
      el.pT.style.height = `${(c.inp.reverse ? 0 : c.inp.throttle) * 100}%`;
      el.pB.style.height = `${(c.inp.reverse ? c.inp.throttle : c.inp.brake) * 100}%`;
      set(el.posN, String(c.place)); set(el.posT, String(race.cars.length));
      set(el.lapN, String(Math.min(Math.max(c.lap, 1), race.laps))); set(el.lapT, String(race.laps));
      set(el.tCur, c.finished ? fmtTime(c.finishTime) : fmtTime(Math.max(0.001, race.time - c.lapStart)));
      set(el.tLast, fmtTime(c.last)); set(el.tBest, fmtTime(c.best));
      if (delta == null) { set(el.delta, ''); }
      else { set(el.delta, `${delta <= 0 ? '−' : '+'}${Math.abs(delta).toFixed(2)}`); el.delta.className = delta <= 0 ? 'up' : 'down'; }
    },

    /** Slower-changing widgets: call ~10x per second. */
    slow(c, race) {
      const lead = race.order[0];
      el.tower.innerHTML = race.order.map((o) => {
        const gap = o === lead ? (o.finished ? 'FIN' : 'LEAD') : o.finished ? `+${(o.finishTime - lead.finishTime).toFixed(1)}` : `+${(((lead.prog - o.prog) * T.ds) / Math.max(25, Math.hypot(o.vx, o.vy))).toFixed(1)}`;
        return `<div class="${o === c ? 'me' : ''}"><span>${o.place}</span><i style="background:${hex(o.color)}"></i><b>${o.tag}</b><em>${gap}</em></div>`;
      }).join('');
      el.assists.innerHTML = c.isPlayer
        ? `<span class="${c.tcs ? '' : 'act'}">TCS ${c.tcs ? 'ON' : 'OFF'}</span><span class="${c.abs ? '' : 'act'}">ABS ${c.abs ? 'ON' : 'OFF'}</span><span>${c.auto ? 'AUTO' : 'MANUAL'}</span>`
        : '';

      g.clearRect(0, 0, mm.width, mm.height);
      g.lineJoin = 'round';
      g.strokeStyle = 'rgba(8,9,12,0.75)'; g.lineWidth = 9; g.stroke(outline);
      g.strokeStyle = '#eceae4'; g.lineWidth = 3.5; g.stroke(outline);
      g.fillStyle = '#ff5a1f'; g.fillRect(mx(T.px[0]) - 2, mz(T.pz[0]) - 7, 4, 14);
      for (const o of race.cars) {
        if (o === c) continue;
        g.beginPath(); g.arc(mx(o.x), mz(o.z), 4, 0, 7); g.fillStyle = hex(o.color); g.fill();
        g.lineWidth = 1; g.strokeStyle = '#0b0c10'; g.stroke();
      }
      g.beginPath(); g.arc(mx(c.x), mz(c.z), 6.5, 0, 7); g.fillStyle = hex(c.color); g.fill();
      g.lineWidth = 2.5; g.strokeStyle = '#fff'; g.stroke();
    },
  };
}
