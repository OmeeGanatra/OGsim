"""Synthesises the OGSIM interface sounds (no samples, nothing to license) into ue/OgDrive/UI/audio.
    .venv/bin/python branding/make_sounds.py      then import them with ue/OgDrive/Scripts/import_ui.py
"""
import os, wave
import numpy as np

SR = 44100
OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'ue', 'OgDrive', 'UI', 'audio')
rng = np.random.default_rng(7)


def t(sec): return np.arange(int(SR * sec)) / SR


def bell(freq, sec, decay=7.0, bright=0.35):
    """A struck, slightly glassy tone: fundamental plus two detuned partials, exponential decay."""
    x = t(sec)
    y = np.sin(2 * np.pi * freq * x) + bright * np.sin(2 * np.pi * freq * 2.01 * x) + bright * 0.5 * np.sin(2 * np.pi * freq * 3.02 * x)
    return y * np.exp(-decay * x) * np.minimum(1, x / 0.004)


def place(parts, sec):
    out = np.zeros(int(SR * sec))
    for at, y in parts:
        i = int(at * SR); n = min(len(y), len(out) - i); out[i:i + n] += y[:n]
    return out


def band_noise(sec, lo, hi):
    """White noise limited to a frequency band that may sweep over the sound (lo, hi are (start, end) in Hz)."""
    n = int(SR * sec); out = np.zeros(n); blk = 2048; hop = blk // 2; win = np.hanning(blk)
    src = rng.standard_normal(n + blk)
    f = np.fft.rfftfreq(blk, 1 / SR)
    for i in range(0, n, hop):
        k = i / n; a = lo[0] + (lo[1] - lo[0]) * k; b = hi[0] + (hi[1] - hi[0]) * k
        spec = np.fft.rfft(src[i:i + blk] * win) * np.exp(-0.5 * ((np.log(f + 1) - np.log((a * b) ** 0.5)) / (np.log(b / a) / 2)) ** 2)
        seg = np.fft.irfft(spec) * win; m = min(blk, n - i); out[i:i + m] += seg[:m]
    return out


def save(name, y, gain=0.8):
    y = y / max(1e-9, np.abs(y).max()) * gain
    fade = int(SR * 0.004); y[-fade:] *= np.linspace(1, 0, fade)
    os.makedirs(OUT, exist_ok=True)
    with wave.open(os.path.join(OUT, name + '.wav'), 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((y * 32767).astype('<i2').tobytes())
    print('wrote', name, f'{len(y) / SR:.2f}s')


save('ui_move', bell(990, 0.09, 40, 0.15), 0.5)
save('ui_near', place([(0, bell(1320, 0.3, 14)), (0.045, bell(1980, 0.3, 12))], 0.36), 0.7)
save('ui_combo', place([(i * 0.07, bell(f, 0.5, 8)) for i, f in enumerate((523.25, 659.25, 783.99, 1046.5))], 0.75), 0.8)
save('ui_rank', place([(i * 0.09, bell(f, 1.3, 3.2, 0.45)) for i, f in enumerate((392.0, 523.25, 659.25, 783.99, 1046.5, 1318.5))] + [(0.45, bell(261.63, 1.2, 2.5, 0.2) * 0.7)], 1.7), 0.85)
x = t(0.7)
save('ui_start', band_noise(0.7, (300, 2500), (900, 9000)) * np.minimum(1, x / 0.5) ** 2 * np.minimum(1, (0.7 - x) / 0.08) * 0.8
     + np.sin(2 * np.pi * np.cumsum(220 + 660 * (x / 0.7) ** 2) / SR) * (x / 0.7) ** 2 * np.minimum(1, (0.7 - x) / 0.08) * 0.35, 0.7)
x = t(0.55)
save('whoosh', band_noise(0.55, (900, 180), (5000, 900)) * np.exp(-((x - 0.2) / 0.11) ** 2), 0.9)
