#!/usr/bin/env python3
"""The Cardputer Zero's theme backgrounds, drawn from scratch in code (320 x 170), and the TV's (960 x 540): no outside artwork.

usage: make_theme_art.py OUTDIR   -> OUTDIR/{8bit,containment,terminal,rainbow,waifu,fieldops,bunker,bluffman}.png and OUTDIR/tv/ the same
Needs cairocffi and Pillow. MIT licence.
"""
import math, os, random, sys
import cairocffi as C
from PIL import Image

W, H, S = 320, 170, 4
TV = False  # the TV's size, 960 x 540, instead: the same pictures, cut to 16:9


def rgb(h, a=1.0):
    return ((h >> 16) / 255, (h >> 8 & 255) / 255, (h & 255) / 255, a)


class Pen:
    def __init__(s, bg):
        s.sf = C.ImageSurface(C.FORMAT_RGB24, W * S, H * S)
        s.c = C.Context(s.sf)
        s.c.scale(S, S)
        s.c.set_line_cap(C.LINE_CAP_ROUND), s.c.set_line_join(C.LINE_JOIN_ROUND)
        s.c.set_source_rgba(*rgb(bg)), s.c.paint()

    def fill(s, col, a=1.0, line=None, lw=1.0):
        s.c.set_source_rgba(*rgb(col, a))
        s.c.fill_preserve() if line is not None else s.c.fill()
        if line is not None:
            s.stroke(line, lw)

    def stroke(s, col, lw=1.0, a=1.0):
        s.c.set_source_rgba(*rgb(col, a)), s.c.set_line_width(lw), s.c.stroke()

    def grad(s, x0, y0, x1, y1, stops):
        g = C.LinearGradient(x0, y0, x1, y1)
        for o, h in stops:
            g.add_color_stop_rgba(o, *rgb(h))
        s.c.set_source(g)

    def poly(s, p):
        s.c.move_to(*p[0])
        for q in p[1:]:
            s.c.line_to(*q)
        s.c.close_path()

    def curve(s, start, *seg):
        s.c.move_to(*start)
        for q in seg:
            s.c.curve_to(*q) if len(q) == 6 else s.c.line_to(*q)

    def oval(s, x, y, rx, ry, rot=0):
        s.c.save(), s.c.translate(x, y), s.c.rotate(rot), s.c.scale(rx, ry)
        s.c.new_sub_path(), s.c.arc(0, 0, 1, 0, 2 * math.pi), s.c.restore()

    def image(s):
        s.sf.flush()
        im = Image.frombuffer("RGB", (W * S, H * S), bytes(s.sf.get_data()), "raw", "BGRX", s.sf.get_stride(), 1)
        if TV:
            cut = (W - H * 16 / 9) / 2 * S
            return im.resize((960, 540), Image.LANCZOS, box=(cut, 0, W * S - cut, H * S))
        return im.resize((W, H), Image.LANCZOS)


