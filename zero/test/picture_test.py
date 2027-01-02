#!/usr/bin/env python3
# Real PNGs as programs save them (packed every way, every colour type): the pixels must be Pillow's.
# usage: picture_test.py PICTURE_TEST. MIT licence.
import os, random, subprocess, sys, tempfile
from PIL import Image, ImageDraw
exe = sys.argv[1]
subprocess.run([exe], check=True)
random.seed(4)
im = Image.new("RGBA", (400, 230))
for y in range(230):
    for x in range(400):
        im.putpixel((x, y), (x * 255 // 400, y, (x * y) & 255 if x > 200 else 90, 255 if y < 150 else x * 255 // 400))
d = ImageDraw.Draw(im)
for _ in range(60):
    d.ellipse([random.randrange(400), random.randrange(230)] * 2, fill=tuple(random.randrange(256) for _ in range(4)))
with tempfile.TemporaryDirectory() as t:
    for mode in ("RGB", "RGBA", "L", "LA", "P"):
        for level in (0, 1, 6, 9):
            f, o = t + "/a.png", t + "/o"
            m = im.convert("RGB").convert("P", palette=Image.ADAPTIVE) if mode == "P" else im.convert(mode)
            m.save(f, compress_level=level)
            subprocess.run([exe, f, o], check=True)
            want = m.convert("RGBA").tobytes()
            got = open(o, "rb").read()
            assert len(got) == 400 * 230 * 2, (mode, level)
            for i in range(400 * 230):
                r, g, b, a = want[4 * i:4 * i + 4]
                v = (r * a // 255 >> 3) << 11 | (g * a // 255 >> 2) << 5 | b * a // 255 >> 3
                assert v == got[2 * i] | got[2 * i + 1] << 8, (mode, level, i)
    im.convert("1").save(t + "/b.png") # one bit a pixel: refused, not guessed at
    assert subprocess.run([exe, t + "/b.png", o]).returncode == 1
print("pictures against Pillow: ok")
