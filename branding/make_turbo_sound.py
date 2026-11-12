"""Turbo whistle loop for every forced-induction car: ue/OgDrive/UI/audio/turbo_loop.wav.

A turbo is heard as a thin whistle (compressor blade-pass tones) riding on a little intake air noise. The game pitches
this loop with the turbo's shaft speed and sets its level, so the loop itself must be perfectly steady and seamless:
it is built as a spectrum with random phases and transformed back, which makes it periodic by construction.
"""
import numpy as np, wave, os
SR, N = 48000, 48000 * 2
rng = np.random.default_rng(7)
f = np.fft.rfftfreq(N, 1 / SR)
t = np.arange(N) / SR
vib = 1 + 0.0025 * np.sin(2 * np.pi * 5.5 * t)                      # 11 whole cycles in the loop
x = np.zeros(N)
for centre, gain in ((4300, 1.0), (6450, 0.42), (8600, 0.22), (12900, 0.08)):   # blade-pass whistle and partials: whole cycles, so it loops
    x += gain * np.sin(2 * np.pi * centre * t + centre * 0.0025 / 5.5 * -np.cos(2 * np.pi * 5.5 * t) + rng.random() * 6.283)
air = (f > 500) * (f < 7000) * (f / 2500) ** 0.5 * np.exp(-f / 3800)   # soft intake rush, periodic by construction
n = np.fft.irfft(air * np.exp(2j * np.pi * rng.random(len(f))), N)
x = x / np.sqrt((x ** 2).mean()) + 0.5 * n / np.sqrt((n ** 2).mean())
x *= 0.1 / np.sqrt((x ** 2).mean())
x = np.clip(x, -0.95, 0.95)
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'ue', 'OgDrive', 'UI', 'audio', 'turbo_loop.wav')
w = wave.open(out, 'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((x * 32767).astype('<i2').tobytes()); w.close()
blk = SR // 20; r = [np.sqrt((x[i:i + blk] ** 2).mean()) for i in range(0, N - blk, blk)]
print('turbo_loop.wav %.1fs rms %.3f peak %.2f, level min/max %.3f/%.3f, seam step %.4f vs p99 step %.4f' % (N / SR, np.sqrt((x**2).mean()), abs(x).max(), min(r), max(r), abs(x[0] - x[-1]), np.percentile(abs(np.diff(x)), 99)))