def eight_bit():
    """Four shades of pea green: hills, a moon, a radio mast, all on a 4-pixel grid."""
    shades = [(0xB4, 0xC4, 0x68), (0x8E, 0xA2, 0x4C), (0x55, 0x6E, 0x38), (0x22, 0x36, 0x1C)]
    w, h = W // 4, 45 if TV else H // 4 + 1
    im = Image.new("RGB", (w, h), shades[0])
    p = im.load()
    rnd = random.Random(8)
    for y in range(h):
        for x in range(w):
            far, near = 27 + 5 * math.sin(x / 9), 34 + 3 * math.sin(x / 6 + 2)
            if (x - 66) ** 2 + (y - 8) ** 2 < 26:
                p[x, y] = shades[1]
            if y > far:
                p[x, y] = shades[1] if (x + y) % 2 else shades[2]
            if y > near:
                p[x, y] = shades[2]
            if y > 39 + (x // 5) % 2:
                p[x, y] = shades[3]
    for _ in range(9):
        p[rnd.randrange(w), rnd.randrange(14)] = shades[1]
    for y in range(14, 35):  # the mast
        half = (y - 14) // 5
        for x in (12 - half, 12 + half, 12 if y % 3 == 0 else 12 - half):
            p[x, y] = shades[3]
        if y % 5 == 0:
            for x in range(12 - half, 13 + half):
                p[x, y] = shades[3]
    for r in (4, 7):
        for a in range(-40, 41, 4):
            for side in (0, 180):
                t = math.radians(a + side)
                p[int(round(12 + r * math.cos(t))), max(0, int(round(13 + r * math.sin(t))))] = shades[2]
    k, bw, bh = (12, 960, 540) if TV else (4, W, H)
    big = im.resize((w * k, h * k), Image.NEAREST).crop((0, 0, bw, bh))
    q = big.load()
    for y in range(k - 1, bh, k):  # the grid between an old screen's dots
        for x in range(bw):
            q[x, y] = tuple(v * 94 // 100 for v in q[x, y])
    for x in range(k - 1, bw, k):
        for y in range(bh):
            q[x, y] = tuple(v * 94 // 100 for v in q[x, y])
    return big


def containment():
    """A sealed lab: a blast door, a warning stripe, a red beacon."""
    p = Pen(0x0B0C0E)
    p.grad(0, 0, 0, H, [(0, 0x1B1D21), (1, 0x08090A)]), p.c.paint()
    for x in range(-10, W, 54):  # wall panels
        p.c.rectangle(x + 1, 18, 52, 118), p.fill(0x15171B, 1, 0x24272D, .8)
        for y in (24, 130):
            for d in (6, 48):
                p.oval(x + d, y, 1, 1), p.fill(0x34383F)
    p.poly([(98, 14), (222, 14), (236, 28), (236, 128), (222, 142), (98, 142), (84, 128), (84, 28)]), p.fill(0x1D2025, 1, 0x3A3E46, 2)  # the door
    p.poly([(103, 22), (158, 22), (158, 134), (103, 134), (93, 124), (93, 32)]), p.fill(0x111317, 1, 0x2B2F36, 1)
    p.poly([(217, 22), (162, 22), (162, 134), (217, 134), (227, 124), (227, 32)]), p.fill(0x111317, 1, 0x2B2F36, 1)
    for x, d in ((40, 1), (280, -1)):  # beacons
        g = C.RadialGradient(x, 30, 1, x, 30, 62)
        g.add_color_stop_rgba(0, 1, .12, .14, .75), g.add_color_stop_rgba(1, 1, 0, .05, 0)
        p.c.set_source(g), p.c.paint()
        p.c.rectangle(x - 8, 32, 16, 5), p.fill(0x3A3E46)
        p.c.new_sub_path(), p.c.arc(x, 32, 6, math.pi, 0), p.c.close_path(), p.fill(0xFF3340)
        p.oval(x - 2, 29, 1.6, 2), p.fill(0xFFC0C4)
    y0 = 160 if TV else 146  # the stripe: on the TV at the very bottom, clear of the words there
    p.c.save(), p.c.rectangle(0, y0, W, 13), p.c.clip()
    p.c.rectangle(0, y0, W, 13), p.fill(0xE9EAEC)
    for x in range(-20, W + 20, 22):
        p.poly([(x, y0 + 14), (x + 11, y0 + 14), (x + 25, y0 - 1), (x + 14, y0 - 1)]), p.fill(0xC4121F)
    p.c.restore()
    if not TV:
        p.c.rectangle(0, 159, W, 11), p.fill(0x050506)
    return p.image()


def terminal():
    """Columns of falling hex, brightest at the head, faint in the middle where the words go."""
    from PIL import ImageDraw, ImageFont
    k3, H = (3, 180) if TV else (1, globals()["H"])
    im = Image.new("RGB", (W * k3, H * k3), (1, 5, 3))
    d, f, rnd = ImageDraw.Draw(im), ImageFont.truetype("DejaVuSansMono.ttf", 9 * k3), random.Random(1337)
    for x in range(2, W, 9):
        head, n = rnd.randrange(20, H + 60), rnd.randrange(6, 17)
        mid = min(1.0, abs(x - W / 2) / 110) ** 1.4
        for k in range(n):
            y, v = head - 10 * k, (1 - k / n) * (.22 + .78 * mid)
            d.text((x * k3, y * k3), rnd.choice("0123456789ABCDEF<>/$#{}"), font=f,
                   fill=(int(190 * v), int(255 * v), int(210 * v)) if k == 0 else (int(10 * v), int(215 * v), int(85 * v)))
    q = im.load()
    for y in range(0, H * k3, 3):
        for x in range(W * k3):
            q[x, y] = tuple(v * 7 // 10 for v in q[x, y])
    return im


def rainbow():
    """A bright sky, a wide rainbow, clouds and stars."""
    p = Pen(0xFFFFFF)
    p.grad(0, 0, 0, H, [(0, 0x9BE0FF), (.6, 0xE6F8FF), (1, 0xFFF3FA)]), p.c.paint()
    for i, col in enumerate((0xFF4D5E, 0xFF9838, 0xFFDC3C, 0x4CD572, 0x37B8FF, 0x6B77FF, 0xC065F5)):
        p.c.new_sub_path(), p.c.arc(160, 172, 160 - i * 9 - 4.5, math.pi, 2 * math.pi), p.stroke(col, 9.4)
    for x, y, k in ((22, 158, 1.25), (298, 158, 1.25), (70, 30, .55), (262, 24, .5)):
        for dx, dy, r in ((-22, 4, 12), (-8, -5, 16), (10, -3, 15), (24, 5, 11), (0, 6, 14)):
            p.oval(x + dx * k, y + dy * k, r * k, r * k), p.fill(0xFFFFFF)
    rnd = random.Random(5)
    for x, y, r in ((30, 60, 5), (292, 70, 5), (150, 9, 4), (14, 20, 3), (306, 26, 3), (112, 14, 3), (206, 10, 3)):
        p.poly([(x + (r if i % 2 == 0 else r * .45) * math.sin(i * math.pi / 5), y - (r if i % 2 == 0 else r * .45) * math.cos(i * math.pi / 5)) for i in range(10)])
        p.fill(rnd.choice((0xFFC928, 0xFF7CC0, 0x8A7CFF)))
    return p.image()


def waifu():
    """Original: a grown woman in a plum kimono, long rose hair in the wind, a camellia over one ear."""
    p = Pen(0xF7D9EC)
    p.grad(0, 0, W, H, [(0, 0xFFE9F3), (.5, 0xF0DAFF), (1, 0xCBDCFF)]), p.c.paint()
    p.oval(262, 74, 66, 66), p.fill(0xFFFFFF, .5)
    ink, dark, mid, light = 0x5A2140, 0xC2487E, 0xEE7FA8, 0xFFC2D2
    skin, blush, shade = 0xFFEADF, 0xFF9DAF, 0xF7C4B8
    rnd = random.Random(21)

    def petal(x, y, t, k=1.0, a=.8):
        p.c.save(), p.c.translate(x, y), p.c.rotate(t), p.c.scale(k, k)
        p.curve((-4, 0), (-3, -3.4, 2, -3.4, 4, -1), (3, 0), (4, 1), (2, 3.4, -3, 3.4, -4, 0)), p.c.restore(), p.fill(0xFF8FBC, a)

    def hair(start, *seg, base=mid, line=1.0):
        p.curve(start, *seg), p.c.close_path()
        p.grad(0, 20, 0, 172, [(0, 0xF490B2), (.45, base), (1, 0xFFB79A)])
        p.c.fill_preserve(), p.stroke(ink, line)

    for _ in range(15):
        petal(rnd.randrange(4, 215), rnd.randrange(H), rnd.random() * 6, .7 + rnd.random() * .5, .55)
    # the hair behind, blown to the left in long locks
    hair((233, 52), (214, 84, 206, 112, 176, 134), (164, 142, 152, 142, 142, 137), (152, 152, 170, 154, 184, 148), (176, 160, 166, 166, 156, 170), (212, 170), (330, 170),
         (326, 140, 322, 104, 308, 60), (300, 14, 248, 10, 233, 52), base=dark, line=1.2)
    for a, b, c2, d in (((226, 80), (216, 108), (200, 134), (176, 146)), ((230, 98), (224, 126), (212, 146), (190, 164)), ((306, 88), (314, 116), (316, 140), (314, 168))):
        p.curve(a, (*b, *c2, *d)), p.stroke(mid, 2.6, .8)
    # neck and shoulders
    p.curve((261, 102), (262, 114, 258, 121, 249, 126), (270, 150), (296, 126), (286, 121, 281, 114, 282, 102)), p.c.close_path(), p.fill(skin, 1, ink, .9)
    p.poly([(262, 105), (281, 105), (280, 114), (270, 118), (262, 112)]), p.fill(shade, .9)
    # the kimono: plum, a white under-collar, a gold sash at the bottom edge
    p.curve((206, 170), (212, 142, 230, 131, 250, 124), (272, 154), (294, 124), (314, 130, 328, 140, 332, 170)), p.c.close_path()
    p.grad(206, 120, 330, 170, [(0, 0x7E3F9C), (1, 0x4C2B78)]), p.c.fill_preserve(), p.stroke(ink, 1.2)
    p.poly([(248, 124), (255, 121), (280, 158), (275, 170), (266, 170)]), p.fill(0xFFFFFF, 1, ink, .8)
    p.poly([(297, 124), (290, 121), (262, 162), (256, 170), (270, 170)]), p.fill(0xFFF1F7, 1, ink, .8)
    p.poly([(244, 126), (249, 123.5), (270, 160), (264, 170), (256, 170)]), p.fill(0xE0559E, 1, ink, .8)
    p.poly([(301, 126), (296, 123.5), (263, 166), (260, 170), (274, 170)]), p.fill(0xE0559E, 1, ink, .8)

    def flower(x, y, r, col, eye=0xFFD86B, line=None):
        for i in range(5):
            t = i * 2 * math.pi / 5 - .3
            p.oval(x + r * .62 * math.cos(t), y + r * .62 * math.sin(t), r * .56, r * .46, t), p.fill(col, 1, line, .7)
        p.oval(x, y, r * .28, r * .28), p.fill(eye)
    for x, y, r, col in ((226, 152, 7, 0xFFC2DC), (240, 164, 4.5, 0xFFFFFF), (311, 146, 7, 0xFFC2DC), (298, 162, 5, 0xFFFFFF), (322, 162, 4.5, 0xFFE08A)):
        flower(x, y, r, col)
    # face
    p.curve((243, 62), (242, 84, 249, 98, 262, 107), (268, 112, 275, 112, 281, 107), (294, 98, 300, 84, 299, 62), (296, 32, 246, 32, 243, 62)), p.fill(skin, 1, ink, 1)
    p.curve((244, 60), (252, 72, 290, 72, 298, 60), (296, 36, 246, 36, 244, 60)), p.fill(shade, .75)
    for x in (252.5, 289.5):
        g = C.RadialGradient(x, 91, 0, x, 91, 7)
        g.add_color_stop_rgba(0, *rgb(blush, .9)), g.add_color_stop_rgba(1, *rgb(blush, 0))
        p.c.set_source(g), p.oval(x, 91, 7, 4.2), p.c.fill()
    for x, s in ((257, -1), (285, 1)):  # eyes: white, a graded iris, lashes, three lights
        p.curve((x - 6.4, 80), (x - 5, 71.5, x + 5, 71.5, x + 6.4, 80), (x + 5, 89, x - 5, 89, x - 6.4, 80)), p.fill(0xFFFFFF)
        p.c.save(), p.curve((x - 6.4, 80), (x - 5, 71.5, x + 5, 71.5, x + 6.4, 80), (x + 5, 89.5, x - 5, 89.5, x - 6.4, 80)), p.c.clip()
        p.oval(x, 80.4, 4.7, 7.2), p.grad(x, 73, x, 88, [(0, 0x5B2A12), (.5, 0xD9791E), (1, 0xFFE07A)]), p.c.fill()
        p.oval(x, 79.6, 2, 3.2), p.fill(0x4A1D10), p.c.restore()
        p.oval(x - 1.8, 76.8, 1.9, 2.3), p.fill(0xFFFFFF)
        p.oval(x + 2, 83.4, 1.1, 1.3), p.fill(0xFFFFFF, .95)
        p.curve((x - 7.2, 80), (x - 6, 70.5, x + 5, 70, x + 7.2, 79.5)), p.stroke(ink, 2.1)
        ox = x + 6.8 * s
        for k in (0, 2.4):
            p.c.move_to(ox - k * .4 * s, 78.4 - k), p.c.line_to(ox + (3.2 - k * .3) * s, 76.6 - k * 1.2), p.stroke(ink, 1.2)
        p.curve((x - 3.6, 88.4), (x - 1.5, 89.4, x + 1.5, 89.4, x + 3.6, 88.4)), p.stroke(ink, .7, .7)
        p.curve((x - 5.6, 66.4 - s * .6), (x - 2, 64, x + 2, 64, x + 5.6, 66.4 + s * .6)), p.stroke(dark, 1.2)
    p.curve((270.6, 91.6), (271, 92.6, 271.6, 92.8, 272.2, 92.4)), p.stroke(0xC97B70, .9)
    p.curve((265, 98.6), (267.5, 101.6, 274.5, 101.6, 277, 98.6)), p.stroke(ink, 1.1)
    p.curve((267.6, 100), (269.5, 102.6, 272.5, 102.6, 274.4, 100)), p.c.close_path(), p.fill(0xE8607C, .9)
    # the fringe, swept across, and the locks beside the face
    hair((234, 74), (228, 28, 252, 12, 274, 13), (298, 14, 314, 36, 307, 76), (304, 66, 301, 58, 297, 50), (297, 60, 294, 68, 290, 73), (290, 62, 286, 52, 279, 44),
         (280, 56, 276, 66, 267, 74), (269, 63, 267, 54, 262, 47), (260, 60, 254, 68, 246, 74), (248, 65, 248, 58, 247, 52), (242, 60, 238, 66, 234, 74))
    hair((236, 66), (230, 90, 238, 108, 226, 138), (241, 124, 247, 100, 243, 70))
    hair((305, 66), (312, 90, 306, 112, 316, 140), (300, 126, 295, 100, 299, 70))
    for a, b, c2, d in (((243, 40), (250, 27), (262, 23), (272, 23)), ((280, 24), (291, 26), (299, 34), (302, 44))):
        p.curve(a, (*b, *c2, *d)), p.stroke(light, 4, .9)
    for a, d in (((262, 47), (258, 26)), ((279, 44), (274, 22)), ((247, 52), (246, 36)), ((297, 50), (292, 30))):
        p.curve(a, ((a[0] + d[0]) / 2 + 2, (a[1] + d[1]) / 2, d[0], d[1] + 4, *d)), p.stroke(dark, .9, .7)
    # the camellia, with a ribbon
    p.poly([(303, 48), (318, 62), (312, 68), (301, 52)]), p.fill(0xFFF1F7, 1, ink, .8)
    p.poly([(300, 50), (306, 72), (299, 72), (297, 52)]), p.fill(0xFFF1F7, 1, ink, .8)
    flower(301, 42, 12.5, 0xE23A62, line=ink), flower(301, 42, 6, 0xFF7F9A)
    flower(289, 31, 6.5, 0xFFFFFF, line=ink)
    for x, y, t in ((228, 32, .6), (214, 60, 2), (240, 146, 1)):
        petal(x, y, t, 1.3, .95)
    return p.image()


def field_ops():
    """Woodland blotches, faded in the middle, with a range card's grid and corner marks."""
    rnd, px = random.Random(44), []

    def noise(seed, cell):
        r = random.Random(seed)
        g = [[r.random() for _ in range(W // cell + 3)] for _ in range(190 // cell + 3)]

        def at(x, y):
            i, j, u, v = int(x // cell), int(y // cell), x % cell / cell, y % cell / cell
            u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v)
            return (g[j][i] * (1 - u) + g[j][i + 1] * u) * (1 - v) + (g[j + 1][i] * (1 - u) + g[j + 1][i + 1] * u) * v
        return at
    a, a2, b, b2 = noise(1, 34), noise(2, 13), noise(3, 30), noise(4, 11)
    k, H = (3, 180) if TV else (1, globals()["H"])
    im = Image.new("RGB", (W * k, H * k))
    q = im.load()
    for y0 in range(H * k):
        for x0 in range(W * k):
            x, y = x0 / k, y0 / k
            m, n = a(x, y) * .7 + a2(x, y) * .3, b(x, y) * .7 + b2(x, y) * .3
            c = (0x1F, 0x24, 0x18) if m > .58 else (0x5B, 0x52, 0x37) if n > .6 else (0x34, 0x40, 0x25) if n < .42 else (0x49, 0x55, 0x32)
            e = max(abs(x - 160) / 150, abs(y - 82) / 78)
            t = max(.38, min(1, e * 1.05))
            q[x0, y0] = tuple(int(v * t + d * (1 - t)) for v, d in zip(c, (0x1A, 0x1E, 0x13)))
    from PIL import ImageDraw
    d = ImageDraw.Draw(im)

    def bar(xa, ya, xb, yb, col):
        d.line([xa * k, ya * k, xb * k, yb * k], fill=col, width=2 if TV else 1)
    for x in range(0, W, 40):
        bar(x, 0, x, 3, (0xC9, 0xC2, 0x8E)), bar(x, H - 4, x, H, (0xC9, 0xC2, 0x8E))
    for x, y, sx, sy in ((12, 12, 1, 1), (W - 13, 12, -1, 1), (12, H - 13, 1, -1), (W - 13, H - 13, -1, -1)):
        bar(x, y, x + 14 * sx, y, (0xE0, 0xD6, 0x9A)), bar(x, y, x, y + 14 * sy, (0xE0, 0xD6, 0x9A))
    return im


def bunker():
    """A bulging green tube in a shelter: scanlines, a sweep, contour lines, dark corners."""
    k, H = (3, 180) if TV else (1, globals()["H"])
    im = Image.new("RGB", (W * k, H * k))
    q = im.load()
    for y0 in range(H * k):
        for x0 in range(W * k):
            x, y = x0 / k, y0 / k
            u, v = (x - 160) / 175, (y - 85) / 98
            glow = max(0.0, 1 - (u * u + v * v)) ** .8
            hill = math.sin(x / 23 + 1.4 * math.sin(y / 19)) + math.cos(y / 15 + 1.1 * math.sin(x / 31))
            line = max(0, 1 - abs((hill * 2.2) % 1 - .5) / .09) * max(0, min(1, (abs(x - 160) - 45) / 60))
            g = (.10 + .20 * glow + .30 * line * (.4 + glow)) * (1.0 if y0 % 3 else .62)
            band = max(0, 1 - abs(y - 122) / 16) * .06
            g += band
            q[x0, y0] = (int(40 * g), int(255 * g), int(110 * g))
    return im


GLYPHS = {  # block capitals as pen strokes in a box 1 wide and 1 high (0 at the top)
    "B": [[(0, 0), (0, 1), (.8, 1), (1, .85), (1, .62), (.8, .5), (0, .5)], [(.8, .5), (.95, .38), (.95, .14), (.8, 0), (0, 0), (0, .5)]],
    "L": [[(0, 0), (0, 1), (.95, 1)]], "U": [[(0, 0), (0, .85), (.2, 1), (.8, 1), (1, .85), (1, 0)]],
    "F": [[(0, 1), (0, 0), (.95, 0)], [(0, .5), (.8, .5)]], "M": [[(0, 1), (0, 0), (.6, .6), (1.2, 0), (1.2, 1)]],
    "A": [[(0, 1), (0, .2), (.25, 0), (.75, 0), (1, .2), (1, 1)], [(0, .6), (1, .6)]], "N": [[(0, 1), (0, 0), (1, 1), (1, 0)]],
    "E": [[(.95, 0), (0, 0), (0, 1), (.95, 1)], [(0, .5), (.8, .5)]], "D": [[(0, 0), (0, 1), (.7, 1), (1, .8), (1, .2), (.7, 0), (0, 0), (0, 1)]],
    "I": [[(0, 0), (0, 1)]], "C": [[(1, .2), (.8, 0), (.2, 0), (0, .2), (0, .8), (.2, 1), (.8, 1), (1, .8)]],
    "S": [[(1, .16), (.8, 0), (.2, 0), (0, .16), (0, .38), (.2, .5), (.8, .5), (1, .62), (1, .84), (.8, 1), (.2, 1), (0, .84)]],
    "&": [[(1, 1), (.15, .3), (.15, .12), (.35, 0), (.6, .12), (.6, .28), (0, .65), (0, .85), (.2, 1), (.6, 1), (1, .6)]]}


def lettering(p, word, x, y, w, h, gap, lw, col):
    """A word in block capitals, climbing and leaning like a comic's title, over its own black shadow."""
    for dx, dy, width, c in ((1.6, 1.6, lw + 3, 0x02040C), (0, 0, lw + 2.6, 0x02040C), (0, 0, lw, col)):
        p.c.save(), p.c.set_line_cap(C.LINE_CAP_SQUARE), p.c.set_line_join(C.LINE_JOIN_MITER), p.c.set_miter_limit(1.8), p.c.translate(x + dx, y + dy)
        p.c.transform(C.Matrix(1, -.12, -.2, 1, 0, 0))
        at = 0
        for ch in word:
            for line in GLYPHS.get(ch, []):
                p.c.move_to(at + line[0][0] * w, line[0][1] * h)
                for u, v in line[1:]:
                    p.c.line_to(at + u * w, v * h)
            at += {"I": 0, "M": 1.2 * w, " ": w * .3}.get(ch, w) + gap
        p.stroke(c, width), p.c.restore()


def bluffman():
    """A comic-book night: printed dots in a blue sky, a dark town with lit windows, the mesh strung over its roofs."""
    p, rnd = Pen(0x071034), random.Random(11)
    p.grad(0, 0, 0, H, [(0, 0x060D2C), (.5, 0x0F2868), (1, 0x1F4AA6)]), p.c.paint()
    for j in range(H // 5 + 1):  # the dots grow toward the ground
        t = max(0.0, (j * 5 - 55) / 115)
        for i in range(W // 5 + 2):
            if t > 0:
                p.oval(i * 5 + j % 2 * 2.5, j * 5, .3 + 1.6 * t, .3 + 1.6 * t), p.fill(0x3F78D8, .45)

    def houses(x, wide, tall, col, lit):
        while x < W:
            w = rnd.randint(*wide)
            h = tall(abs(x + w / 2 - 160) / 160) + rnd.randint(0, 8)
            p.c.rectangle(x, H - h, w + .5, h), p.fill(col)
            if rnd.random() < .5:
                p.c.rectangle(x + w * .2, H - h - 5, w * .6, 6), p.fill(col)
            for y in range(int(H - h) + 5, H - 3, 6):
                for a in range(int(x) + 3, int(x + w) - 4, 5):
                    if rnd.random() < lit and not (y < 148 and 60 < a < 260):  # none behind the lock screen's words
                        p.c.rectangle(a, y, 2, 3), p.fill(0xFFD21F, .92)
            x += w
    houses(-4, (16, 28), lambda e: 24 + 30 * e, 0x0C1F57, .1)
    houses(-6, (20, 34), lambda e: 11 + 58 * e ** 1.5, 0x050A1C, .36)
    nodes = [(262, 18), (286, 11), (301, 29), (276, 42), (296, 57), (256, 58), (302, 84), (280, 86)]
    for x, y in (nodes[7], nodes[6]):  # masts under two of them
        p.poly([(x - 3.5, 118), (x, y), (x + 3.5, 118)]), p.stroke(0x050A1C, 1.4)
        for k in range(1, 4):
            p.c.move_to(x - k * .9, y + k * 11), p.c.line_to(x + k * .9, y + k * 11), p.stroke(0x050A1C, 1.1)
    for lw, a in ((5, .13), (3, .25), (1.2, 1)):
        for i, j in ((0, 1), (1, 2), (0, 3), (1, 3), (2, 3), (2, 4), (3, 4), (3, 5), (0, 5), (4, 6), (4, 7), (5, 7), (6, 7)):
            p.c.move_to(*nodes[i]), p.c.line_to(*nodes[j])
        p.stroke(0x7FD0FF, lw, a)
    for x, y in nodes:
        p.oval(x, y, 6, 6), p.fill(0xFFD21F, .25)
        p.oval(x, y, 4, 4), p.fill(0x050A1C)
        p.oval(x, y, 2.8, 2.8), p.fill(0xFFD21F)
    if not TV:  # (the TV's cards would cover the title)
        lettering(p, "BLUFFMAN", 14, 27, 6, 14, 4, 2.7, 0xFFD21F)
        lettering(p, "& MEDICUS", 16, 52, 4.6, 9, 3.4, 1.9, 0xFF4A4A)
    return p.image()


if __name__ == "__main__":
    for n, f in (("8bit", eight_bit), ("containment", containment), ("terminal", terminal), ("rainbow", rainbow), ("waifu", waifu), ("fieldops", field_ops), ("bunker", bunker), ("bluffman", bluffman)):
        TV = False
        f().save(f"{sys.argv[1]}/{n}.png")
        TV = True
        os.makedirs(f"{sys.argv[1]}/tv", exist_ok=True)
        im = f().quantize(256, dither=Image.Dither.NONE)
        (im if len(im.getcolors()) > 16 else im.convert("RGB")).save(f"{sys.argv[1]}/tv/{n}.png")  # (few colours would be packed under 8 bits a pixel, which the decoder refuses)
