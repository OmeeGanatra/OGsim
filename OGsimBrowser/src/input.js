const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const KEYMAP = {
  ArrowUp: 'up', KeyW: 'up', ArrowDown: 'down', KeyS: 'down', ArrowLeft: 'left', KeyA: 'left',
  ArrowRight: 'right', KeyD: 'right', Space: 'hand',
};
const ACTIONS = { KeyC: 'camera', KeyR: 'reset', Escape: 'pause', KeyP: 'pause', KeyM: 'mute', KeyE: 'shiftUp', KeyQ: 'shiftDown', Enter: 'confirm' };

/** Keyboard + gamepad. Analogue values are ramped so key taps feel like pedal travel. */
export function createInput() {
  const held = {};
  const handlers = {};
  const s = { steer: 0, throttle: 0, brake: 0, handbrake: 0, analog: false, on(a, fn) { handlers[a] = fn; }, poll };
  let padPrev = [];

  addEventListener('keydown', (e) => {
    if (e.target instanceof HTMLInputElement) return;
    if (KEYMAP[e.code]) { held[KEYMAP[e.code]] = true; e.preventDefault(); }
    if (ACTIONS[e.code] && !e.repeat) { handlers[ACTIONS[e.code]]?.(); if (e.code !== 'Enter') e.preventDefault(); }
  });
  addEventListener('keyup', (e) => { if (KEYMAP[e.code]) held[KEYMAP[e.code]] = false; });
  addEventListener('blur', () => { for (const k in held) held[k] = false; });

  function poll(dt) {
    let steer = (held.right ? 1 : 0) - (held.left ? 1 : 0);
    let thr = held.up ? 1 : 0, brk = held.down ? 1 : 0, hand = held.hand ? 1 : 0;
    s.analog = false;
    const pad = navigator.getGamepads?.().find((p) => p && p.connected);
    if (pad) {
      const ax = Math.abs(pad.axes[0]) > 0.08 ? pad.axes[0] : 0;
      const b = (i) => pad.buttons[i]?.value ?? 0;
      if (ax || b(7) > 0.02 || b(6) > 0.02) s.analog = true;
      if (s.analog) { steer = Math.sign(ax) * Math.abs(ax) ** 1.6; thr = Math.max(thr, b(7)); brk = Math.max(brk, b(6)); }
      hand = Math.max(hand, b(0));
      const edge = (i, a) => { if (b(i) > 0.5 && !padPrev[i]) handlers[a]?.(); padPrev[i] = b(i) > 0.5; };
      edge(3, 'camera'); edge(9, 'pause'); edge(5, 'shiftUp'); edge(4, 'shiftDown'); edge(2, 'reset');
    }
    s.steer = steer;
    s.handbrake = hand;
    if (s.analog) { s.throttle = thr; s.brake = brk; }
    else {
      s.throttle = clamp(s.throttle + (thr ? 7 : -9) * dt, 0, 1);
      s.brake = clamp(s.brake + (brk ? 9 : -12) * dt, 0, 1);
    }
  }
  return s;
}
