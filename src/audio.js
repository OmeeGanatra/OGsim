import { SPEC } from './sim/spec.js';

/** Fully synthesised audio: engine voices, tyre scrub, wind, surface rumble, impacts, start beeps. */
export class GameAudio {
  constructor() { this.ctx = null; this.muted = false; }

  start() {
    if (this.ctx) { this.ctx.resume(); return; }
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) return;
    const ctx = (this.ctx = new AC());
    this.master = ctx.createGain(); this.master.gain.value = 0.55;
    const comp = ctx.createDynamicsCompressor();
    this.master.connect(comp); comp.connect(ctx.destination);

    const len = ctx.sampleRate * 2;
    this.noiseBuf = ctx.createBuffer(1, len, ctx.sampleRate);
    const d = this.noiseBuf.getChannelData(0);
    for (let i = 0; i < len; i++) d[i] = Math.random() * 2 - 1;

    this.eng = this.engine(1);
    this.opp = this.engine(0.6);
    this.tyre = this.noise('bandpass', 950, 2.5);
    this.wind = this.noise('lowpass', 600, 0.4);
    this.rumble = this.noise('lowpass', 110, 1);
  }

  engine(level) {
    const ctx = this.ctx;
    const out = ctx.createGain(); out.gain.value = 0;
    const lp = ctx.createBiquadFilter(); lp.type = 'lowpass'; lp.frequency.value = 900; lp.Q.value = 1.2;
    const shaper = ctx.createWaveShaper();
    const curve = new Float32Array(257);
    for (let i = 0; i < 257; i++) { const x = (i / 128 - 1) * 2.4; curve[i] = Math.tanh(x); }
    shaper.curve = curve;
    const oscs = [['sawtooth', 1, 0.5], ['sawtooth', 0.5, 0.5], ['square', 0.25, 0.3], ['sawtooth', 1.007, 0.25]].map(([type, mul, g]) => {
      const o = ctx.createOscillator(); o.type = type;
      const gn = ctx.createGain(); gn.gain.value = g;
      o.connect(gn); gn.connect(shaper); o.start();
      return { o, mul };
    });
    shaper.connect(lp); lp.connect(out); out.connect(this.master);
    return { oscs, lp, out, level };
  }

  noise(type, freq, q) {
    const ctx = this.ctx;
    const src = ctx.createBufferSource(); src.buffer = this.noiseBuf; src.loop = true;
    const f = ctx.createBiquadFilter(); f.type = type; f.frequency.value = freq; f.Q.value = q;
    const g = ctx.createGain(); g.gain.value = 0;
    src.connect(f); f.connect(g); g.connect(this.master); src.start();
    return { f, g };
  }

  setEngine(v, rpm, throttle, gain) {
    const t = this.ctx.currentTime, f = (rpm / 60) * 4; // V8 firing frequency
    for (const { o, mul } of v.oscs) o.frequency.setTargetAtTime(f * mul, t, 0.02);
    v.lp.frequency.setTargetAtTime(500 + throttle * 2600 + (rpm / SPEC.redline) * 2200, t, 0.04);
    v.out.gain.setTargetAtTime(gain * v.level * (0.07 + 0.2 * throttle), t, 0.05);
  }

  /** @param {object} c focus car  @param {{rpm:number, dist:number, closing:number}|null} near nearest rival */
  update(c, near, active) {
    if (!this.ctx) return;
    const t = this.ctx.currentTime, on = active && !this.muted ? 1 : 0;
    const v = Math.hypot(c.vx, c.vy);
    this.setEngine(this.eng, c.rpm, c.hold || !c.inp.reverse ? c.inp.throttle : 0.4, on);
    if (near) this.setEngine(this.opp, near.rpm * (1 + near.closing * 0.004), 0.8, on * Math.min(1, 9 / (near.dist + 2)));
    else this.opp.out.gain.setTargetAtTime(0, t, 0.05);
    const scrub = Math.max(c.slide, c.lock, c.spin * 0.8);
    this.tyre.g.gain.setTargetAtTime(on * scrub * 0.22 * (c.surface === 2 ? 0.2 : 1), t, 0.05);
    this.tyre.f.frequency.setTargetAtTime(800 + scrub * 500, t, 0.1);
    this.wind.g.gain.setTargetAtTime(on * Math.min(1, (v / 90) ** 2) * 0.3, t, 0.1);
    this.rumble.g.gain.setTargetAtTime(on * (c.surface ? (c.surface === 2 ? 0.9 : 0.6) : 0) * Math.min(1, v / 25), t, 0.04);
  }

  beep(freq, dur = 0.18, gain = 0.25) {
    if (!this.ctx || this.muted) return;
    const ctx = this.ctx, t = ctx.currentTime;
    const o = ctx.createOscillator(); o.type = 'square'; o.frequency.value = freq;
    const g = ctx.createGain(); g.gain.setValueAtTime(gain, t); g.gain.exponentialRampToValueAtTime(0.001, t + dur);
    o.connect(g); g.connect(this.master); o.start(t); o.stop(t + dur + 0.02);
  }

  thump(strength) {
    if (!this.ctx || this.muted) return;
    const ctx = this.ctx, t = ctx.currentTime;
    const src = ctx.createBufferSource(); src.buffer = this.noiseBuf;
    const f = ctx.createBiquadFilter(); f.type = 'lowpass'; f.frequency.value = 500;
    const g = ctx.createGain(); g.gain.setValueAtTime(Math.min(0.9, 0.15 + strength * 0.05), t); g.gain.exponentialRampToValueAtTime(0.001, t + 0.3);
    src.connect(f); f.connect(g); g.connect(this.master); src.start(t, Math.random()); src.stop(t + 0.32);
  }

  toggleMute() { this.muted = !this.muted; return this.muted; }
  suspend() { this.ctx?.suspend(); }
  resume() { this.ctx?.resume(); }
}
