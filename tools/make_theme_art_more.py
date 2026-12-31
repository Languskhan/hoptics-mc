#!/usr/bin/env python3
"""The Amber CRT, Dracula and Waterfall pictures, drawn in code: 320 x 170, and 960 x 540 in tv/. No outside artwork.

usage: make_theme_art_more.py OUTDIR
Needs only Pillow (make_theme_art.py draws the other eight). MIT licence.
"""
import math, os, random, sys
from PIL import Image, ImageDraw, ImageFilter


def rgb(h):
    return (h >> 16, h >> 8 & 255, h & 255)


def ramp(stops, t):
    t = max(0.0, min(1.0, t))
    for (a, ca), (b, cb) in zip(stops, stops[1:]):
        if t <= b:
            k = (t - a) / (b - a)
            return tuple(round(x + (y - x) * k) for x, y in zip(rgb(ca), rgb(cb)))
    return rgb(stops[-1][1])


def waterfall(w, h):
    """A receiver's display: the band across the top, its history falling below, a few LoRa chirps slanting through."""
    HEAT = [(0, 0x02030F), (.25, 0x0A1A6E), (.45, 0x1464D8), (.6, 0x18C8D8), (.75, 0xF5E03C), (.9, 0xFF8A1E), (1, 0xFF3B2E)]
    r, cw, ch = random.Random(7), 160, 85
    top = 22
    g = [[.10 + .10 * r.random() for _ in range(cw)] for _ in range(ch)]
    for x, s, on in ((18, .42, .9), (47, .3, .6), (92, .5, .95), (131, .36, .75)):  # steady carriers, fading a little
        for y in range(ch):
            if r.random() < on:
                for dx, k in ((-1, .45), (0, 1), (1, .45)):
                    g[y][x + dx] += s * k * (.8 + .3 * r.random())
    for x0, y0, bw, n, up in ((56, 30, 26, 5, 1), (100, 50, 24, 4, 1), (24, 58, 18, 4, -1), (112, 26, 14, 3, 1)):
        for i in range(n * 6):
            x = x0 + (i % 6 + .5) / 6 * bw if up > 0 else x0 + bw - (i % 6 + .5) / 6 * bw
            for dx in range(-2, 4):
                if y0 + i < ch and 0 <= int(x) + dx < cw:
                    g[y0 + i][int(x) + dx] += .62 * (1 - abs(dx - .5) / 4)
    im = Image.new("RGB", (cw, ch))
    im.putdata([ramp(HEAT, v) for row in g for v in row])
    im = im.resize((w, h), Image.NEAREST)
    d, k = ImageDraw.Draw(im), h / 170
    y1 = round(top * 2 * k)
    d.rectangle((0, 0, w, y1), fill=rgb(0x030614))
    for i in range(1, 8):
        d.line((w * i // 8, 0, w * i // 8, y1), fill=rgb(0x101B4A), width=max(1, round(k * .6)))
    peak = [max(g[y][x] for y in range(top, ch)) * .5 + sum(g[y][x] for y in range(top, ch)) / (ch - top) * .7 for x in range(cw)]
    d.line([(x * w / (cw - 1), y1 - 4 * k - min(1, p) * 34 * k) for x, p in enumerate(peak)], fill=rgb(0xFFD23F), width=max(1, round(1.2 * k)))
    d.line((0, y1, w, y1), fill=rgb(0x2A3A8C), width=max(1, round(k)))
    return im


def dracula(w, h):
    """A castle on a crag in front of a huge moon."""
    S = 2
    W, H, k = w * S, h * S, h * S / 170
    im = Image.new("RGB", (W, H))
    d = ImageDraw.Draw(im)
    for y in range(H):
        d.line((0, y, W, y), fill=ramp([(0, 0x191A24), (.7, 0x3A2F55), (1, 0x5B3F78)], y / H))
    r = random.Random(3)
    for _ in range(60):
        x, y = r.random() * W, r.random() * H * .6
        d.ellipse((x, y, x + k * .7, y + k * .7), fill=rgb(0x9AA3CC))
    cx, cy, R = W * .68, 66 * k, 46 * k
    halo = Image.new("L", (W, H))
    ImageDraw.Draw(halo).ellipse((cx - R * 1.3, cy - R * 1.3, cx + R * 1.3, cy + R * 1.3), fill=110)
    im.paste(Image.new("RGB", (W, H), rgb(0xBD93F9)), mask=halo.filter(ImageFilter.GaussianBlur(14 * k)))
    d = ImageDraw.Draw(im)
    d.ellipse((cx - R, cy - R, cx + R, cy + R), fill=rgb(0xF1E6D8))
    for x, y, c in ((-18, -12, 9), (12, -22, 6), (20, 8, 11), (-8, 16, 7), (-28, 10, 4)):
        d.ellipse((cx + (x - c) * k, cy + (y - c) * k, cx + (x + c) * k, cy + (y + c) * k), fill=rgb(0xDCCFC6))
    ink = rgb(0x14151D)
    P = lambda pts: d.polygon([(cx + x * k, y * k) for x, y in pts], fill=ink)
    P([(-90, 171), (-52, 132), (-34, 126), (-26, 108), (26, 106), (38, 128), (62, 138), (120, 171)])  # the crag
    for x, t, ww in ((-20, 78, 9), (-6, 60, 12), (10, 72, 10), (21, 88, 8)):  # towers and their roofs
        P([(x - ww / 2, 110), (x - ww / 2, t), (x + ww / 2, t), (x + ww / 2, 110)])
        P([(x - ww / 2 - 2, t), (x, t - 17), (x + ww / 2 + 2, t)])
    P([(-24, 112), (-24, 94), (25, 94), (25, 112)])
    for x, y in ((-20, 86), (-6, 70), (-6, 82), (10, 82), (21, 97)):
        d.rectangle((cx + (x - 1) * k, y * k, cx + (x + 1) * k, (y + 4) * k), fill=rgb(0xFFB86C))
    for bx, by, s in ((-62, 40, 7), (-80, 58, 5), (-44, 26, 5), (52, 34, 6)):  # bats
        P([(bx - 2 * s, by - s * .5), (bx - s, by - s * .7), (bx - .25 * s, by), (bx, by - .5 * s), (bx + .25 * s, by), (bx + s, by - s * .7),
           (bx + 2 * s, by - s * .5), (bx + s, by + .1 * s), (bx + .4 * s, by + .2 * s), (bx, by + .7 * s), (bx - .4 * s, by + .2 * s), (bx - s, by + .1 * s)])
    d.polygon([(0, H)] + [(x * W / 24, H - (10 + 7 * math.sin(x * .9) + 4 * math.sin(x * 2.3)) * k) for x in range(25)] + [(W, H)], fill=ink)
    return im.resize((w, h), Image.LANCZOS)


def amber(w, h):
    """A radar scope on an amber tube, with the tube's scan lines."""
    S = 2
    W, H, k = w * S, h * S, h * S / 170
    im = Image.new("RGB", (W, H), rgb(0x050400))
    d = ImageDraw.Draw(im)
    cx, cy = W * .66, 92 * k
    for a in range(70):  # the sweep and its glow behind it
        d.pieslice((cx - 78 * k, cy - 78 * k, cx + 78 * k, cy + 78 * k), -120 + a, -118.5 + a, fill=ramp([(0, 0x080600), (1, 0x5A3E00)], a / 69))
    lw = max(1, round(k * .8))
    for q in (26, 52, 78):
        d.ellipse((cx - q * k, cy - q * k, cx + q * k, cy + q * k), outline=rgb(0x7A5600), width=lw)
    d.line((cx - 84 * k, cy, cx + 84 * k, cy), fill=rgb(0x4A3400), width=lw), d.line((cx, cy - 84 * k, cx, cy + 84 * k), fill=rgb(0x4A3400), width=lw)
    a = math.radians(-50)
    d.line((cx, cy, cx + 78 * k * math.cos(a), cy + 78 * k * math.sin(a)), fill=rgb(0xFFB000), width=round(1.6 * k))
    for x, y, q in ((30, -38, 3), (-22, -44, 2.4), (52, 18, 2.4), (-46, 22, 3), (12, 50, 2), (-60, -12, 2)):
        d.ellipse((cx + (x - q) * k, cy + (y - q) * k, cx + (x + q) * k, cy + (y + q) * k), fill=rgb(0xFFC24A))
    pts = [(x * W / 160, 150 * k - 9 * k * math.exp(-((x - 32) / 9) ** 2) * math.sin(x * 1.1)) for x in range(0, 61)]
    d.line(pts, fill=rgb(0xC08A20), width=round(1.3 * k))
    glow = im.filter(ImageFilter.GaussianBlur(2.2 * k))
    im = Image.blend(im, Image.eval(glow, lambda v: min(255, int(v * 1.6))), .35).resize((w, h), Image.LANCZOS)
    n = max(1, h // 170)
    px = im.load()
    for y in range(0, h):
        if y // n % 3 == 2:
            for x in range(w):
                px[x, y] = tuple(v * 62 // 100 for v in px[x, y])
    return im


if __name__ == "__main__":
    os.makedirs(sys.argv[1] + "/tv", exist_ok=True)
    for f in (amber, dracula, waterfall):
        for sub, size, colours in (("", (320, 170), 64), ("tv/", (960, 540), 96)):
            f(*size).quantize(colours, method=Image.MEDIANCUT, dither=Image.NONE).save(f"{sys.argv[1]}/{sub}{f.__name__}.png", optimize=True, bits=8)
