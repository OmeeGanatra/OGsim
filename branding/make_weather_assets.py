"""Weather source files: a tiling cloud-noise texture (ue/OgDrive/UI/weather/T_CloudNoise.png) and the weather sounds
(ue/OgDrive/UI/audio: rain_loop, rain_heavy_loop, wind_loop, thunder_0..3). All synthesised here; nothing recorded.

Loops are built as a shaped spectrum with random phases and transformed back, so they are periodic by construction
(no seam) and steady in level. Thunder is a sharp crack followed by overlapping low-passed noise bursts that decay
and arrive later and duller the longer they travelled.
"""
import numpy as np, wave, os, struct, zlib
HERE = os.path.dirname(os.path.abspath(__file__))
AUD = os.path.join(HERE, '..', 'ue', 'OgDrive', 'UI', 'audio')
TEX = os.path.join(HERE, '..', 'ue', 'OgDrive', 'UI', 'weather')
SR = 48000
rng = np.random.default_rng(2026)


def save(name, x, peak=0.89):
    x = x / np.abs(x).max() * peak
    w = wave.open(os.path.join(AUD, name + '.wav'), 'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
    w.writeframes((x * 32767).astype('<i2').tobytes()); w.close()
    blk = SR // 10; r = [np.sqrt((x[i:i + blk] ** 2).mean()) for i in range(0, len(x) - blk, blk)]
    print('%-18s %.2fs rms %.3f level min/max %.3f/%.3f seam %.4f (p99 step %.4f)' % (name, len(x) / SR, np.sqrt((x ** 2).mean()), min(r), max(r), abs(x[0] - x[-1]), np.percentile(np.abs(np.diff(x)), 99)))


def loop(seconds, shape):
    n = int(SR * seconds); f = np.fft.rfftfreq(n, 1 / SR)
    return np.fft.irfft(shape(f) * np.exp(2j * np.pi * rng.random(len(f))), n)


def band(f, lo, hi, slope=1.0):
    return (f / lo) ** 2 / (1 + (f / lo) ** 2) / (1 + (f / hi) ** (2 * slope))


# Light rain: the hiss of drops on tarmac and bodywork, mostly 1.5-9 kHz, a little body below.
save('rain_loop', loop(4.0, lambda f: band(f, 1500, 9000, 1.5) + 0.12 * band(f, 200, 900)), 0.5)
# Heavy rain: denser and wider, with the roar of water on the road.
save('rain_heavy_loop', loop(4.0, lambda f: band(f, 700, 11000, 1.2) + 0.45 * band(f, 90, 600)), 0.7)
# Wind: low moaning air; the slow swell comes from the narrow low band itself.
save('wind_loop', loop(6.0, lambda f: band(f, 60, 420, 1.6) + 0.25 * np.exp(-0.5 * ((f - 640) / 90.0) ** 2)), 0.6)


def lowpass(x, cutoff):
    f = np.fft.rfftfreq(len(x), 1 / SR)
    return np.fft.irfft(np.fft.rfft(x) / (1 + (f / cutoff) ** 4), len(x))


def thunder(seconds, near, seed):
    r = np.random.default_rng(seed); n = int(SR * seconds); t = np.arange(n) / SR
    x = np.zeros(n)
    # the crack (only when close): a few ms of bright noise
    if near > 0.3:
        c = r.standard_normal(n) * np.exp(-t * 28) * (t < 0.4)
        x += near * 1.4 * lowpass(c, 2500 + 4000 * near)
    # the roll: bursts from along the channel and from echoes, each later one quieter and duller
    for k in range(int(9 + 8 * r.random())):
        t0 = (0.02 + r.random() ** 1.6 * (seconds * 0.7)) if k else 0.0
        dur = 0.5 + 1.6 * r.random()
        env = np.where(t >= t0, np.exp(-(t - t0) / dur) * (1 - np.exp(-(t - t0) * 40)), 0)
        x += lowpass(r.standard_normal(n) * env, 320 / (1 + 2.2 * t0)) * (1.0 / (1 + 0.9 * t0)) * 3.0
    x += lowpass(r.standard_normal(n), 55) * np.exp(-t / (seconds * 0.35)) * 6.0      # sub rumble
    fade = np.minimum(1, (seconds - t) / 0.8)
    return x * fade


for i, (sec, near) in enumerate(((5.5, 1.0), (7.0, 0.55), (6.0, 0.8), (8.0, 0.2))):
    save('thunder_%d' % i, thunder(sec, near, 40 + i), 0.92)

# Cloud noise: tiling fractal noise (spectral synthesis, 1/f^1.7), two independent fields in R and G, a finer one in B.
N = 512
fx = np.fft.fftfreq(N)[:, None] * N; fy = np.fft.fftfreq(N)[None, :] * N
k = np.sqrt(fx ** 2 + fy ** 2); k[0, 0] = 1
def field(power, lo=1.0):
    spec = (k >= lo) / k ** power * np.exp(2j * np.pi * rng.random((N, N)))
    a = np.real(np.fft.ifft2(spec)); a = (a - a.min()) / (a.max() - a.min())
    return a
img = np.stack([field(1.7), field(1.7), field(1.2, 6.0), np.ones((N, N))], -1)
raw = b''.join(b'\x00' + (img[y] * 255).astype(np.uint8).tobytes() for y in range(N))
chunk = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
open(os.path.join(TEX, 'T_CloudNoise.png'), 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', N, N, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))
print('T_CloudNoise.png', N)
