#!/usr/bin/env python3
"""The 8-Bit theme's TV fonts (zero/fonts/hx_tvpix_*.c), from Unscii 16 (8 x 16, public domain, by Viznut).

usage: make_pixel_font.py OUTDIR      Needs the `unscii` Python package (its glyph table). MIT licence.
16, 32 and 48 are whole multiples; 24 is one and a half, softened at the edges.
"""
import sys
from unscii.raw_unscii.unscii_16 import unscii_16_bytes as G

CPS = [*range(0x20, 0x7F), *range(0xA0, 0x100), 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026]
CPS = [c for c in CPS if c in G]
BASE = 16 - max(i for i, r in enumerate(G[ord("H")]) if r) - 1  # rows under the baseline


def glyph(cp, size):
    """(width, height, x, y, 4-bit rows) of the inked part, at this size."""
    k, w, h = size / 16, size // 2, size
    def ink(x, y):  # how much of this pixel the glyph covers, 0-15
        s = 0
        for j in range(4):
            for i in range(4):
                gx, gy = int((x + (i + .5) / 4) / k), int((y + (j + .5) / 4) / k)
                s += G[cp][gy] >> (7 - gx) & 1
        return s * 15 // 16
    rows = [[ink(x, y) for x in range(w)] for y in range(h)]
    ys = [y for y in range(h) if any(rows[y])]
    if not ys:
        return 0, 0, 0, 0, []
    xs = [x for x in range(w) if any(r[x] for r in rows)]
    x0, x1, y0, y1 = xs[0], xs[-1] + 1, ys[0], ys[-1] + 1
    return x1 - x0, y1 - y0, x0, h - int(BASE * k) - y1, [r[x0:x1] for r in rows[y0:y1]]


def write(size, fallback, path):
    data, dsc = [], ["    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0}"]
    for cp in CPS:
        w, h, x, y, rows = glyph(cp, size)
        dsc.append("    {.bitmap_index = %d, .adv_w = %d, .box_w = %d, .box_h = %d, .ofs_x = %d, .ofs_y = %d}" % (len(data), size // 2 * 16, w, h, x, y))
        px = [v for r in rows for v in r]
        px += [0] * (len(px) % 2)
        data += [px[i] << 4 | px[i + 1] for i in range(0, len(px), 2)]
    lst = [c - CPS[0] for c in CPS]
    n = "hx_tvpix_%d" % size
    out = ["// The 8-Bit theme's TV font: Unscii 16 (public domain, by Viznut), made by tools/make_pixel_font.py", '#include "lvgl.h"', "",
           "static const uint8_t glyph_bitmap[] = {"]
    out += ["    " + ", ".join("0x%x" % b for b in data[i:i + 24]) + "," for i in range(0, len(data), 24)]
    out += ["};", "static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {", ",\n".join(dsc), "};", "static const uint16_t unicode_list[] = {"]
    out += ["    " + ", ".join("0x%x" % b for b in lst[i:i + 16]) + "," for i in range(0, len(lst), 16)]
    out += ["};", "static const lv_font_fmt_txt_cmap_t cmaps[] = {{.range_start = %d, .range_length = %d, .glyph_id_start = 1," % (CPS[0], lst[-1] + 1),
            "    .unicode_list = unicode_list, .glyph_id_ofs_list = NULL, .list_length = %d, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY}};" % len(lst),
            "static const lv_font_fmt_txt_dsc_t font_dsc = {.glyph_bitmap = glyph_bitmap, .glyph_dsc = glyph_dsc, .cmaps = cmaps,",
            "    .kern_dsc = NULL, .kern_scale = 0, .cmap_num = 1, .bpp = 4, .kern_classes = 0, .bitmap_format = 0};",
            "extern const lv_font_t %s;" % fallback, "extern const lv_font_t %s;" % n,
            "const lv_font_t %s = {.get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt," % n,
            "    .line_height = %d, .base_line = %d, .subpx = LV_FONT_SUBPX_NONE, .underline_position = -2, .underline_thickness = 1," % (size, int(BASE * size / 16)),
            "    .dsc = &font_dsc, .fallback = &%s, .user_data = NULL};" % fallback, ""]
    open(path + "/" + n + ".c", "w").write("\n".join(out))


for s, f in ((16, "hx_emoji_14"), (24, "hx_emoji_24"), (32, "lv_font_montserrat_32"), (48, "lv_font_montserrat_48")):
    write(s, f, sys.argv[1])
