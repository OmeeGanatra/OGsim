"""Builds every OGSIM brand asset from the two fonts in branding/fonts (both SIL Open Font License):
the neon wordmark, app icon, store art, the Unreal splash, and the textures the in-game HUD draws with.

    python3 -m venv .venv && .venv/bin/pip install pillow numpy
    .venv/bin/python branding/make_brand.py

Outputs: branding/*.png, branding/store/*.png, ue/OgDrive/UI/* (loaded by OgHUD at run time), ue/OgDrive/Content/Splash.
"""
import json, os
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
LOGO_FONT = f'{HERE}/fonts/Monoton-Regular.ttf'
UI_FONT = f'{HERE}/fonts/Rajdhani-Bold.ttf'
UI = f'{ROOT}/ue/OgDrive/UI'
PINK, CYAN = np.array([1.0, 0.16, 0.62]), np.array([0.1, 0.85, 1.0])
NIGHT = np.array([0.016, 0.018, 0.035])


def text_mask(text, font, size, w, h, track=0, shear=0.0):
    """White-on-black mask of the text, centred, plus each letter's horizontal extent as fractions of the width."""
    f = ImageFont.truetype(font, size)
    m = Image.new('L', (w, h), 0); d = ImageDraw.Draw(m)
    widths = [d.textlength(c, font=f) + track for c in text]
    x = (w - (sum(widths) - track)) / 2
    bb = d.textbbox((0, 0), text, font=f); y = (h - (bb[3] - bb[1])) / 2 - bb[1]
    spans = []
    for c, cw in zip(text, widths):
        d.text((x, y), c, font=f, fill=255)
        spans.append([x / w, (x + cw - track) / w]); x += cw
    if shear: m = m.transform((w, h), Image.AFFINE, (1, shear, -shear * h / 2, 0, 1, 0), Image.BICUBIC)
    return m, spans


def neon(mask, size, lo=0.25, hi=0.75, c1=PINK, c2=CYAN):
    """Light emitted by a neon tube shaped like the mask: float RGB (additive), pink on the left blending to cyan."""
    w, h = mask.size
    a = np.asarray(mask, np.float32)[..., None] / 255
    t = np.clip((np.linspace(0, 1, w)[None, :, None] - lo) / max(hi - lo, 1e-3), 0, 1); t = t * t * (3 - 2 * t)
    col = c1 * (1 - t) + c2 * t
    blur = lambda r: np.asarray(mask.filter(ImageFilter.GaussianBlur(size * r)), np.float32)[..., None] / 255
    glow = col * (blur(0.035) * 1.1 + blur(0.12) * 0.9 + blur(0.35) * 0.7)
    return glow * (1 - a * 0.85) + a * (0.8 + 0.45 * col)


def to_rgba(light):
    """Additive light -> straight-alpha image that looks the same over black and still glows over anything else."""
    a = np.clip(light.max(axis=2, keepdims=True), 0, 1)
    rgb = np.clip(light / np.maximum(a, 1e-4), 0, 1)
    return Image.fromarray((np.concatenate([rgb, a], 2) * 255).astype(np.uint8), 'RGBA')


