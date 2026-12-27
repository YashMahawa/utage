#!/usr/bin/env python3
"""Draws the Utage icon. Needs numpy and Pillow: python3 make.py
   Utage.icon   layers for macOS 26 and later; the system adds the glass, light and shadow
   png/         finished pictures for Linux
   utage.ico    the same for Windows, Utage.icns for macOS 15 and earlier"""
import json, shutil, struct
from pathlib import Path
import numpy as np
from PIL import Image

HERE = Path(__file__).parent
f = np.float32
ss = lambda a, b, v: (lambda t: t * t * (3 - 2 * t))(np.clip((v - a) / (b - a), 0, 1))
lin = lambda h: (np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)], f) / 255) ** 2.2
POOLS = ['FF4B2B', 'FFC53A', '14A3A0', '123B8C', 'FF7A3D']
# angle, tightness, colour of each streak of light across the grooves
LIGHT = [(-.95, 26, 'FFD9A0'), (-1.25, 60, 'FF6A3A'), (-.62, 60, '3FC7C0'), (2.19, 26, 'FFD9A0'), (1.89, 60, 'FF6A3A'), (2.52, 60, '3F8CE0')]

class Canvas:
    def __init__(self, n):
        y, x = np.mgrid[0:n, 0:n].astype(f)
        self.n, self.x, self.y = n, (x + .5) / n * 2 - 1, (y + .5) / n * 2 - 1
    def edge(self, d): return np.clip(.5 - d * self.n / 2, 0, 1)      # 1 inside, smooth over one pixel
    def flat(self, h): return np.broadcast_to(lin(h), self.x.shape + (3,)).copy()

def pools(px, py):
    q, r = px + .35 * np.sin(py * 2.3 + 1) + .12 * np.sin(py * 5.1), py + .35 * np.sin(px * 2 + 2.2)
    out, total = np.zeros(px.shape + (3,), f), np.zeros(px.shape, f)
    for (cx, cy), c in zip([(-.8, -.8), (.7, -.75), (-.65, .55), (.75, .7), (.05, -.05)], POOLS):
        w = np.exp(-((q - cx) ** 2 + (r - cy) ** 2) * 2.1); out += w[..., None] * lin(c); total += w
    return out / total[..., None]

def blur(a, s):
    p = int(3 * s); F = np.fft.rfft2(np.pad(a, p, mode='edge')); h, w = a.shape[0] + 2 * p, a.shape[1] + 2 * p
    g = np.exp(-2 * (np.pi * s) ** 2 * (np.fft.rfftfreq(w)[None] ** 2 + np.fft.fftfreq(h)[:, None] ** 2))
    return np.fft.irfft2(F * g, s=(h, w))[p:p + a.shape[0], p:p + a.shape[1]].astype(f)

def save(rgb, alpha, path, size, film=False):
    c = np.clip(rgb, 0, None)
    if film: c = c * (1 + c * .10) / (1 + c * .42) * 1.22
    a = np.clip(alpha, 0, 1)[..., None]
    im = np.concatenate([np.clip(c, 0, 1) ** (1 / 2.2) * a, a], -1)       # premultiplied, so edges stay clean
    k = im.shape[0] // size
    im = im.reshape(size, k, size, k, 4).mean((1, 3)) if im.shape[0] == size * k else np.asarray(
        [np.asarray(Image.fromarray(im[..., i].astype(f)).resize((size, size), Image.LANCZOS)) for i in range(4)]).transpose(1, 2, 0)
    rgb = im[..., :3] / np.maximum(im[..., 3:], 1e-4)
    Image.fromarray((np.clip(np.concatenate([rgb, im[..., 3:]], -1), 0, 1) * 255 + .5).astype(np.uint8), 'RGBA').save(path, optimize=True)

def vinyl(c, R, small=False):
    """Colour of the black disc, its grooves and the light across them."""
    r, th = np.hypot(c.x, c.y), np.arctan2(c.y, c.x)
    k = R / .70
    g = .5 + .5 * np.cos(r * 2 * np.pi / (.0165 * k)); band = ss(.265 * k, .275 * k, r) * (1 - ss(.672 * k, .68 * k, r))
    if small: g = np.ones_like(g)
    sheen = sum((np.clip(np.cos(th - a), 0, 1) ** w)[..., None] * lin(h) for a, w, h in LIGHT)
    out = c.flat('15161B') + sheen * (band * (.55 + .45 * g))[..., None] * (1.1 if small else .85)
    if not small:
        for q in (.385, .50, .60): out *= (1 - .7 * np.exp(-((r / k - q) / .004) ** 2))[..., None]
    return out

