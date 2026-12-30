#!/usr/bin/env python3
"""Draws the start-up splash's words (zero/zero_splash_text.h) from Montserrat (SIL OFL, hoptics/ui/fonts/Montserrat-OFL.txt).
   make_splash_text.py FOLDER_WITH_THE_TTFS > zero/zero_splash_text.h     (Montserrat-Bold.ttf, Montserrat-Medium.ttf; needs Pillow)
MIT licence, see LICENSE."""
import sys
from PIL import Image, ImageDraw, ImageFont

D = sys.argv[1]
bold, big, small = (ImageFont.truetype(f"{D}/Montserrat-{n}.ttf", s) for n, s in (("Bold", 27), ("Bold", 38), ("Medium", 11)))


def mask(name, font, s):
    x0, y0, x1, y1 = font.getbbox(s, anchor="ls")
    im = Image.new("L", (x1 - x0, y1 - y0))
    ImageDraw.Draw(im).text((-x0, -y0), s, 255, font, anchor="ls")
    d = im.tobytes()
    print(f"static const uint8_t {name}_px[] = {{ // {s}")
    for k in range(0, len(d), 40):
        print(",".join(map(str, d[k:k + 40])) + ",")
    print("};")
    return f"{{{name}_px, {im.width}, {im.height}, {x0}, {y0}, {font.getlength(s):.2f}f}}"


print("// The start-up splash's words, made by zero/tools/make_splash_text.py from Montserrat (SIL OFL). Don't edit.")
print("#pragma once\n#include <cstdint>\nnamespace hz\n{")
print("struct SplashText { // how much of each pixel is covered; dx, dy: from the pen, on the baseline")
print("    const uint8_t *px;\n    int w, h, dx, dy;\n    float adv;\n};")
seen = {c: mask("kGlyph" + c, bold, c) for c in "HOPTICSZER"}
print("static const SplashText kWord[] = {\n    " + ",\n    ".join(seen[c] for c in "HOPTICSZERO") + "};")
for n, f, s in (("kBig", big, "HOPTICS"), ("kTag", small, "mesh, made visible"), ("kStarting", small, "Starting Hoptics")):
    t = mask(n + "Mask", f, s)
    print(f"static const SplashText {n} = {t};")
print("} // namespace hz")