def on_dark(light, grid=True):
    """The light over the night background, with a faint perspective road grid running to the horizon."""
    h, w, _ = light.shape
    bg = np.ones((h, w, 3), np.float32) * NIGHT
    yy = np.linspace(0, 1, h)[:, None, None]
    bg += np.array([0.10, 0.02, 0.09]) * np.clip(1 - abs(yy - 0.62) * 3.2, 0, 1) ** 2 * 0.55          # horizon glow
    if grid:
        g = Image.new('L', (w, h), 0); d = ImageDraw.Draw(g); hz = int(h * 0.62)
        for i in range(-14, 15): d.line([(w / 2 + i * w * 0.012, hz), (w / 2 + i * w * 0.16, h)], fill=120, width=max(1, h // 540))
        for k in range(1, 12):
            y = hz + (h - hz) * (k / 11) ** 2.2; d.line([(0, y), (w, y)], fill=120, width=max(1, h // 540))
        ga = np.asarray(g.filter(ImageFilter.GaussianBlur(h / 900)), np.float32)[..., None] / 255
        bg += ga * np.array([0.5, 0.1, 0.45]) * np.clip((yy - 0.62) / 0.38, 0, 1) * 0.5
    return Image.fromarray((np.clip(bg + light, 0, 1) * 255).astype(np.uint8), 'RGB')


def wordmark(w, h, size, tag=None):
    m, spans = text_mask('OGSIM', LOGO_FONT, size, w, h, track=size * 0.03, shear=-0.12)
    light = neon(m, size)
    if tag:
        tm, _ = text_mask(tag, UI_FONT, int(size * 0.2), w, h, track=size * 0.085)
        tm = Image.fromarray(np.roll(np.asarray(tm), int(size * 0.78), axis=0))
        light = light + neon(tm, size * 0.2, c1=np.array([0.9, 0.9, 1.0]), c2=np.array([0.9, 0.9, 1.0])) * 0.55
    return light, spans


def save(img, path):
    os.makedirs(os.path.dirname(path), exist_ok=True); img.save(path); print('wrote', os.path.relpath(path, ROOT), img.size)


def brand():
    light, _ = wordmark(3000, 1000, 520)
    save(to_rgba(light), f'{HERE}/ogsim_logo.png')
    light, _ = wordmark(3840, 2160, 620, tag='DRIVE THE GAP')
    save(on_dark(light), f'{HERE}/ogsim_keyart_4k.png')
    for name, (w, h, k) in {'steam_header_920x430': (920, 430, 0.36), 'steam_capsule_616x353': (616, 353, 0.36), 'steam_library_600x900': (600, 900, 0.19),
                            'epic_landscape_2560x1440': (2560, 1440, 0.27), 'epic_portrait_1200x1600': (1200, 1600, 0.19)}.items():
        light, _ = wordmark(w * 2, h * 2, int(h * 2 * k), tag='DRIVE THE GAP')
        save(on_dark(light).resize((w, h), Image.LANCZOS), f'{HERE}/store/{name}.png')

    # App icon: OG in neon on a rounded night tile, a road stripe under it.
    n = 2048
    m, _ = text_mask('OG', LOGO_FONT, 820, n, n, track=20, shear=-0.12)
    m = Image.fromarray(np.roll(np.asarray(m), -90, axis=0))
    d = ImageDraw.Draw(m)
    for i in range(5): d.rounded_rectangle([470 + i * 235, 1480, 470 + i * 235 + 150, 1512], 16, fill=255)
    tile = np.asarray(on_dark(neon(m, 820, 0.3, 0.7), grid=False), np.float32) / 255
    r = Image.new('L', (n, n), 0); ImageDraw.Draw(r).rounded_rectangle([96, 96, n - 96, n - 96], 400, fill=255)
    icon = Image.fromarray((np.concatenate([tile, np.asarray(r, np.float32)[..., None] / 255], 2) * 255).astype(np.uint8), 'RGBA').resize((1024, 1024), Image.LANCZOS)
    save(icon, f'{HERE}/ogsim_icon.png')

    # Unreal start-up splash (shown while the engine itself loads, before the in-game loader takes over).
    light, _ = wordmark(1200, 600, 200, tag='LOADING')
    sp = on_dark(light)
    for nme in ('Splash', 'EdSplash'): save(sp, f'{ROOT}/ue/OgDrive/Content/Splash/{nme}.bmp')


def hud():
    # The in-game loader draws the wordmark letter by letter, so it needs each letter's span.
    light, spans = wordmark(2048, 640, 330)
    save(to_rgba(light), f'{UI}/logo.png')
    json.dump({'letters': spans}, open(f'{UI}/logo.json', 'w'))

    def aa(w, h, draw, ss=4):
        im = Image.new('L', (w * ss, h * ss), 0); draw(ImageDraw.Draw(im), w * ss, h * ss)
        a = np.asarray(im.resize((w, h), Image.LANCZOS), np.float32) / 255
        return Image.fromarray((np.dstack([np.ones((h, w, 3)), a]) * 255).astype(np.uint8), 'RGBA')

    def radial(n, fn):
        y, x = np.mgrid[0:n, 0:n]; r = np.hypot((x + 0.5) / n * 2 - 1, (y + 0.5) / n * 2 - 1)
        a = np.clip(fn(r), 0, 1)   # drawn additively in game, so the colour itself carries the falloff
        return Image.fromarray((np.dstack([a, a, a, a]) * 255).astype(np.uint8), 'RGBA')

    save(aa(32, 128, lambda d, w, h: d.rounded_rectangle([w * .12, h * .03, w * .88, h * .97], w * .38, fill=255)), f'{UI}/bar.png')
    save(aa(128, 128, lambda d, w, h: d.ellipse([w * .04, h * .04, w * .96, h * .96], fill=255)), f'{UI}/dot.png')
    save(aa(1024, 1024, lambda d, w, h: d.ellipse([w * .01, h * .01, w * .99, h * .99], outline=255, width=int(w * .008))), f'{UI}/ring.png')
    save(aa(64, 512, lambda d, w, h: d.polygon([(w * .5, h * .01), (w * .64, h * .14), (w * .78, h * .97), (w * .22, h * .97), (w * .36, h * .14)], fill=255)), f'{UI}/needle.png')
    save(radial(256, lambda r: np.clip(1 - r, 0, 1) ** 2.2), f'{UI}/glow.png')
    save(radial(512, lambda r: np.clip((r - 0.62) / 0.75, 0, 1) ** 1.7), f'{UI}/edge.png')
    save(aa(256, 64, lambda d, w, h: d.rounded_rectangle([w * .01, h * .04, w * .99, h * .96], h * .3, fill=255)), f'{UI}/pill.png')


if __name__ == '__main__':
    brand(); hud()