def finished(size):
    """The whole icon as one picture. Small sizes lose the grooves and gain a bigger record."""
    small = size <= 48
    c = Canvas(size * (16 if size <= 64 else 8 if size <= 128 else 4 if size <= 256 else 2))
    n, x, y = c.n, c.x, c.y
    R, box = (.76, .97) if small else (.70, .92); k = R / .70
    r = np.hypot(x, y); disc = c.edge(r - R)
    col = lin('F9E3C8') + (lin('F2A76B') - lin('F9E3C8')) * np.clip((y + x * .4) * .5 + .5, 0, 1)[..., None]
    if not small:
        sh = np.roll(blur(disc, .06 * n / 2), (int(.05 * n), int(.01 * n)), (0, 1)); col *= (1 - .55 * sh)[..., None]
    v = vinyl(c, R, small)
    if not small: v += (np.exp(-((r - R + .012) / .006) ** 2) * np.clip(-np.sin(np.arctan2(y, x) + .6), 0, 1) * .6)[..., None]
    L = (.31 if small else .262) * k
    for d, paint in ((r - L, pools(x * 2.6, y * 2.6) * 1.05), (r - (.075 if small else .045) * k, c.flat('F7F3EC')), (r - (0 if small else .02 * k), c.flat('15161B'))):
        m = c.edge(d)[..., None] if not (small and d.min() >= 0) else 0; v = v + (paint - v) * m
    col = col + (v - col) * disc[..., None]
    e = (np.abs(x / box) ** 5 + np.abs(y / box) ** 5) ** .2; shape = c.edge((e - 1) * box)
    col += (ss(.955, 1, e) * shape * np.clip(-y * .8 - x * .3, 0, 1) * .35)[..., None]
    return col, shape

def layers(out):
    """No highlights, shadows or outer shape here: macOS draws those itself."""
    c = Canvas(2048); r, th = np.hypot(c.x, c.y), np.arctan2(c.y, c.x); R = .76; k = R / .70
    cut = 1 - c.edge(r - .262 * k)                      # the label sits in a real opening
    disc = c.edge(r - R)
    save(vinyl(c, R), disc, out / 'disc.png', 1024, True)
    # Clear and tinted icons keep only brightness, where black vinyl would vanish, so this disc is
    # pale, brightest where the light crosses it. The shape stays solid: glass puts a rim around
    # every change of opacity, so shading must never be done with it.
    beam = sum(np.clip(np.cos(th - a), 0, 1) ** 9 for a in (-.95, 2.19))
    tone = .40 + .60 * beam
    for q in (.385, .50, .60): tone *= 1 - .45 * np.exp(-((r / k - q) / .006) ** 2)
    save(np.repeat((tone ** 2.2)[..., None], 3, -1), disc * cut, out / 'disc-light.png', 1024)
    ring = c.edge(r - .262 * k) * (1 - c.edge(r - .045 * k))
    save(pools(c.x * 2.4, c.y * 2.4) * 1.05, ring, out / 'label.png', 1024, True)
    save(c.flat('FFFFFF'), ring, out / 'label-light.png', 1024)

def bundle():
    d = HERE / 'Utage.icon'; shutil.rmtree(d, ignore_errors=True); (d / 'Assets').mkdir(parents=True)
    layers(d / 'Assets')
    layer = lambda name: {'name': name, 'image-name-specializations': [{'value': f'{name}.png'}, {'appearance': 'tinted', 'value': f'{name}-light.png'}], 'glass': True}
    glass = {'specular': True, 'shadow': {'kind': 'neutral', 'opacity': .5}, 'translucency': {'enabled': False, 'value': .5}}
    doc = {
        'fill-specializations': [{'value': {'automatic-gradient': 'srgb:0.96,0.74,0.53,1.0'}}, {'appearance': 'dark', 'value': {'automatic-gradient': 'srgb:0.42,0.19,0.11,1.0'}}],
        'groups': [{'name': 'Label', 'layers': [layer('label')], **glass}, {'name': 'Record', 'layers': [layer('disc')], **glass}],
        'supported-platforms': {'squares': ['macOS']}}
    (d / 'icon.json').write_text(json.dumps(doc, indent=2) + '\n')

if __name__ == '__main__':
    bundle()
    (HERE / 'png').mkdir(exist_ok=True)
    sizes = (16, 24, 32, 48, 64, 128, 256, 512, 1024)
    for s in sizes: save(*finished(s), HERE / 'png' / f'{s}.png', s, True)
    data = {s: (HERE / 'png' / f'{s}.png').read_bytes() for s in sizes}
    ico = [s for s in sizes if s <= 256]; at = 6 + 16 * len(ico); head = struct.pack('<3H', 0, 1, len(ico))
    for s in ico: head += struct.pack('<4B2H2I', s % 256, s % 256, 0, 0, 1, 32, len(data[s]), at); at += len(data[s])
    (HERE / 'utage.ico').write_bytes(head + b''.join(data[s] for s in ico))
    kinds = {'icp4': 16, 'icp5': 32, 'ic11': 32, 'ic12': 64, 'ic07': 128, 'ic13': 256, 'ic08': 256, 'ic14': 512, 'ic09': 512, 'ic10': 1024}
    body = b''.join(k.encode() + struct.pack('>I', len(data[s]) + 8) + data[s] for k, s in kinds.items())
    (HERE / 'Utage.icns').write_bytes(b'icns' + struct.pack('>I', len(body) + 8) + body)
