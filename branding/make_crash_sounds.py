"""Builds the OGSIM impact sounds into ue/OgDrive/UI/audio:
    crash_heavy_0..2   high-speed hit on a vehicle (body thump, sheet metal buckling, plastic, glass, debris)
    crash_light_0..2   fender-bender / side-swipe
    wall_hit_0..1      dull hit on a concrete barrier
    scrape_loop        seamless loop of bodywork dragging along concrete

Metal, plastic, concrete and debris are modelled physically (struck plates as banks of decaying resonances, buckling as
a burst of such strikes, noise shaped to each material). Glass is real: recordings by Gravity Sound (CC BY 4.0) in
branding/audio_src, see branding/SOUND_SOURCES.md.

    <venv>/bin/python branding/make_crash_sounds.py     then import with ue/OgDrive/Scripts/import_ui.py
"""
import os, struct, wave
import numpy as np

SR = 48000
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(os.path.dirname(HERE), 'ue', 'OgDrive', 'UI', 'audio')
SRC = os.path.join(HERE, 'audio_src')


# ------------------------------------------------------------------ helpers
def read_wav(path):
    """Mono float samples at SR from a PCM / float wav of any common format."""
    d = open(path, 'rb').read()
    pos, fmt, data = 12, None, None
    while pos + 8 <= len(d):
        cid, size = d[pos:pos + 4], struct.unpack('<I', d[pos + 4:pos + 8])[0]
        if cid == b'fmt ': fmt = d[pos + 8:pos + 8 + size]
        elif cid == b'data': data = d[pos + 8:pos + 8 + size]
        pos += 8 + size + (size & 1)
    tag, ch, sr, _, _, bits = struct.unpack('<HHIIHH', fmt[:16])
    if tag == 0xFFFE: tag = struct.unpack('<H', fmt[24:26])[0]
    if tag == 3: x = np.frombuffer(data, '<f4' if bits == 32 else '<f8').astype(np.float64)
    elif bits == 16: x = np.frombuffer(data, '<i2') / 32768.0
    elif bits == 24:
        b = np.frombuffer(data[:len(data) // 3 * 3], np.uint8).reshape(-1, 3).astype(np.int32)
        v = b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16); v = np.where(v & 0x800000, v - (1 << 24), v); x = v / 8388608.0
    else: x = np.frombuffer(data, '<i4') / 2147483648.0
    x = x[:len(x) // ch * ch].reshape(-1, ch).mean(axis=1)
    if sr != SR:
        n = int(len(x) * SR / sr)
        x = np.interp(np.arange(n) * sr / SR, np.arange(len(x)), x)
    return x


def write_wav(name, y, peak_db=-1.0):
    y = y - np.mean(y)
    y = y / (np.max(np.abs(y)) + 1e-12) * 10 ** (peak_db / 20)
    with wave.open(os.path.join(OUT, name + '.wav'), 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((np.clip(y, -1, 1) * 32767).astype('<i2').tobytes())
    return y


def shape(x, lo, hi, tilt=0.0, soft=0.35):
    """Zero-phase band limit with smooth (log-gaussian) skirts; tilt in dB/octave around 1 kHz."""
    n = len(x); f = np.fft.rfftfreq(n, 1 / SR); f[0] = 1e-3
    g = 1 / (1 + (lo / f) ** (2 / soft)) / (1 + (f / hi) ** (2 / soft))
    g *= (f / 1000.0) ** (tilt / 6.02)
    return np.fft.irfft(np.fft.rfft(x) * g, n)


def env(n, attack, decay):
    t = np.arange(n) / SR
    return np.minimum(1, t / max(attack, 1e-5)) * np.exp(-t / decay)


def add(out, y, at):
    i = int(at * SR)
    if i >= len(out): return
    m = min(len(y), len(out) - i); out[i:i + m] += y[:m]


def plate(rng, size, hard, sec=0.45):
    """One strike on a sheet-metal panel: a bank of inharmonic bending modes, each a decaying sinusoid. `size` lowers the
    modes (a door or bonnet rings lower than a wing), `hard` puts more energy in the high modes. Thin car steel is well
    damped by paint, sealer and trim, so the ring lasts tens of milliseconds, not a bell's seconds."""
    n = int(sec * SR); t = np.arange(n) / SR; y = np.zeros(n)
    f0 = rng.uniform(95, 150) / size
    k = np.arange(1, 34)
    freqs = f0 * (k ** 1.55) * rng.uniform(0.9, 1.1, len(k))          # plate modes are denser and stretched, never harmonic
    for f in freqs[freqs < 9000]:
        amp = (f / f0) ** (-0.75 + 0.5 * hard) * rng.uniform(0.3, 1.0)
        tau = rng.uniform(0.02, 0.06) * (400.0 / (f + 250.0)) ** 0.55 + 0.006
        y += amp * np.sin(2 * np.pi * f * t + rng.uniform(0, 6.28)) * np.exp(-t / tau)
    y *= np.minimum(1, t / 0.0006)
    return y / (np.max(np.abs(y)) + 1e-9)


def buckle(rng, sec, hits, size, hard):
    """Sheet metal folding: a rush of panel strikes and creases that thins out as the energy is spent, over a bed of
    broadband tearing noise."""
    n = int(sec * SR); y = np.zeros(n)
    times = np.sort(rng.exponential(sec / 4.5, hits)); times = times[times < sec * 0.95]
    for tm in times:
        a = np.exp(-tm / (sec / 2.5)) * rng.uniform(0.35, 1.0)
        add(y, plate(rng, size * rng.uniform(0.6, 1.5), hard * rng.uniform(0.6, 1.2), rng.uniform(0.12, 0.3)) * a, tm)
        m = int(rng.uniform(0.004, 0.02) * SR)                                  # the crease itself: a short rip of noise
        add(y, shape(rng.standard_normal(m + 64), 500, 7000, -1.5)[:m] * env(m, 0.0004, m / SR / 3) * a * 0.9, tm)
    bed = shape(rng.standard_normal(n), 250, 5200, -3.0) * env(n, 0.002, sec / 3.2)
    grain = np.abs(shape(rng.standard_normal(n), 25, 140, 0.0)); grain /= grain.max()   # crumpling is lumpy, not a hiss
    return y + bed * (0.35 + 1.2 * grain) * 0.5 * np.max(np.abs(y))


def thump(rng, f_start, f_end, sec, weight=1.0):
    """The mass of the hit: a falling low tone (structure flexing) plus low-passed air shove."""
    n = int(sec * SR); t = np.arange(n) / SR
    f = f_end + (f_start - f_end) * np.exp(-t / (sec / 5))
    tone = np.sin(2 * np.pi * np.cumsum(f) / SR) * env(n, 0.002, sec / 3.5)
    air = shape(rng.standard_normal(n), 28, 190, -2.0); air = air / np.max(np.abs(air)) * env(n, 0.003, sec / 5)
    return np.tanh((tone + 0.8 * air) * 1.6 * weight)


def plastic(rng, count, spread):
    """Bumper covers and lamp housings snapping: dry, bright cracks with almost no ring."""
    n = int((spread + 0.08) * SR); y = np.zeros(n)
    for tm in np.sort(rng.uniform(0, spread, count)):
        m = int(rng.uniform(0.003, 0.011) * SR)
        c = shape(rng.standard_normal(m + 128), rng.uniform(900, 1800), rng.uniform(5000, 9000), 0.0)[:m] * env(m, 0.0002, m / SR / 2.5)
        f = rng.uniform(700, 1900); t = np.arange(m) / SR
        add(y, (c / (np.max(np.abs(c)) + 1e-9) + 0.5 * np.sin(2 * np.pi * f * t) * np.exp(-t / 0.004)) * rng.uniform(0.4, 1.0), tm)
    return y


def debris(rng, sec, count):
    """Bits landing on the road afterwards: small hard ticks and tinkles, thinning out."""
    n = int(sec * SR); y = np.zeros(n)
    for tm in np.sort(rng.exponential(sec / 3.0, count)):
        if tm > sec - 0.06: continue
        m = int(rng.uniform(0.008, 0.045) * SR); t = np.arange(m) / SR
        f = rng.uniform(1800, 8500)
        ping = sum(np.sin(2 * np.pi * f * r * t + rng.uniform(0, 6)) * np.exp(-t / rng.uniform(0.003, 0.014)) for r in (1.0, rng.uniform(1.4, 1.9), rng.uniform(2.3, 3.1)))
        tick = shape(rng.standard_normal(m + 64), 1500, 9000)[:m] * np.exp(-t / 0.0015)
        add(y, (ping * 0.5 + tick / (np.max(np.abs(tick)) + 1e-9)) * rng.uniform(0.2, 1.0) * np.exp(-tm / (sec / 1.8)), tm)
    return y


def glass(rng, idx, sec, hp=900):
    """A real pane breaking, cut from its onset, cleaned of rumble and faded to length."""
    g = read_wav(os.path.join(SRC, f'glass_{idx}.wav'))
    e = np.abs(g); start = max(0, int(np.argmax(e > 0.12 * e.max())) - int(0.002 * SR))
    g = g[start:start + int(sec * SR)]
    g = shape(np.pad(g, (0, max(0, int(sec * SR) - len(g)))), hp, 16000)
    n = len(g); t = np.arange(n) / SR
    g *= np.minimum(1, t / 0.001) * np.minimum(1, (sec - t) / (sec * 0.35))
    return g / (np.max(np.abs(g)) + 1e-9)


def finish(y, tail=0.03):
    """Glue: gentle saturation (a loud bang overloads ear and microphone alike), then a clean end."""
    y = y / (np.max(np.abs(y)) + 1e-9)
    y = np.tanh(y * 1.8) / np.tanh(1.8)
    m = int(tail * SR); y[-m:] *= np.linspace(1, 0, m) ** 2
    return y


def norm(y, gain): return y / (np.max(np.abs(y)) + 1e-9) * gain


# ------------------------------------------------------------------ the sounds
def crash_heavy(seed, sec, glass_idx):
    rng = np.random.default_rng(seed); n = int(sec * SR); y = np.zeros(n)
    add(y, norm(thump(rng, rng.uniform(105, 140), rng.uniform(38, 48), 0.45, 1.2), 0.36), 0.0)
    add(y, norm(plate(rng, 1.6, 0.9, 0.35), 0.75), 0.0)                              # first contact: one big panel
    add(y, norm(buckle(rng, rng.uniform(0.5, 0.75), int(rng.integers(34, 52)), 1.2, 0.8), 0.95), 0.004)
    add(y, norm(plastic(rng, int(rng.integers(5, 9)), 0.22), 0.5), 0.006)
    add(y, norm(glass(rng, glass_idx, min(1.1, sec - 0.12)), 0.5), rng.uniform(0.03, 0.07))
    add(y, norm(buckle(rng, 0.3, 9, 0.9, 0.5), 0.3), rng.uniform(0.28, 0.4))         # secondary: the other vehicle, parts folding back
    add(y, norm(debris(rng, sec - 0.3, int(rng.integers(28, 44))), 0.2), 0.25)
    return finish(y, 0.08)


def crash_light(seed, sec):
    rng = np.random.default_rng(seed); n = int(sec * SR); y = np.zeros(n)
    add(y, norm(thump(rng, rng.uniform(120, 160), rng.uniform(55, 70), 0.22, 0.8), 0.24), 0.0)
    add(y, norm(plate(rng, 1.1, 0.6, 0.25), 0.8), 0.0)
    add(y, norm(buckle(rng, rng.uniform(0.2, 0.32), int(rng.integers(9, 16)), 0.95, 0.6), 0.75), 0.003)
    add(y, norm(plastic(rng, int(rng.integers(3, 6)), 0.12), 0.65), 0.004)
    # paint and plastic rubbing as the two bodies slide past each other
    m = int((sec - 0.1) * SR); rub = shape(rng.standard_normal(m), 600, 4200, -2.0)
    chat = np.abs(shape(rng.standard_normal(m), 30, 110)); chat /= chat.max()
    add(y, norm(rub * (0.3 + chat) * env(m, 0.01, (sec - 0.1) / 3), 0.22), 0.06)
    add(y, norm(debris(rng, sec - 0.2, int(rng.integers(5, 10))), 0.12), 0.15)
    return finish(y, 0.05)


def wall_hit(seed, sec):
    rng = np.random.default_rng(seed); n = int(sec * SR); y = np.zeros(n)
    # concrete does not ring: a dead, heavy knock, with the car's own panel and wheel taking the hit
    add(y, norm(thump(rng, rng.uniform(85, 110), rng.uniform(42, 52), 0.3, 1.1), 0.5), 0.0)
    m = int(0.09 * SR); knock = shape(rng.standard_normal(m), 180, 1500, -4.0) * env(m, 0.0006, 0.016)
    add(y, norm(knock, 0.8), 0.0)
    add(y, norm(plate(rng, 1.3, 0.35, 0.22), 0.45), 0.001)
    add(y, norm(buckle(rng, 0.16, 6, 1.1, 0.4), 0.4), 0.004)
    add(y, norm(plastic(rng, 3, 0.06), 0.3), 0.003)
    g = int(0.3 * SR); grit = shape(rng.standard_normal(g), 1200, 7000, -1.0) * env(g, 0.004, 0.07)
    add(y, norm(grit, 0.1), 0.02)
    return finish(y, 0.05)


def scrape_loop(seed, sec):
    """Bodywork dragged along a concrete barrier, built entirely from signals that are periodic over the loop length
    (shaped in the frequency domain, placed with wrap-around), so the end runs into the start with no seam."""
    rng = np.random.default_rng(seed); n = int(sec * SR)
    f = np.fft.rfftfreq(n, 1 / SR); f[0] = 1e-3

    def pnoise(lo, hi, tilt=0.0):                      # periodic band noise
        spec = (rng.standard_normal(len(f)) + 1j * rng.standard_normal(len(f)))
        spec *= 1 / (1 + (lo / f) ** 6) / (1 + (f / hi) ** 6) * (f / 1000.0) ** (tilt / 6.02)
        x = np.fft.irfft(spec, n); return x / np.max(np.abs(x))

    def slow(lo, hi):                                  # periodic slow control signal in 0..1
        x = pnoise(lo, hi); x = (x - x.min()) / (x.max() - x.min()); return x

    grind = pnoise(300, 5000, -4.5)                    # steel on concrete: broadband, weighted to the low mids
    chatter = np.abs(pnoise(35, 120)) ** 0.8           # stick-slip: the panel grabs and releases tens of times a second
    y = grind * (0.25 + 1.1 * chatter / chatter.max()) * (0.7 + 0.3 * slow(0.4, 2.5))
    # the dragged panel sings at its own resonances, each drifting in and out
    for fr, q in ((310, 9), (540, 12), (890, 14), (1420, 16), (2260, 18), (3350, 20)):
        fr *= rng.uniform(0.94, 1.06)
        spec = (rng.standard_normal(len(f)) + 1j * rng.standard_normal(len(f))) / (1 + ((f - fr) / (fr / q / 2)) ** 2)
        res = np.fft.irfft(spec, n); res /= np.max(np.abs(res))
        y += res * 0.28 * (0.3 + 0.7 * slow(0.4, 3.0)) * (0.5 + chatter / chatter.max())
    y += 0.25 * pnoise(45, 160) * (0.6 + 0.4 * slow(0.4, 2.0))                     # body rumble through the structure
    # grit and aggregate: hard ticks, wrapped round the loop
    grit = np.zeros(n)
    for _ in range(int(55 * sec)):
        m = int(rng.uniform(0.002, 0.007) * SR); t = np.arange(m) / SR
        tick = rng.standard_normal(m) * np.exp(-t / rng.uniform(0.0006, 0.002)) * rng.uniform(0.2, 1.0)
        idx = (int(rng.integers(0, n)) + np.arange(m)) % n
        grit[idx] += tick
    grit = np.fft.irfft(np.fft.rfft(grit) * (1 / (1 + (1800 / f) ** 4)), n)
    y += 0.14 * grit / np.max(np.abs(grit))
    y = np.tanh(y / np.max(np.abs(y)) * 1.5)
    return y


def report(name, y):
    n = len(y); rms = np.sqrt(np.mean(y ** 2)); pk = np.max(np.abs(y))
    def centroid(seg):
        if len(seg) < 256: return 0.0
        s = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))); fr = np.fft.rfftfreq(len(seg), 1 / SR)
        return float((s * fr).sum() / (s.sum() + 1e-12))
    q = n // 4
    cents = [centroid(y[i * q:(i + 1) * q]) for i in range(4)]
    lowfrac = float(np.sum(np.abs(np.fft.rfft(y))[: int(150 * n / SR)] ** 2) / np.sum(np.abs(np.fft.rfft(y)) ** 2))
    e = np.abs(y); att = int(np.argmax(e > 0.5 * pk)) / SR * 1000
    t60 = next((i for i in range(n - 1, 0, -1) if e[i] > pk * 10 ** (-40 / 20)), 0) / SR
    print(f'{name:15s} {n / SR:5.2f}s peak {20 * np.log10(pk):5.1f} dBFS rms {20 * np.log10(rms):6.1f} dB  attack {att:5.1f} ms  -40dB at {t60:4.2f}s  '
          f'centroid by quarter {cents[0]:5.0f}/{cents[1]:5.0f}/{cents[2]:5.0f}/{cents[3]:5.0f} Hz  energy<150Hz {100 * lowfrac:4.1f}%')


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    for i, (sec, gi) in enumerate(((1.7, 1), (1.45, 3), (1.55, 4))): report(f'crash_heavy_{i}', write_wav(f'crash_heavy_{i}', crash_heavy(100 + i, sec, gi)))
    for i, sec in enumerate((0.7, 0.6, 0.85)): report(f'crash_light_{i}', write_wav(f'crash_light_{i}', crash_light(200 + i, sec)))
    for i, sec in enumerate((0.45, 0.52)): report(f'wall_hit_{i}', write_wav(f'wall_hit_{i}', wall_hit(300 + i, sec)))
    y = write_wav('scrape_loop', scrape_loop(400, 2.6), peak_db=-3.0); report('scrape_loop', y)
    d = np.abs(np.diff(y)); seam = abs(y[0] - y[-1])
    blk = SR // 20; rmsb = [np.sqrt(np.mean(y[i:i + blk] ** 2)) for i in range(0, len(y) - blk, blk)]
    print(f'scrape_loop seam: step across the loop point {seam:.4f} vs median step {np.median(d):.4f}, 99th pct {np.percentile(d, 99):.4f}; '
          f'50 ms block rms min/max {min(rmsb):.3f}/{max(rmsb):.3f} (first {rmsb[0]:.3f}, last {rmsb[-1]:.3f})')
