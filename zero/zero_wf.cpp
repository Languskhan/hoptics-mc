// Hoptics Zero: the waterfall picture (see zero_wf.h). MIT licence, see LICENSE.
#include "zero_wf.h"
#include "zero_theme.h"
#include <algorithm>
#include <cstring>

namespace hz
{
namespace
{
uint16_t rgb565(int r, int g, int b)
{
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
// signal strength to colour: the card's dark, deep blue, cyan, yellow, red, white at the top; in the Zero's own themes,
// from the card's colour through the theme's
const uint16_t *palette()
{
    static uint16_t p[256];
    static int made = -2; // the theme it was made for
    if (made != paletteTheme()) {
        int stops[][4] = {{0, 10, 15, 20}, {50, 20, 40, 120}, {110, 34, 211, 238}, {170, 250, 204, 21},
                                {225, 239, 68, 68}, {255, 255, 255, 255}};
        if (paletteTheme() >= kThemePack && paletteTheme() < kThemePack + kThemePackN) {
            const lv_color_t c[6] = {pal.card, lv_color_mix(pal.violet, pal.card, 110), pal.violet, pal.cyan, pal.red, pal.text};
            for (int k = 0; k < 6; k++)
                stops[k][1] = c[k].red, stops[k][2] = c[k].green, stops[k][3] = c[k].blue;
        }
        for (int i = 0; i < 256; i++) {
            int k = 0;
            while (k < 4 && i > stops[k + 1][0])
                k++;
            const int a = stops[k][0], b = stops[k + 1][0];
            const int t = b > a ? (i - a) * 256 / (b - a) : 0;
            p[i] = rgb565(stops[k][1] + (stops[k + 1][1] - stops[k][1]) * t / 256,
                          stops[k][2] + (stops[k + 1][2] - stops[k][2]) * t / 256,
                          stops[k][3] + (stops[k + 1][3] - stops[k][3]) * t / 256);
        }
        made = paletteTheme();
    }
    return p;
}
} // namespace

void Waterfall::create(lv_obj_t *parent, int cw, int ch)
{
    w = std::max(8, cw);
    h = std::max(4, ch);
    buf.assign((size_t)w * h, palette()[0]);
    canvas = lv_canvas_create(parent);
    lv_canvas_set_buffer(canvas, buf.data(), w, h, LV_COLOR_FORMAT_RGB565);
}

void Waterfall::line(const float *db, int n, float floor, uint32_t mark)
{
    if (!canvas || n <= 0)
        return;
    const uint16_t *pal = palette();
    memmove(buf.data() + w, buf.data(), sizeof(uint16_t) * (size_t)w * (h - 1)); // everything down one row
    uint16_t *row = buf.data();
    for (int x = 0; x < w; x++) {
        // the strongest slice under this pixel, so a narrow burst never disappears
        const int a = (int)((long)x * n / w), b = std::max(a + 1, (int)((long)(x + 1) * n / w));
        float v = db[a];
        for (int i = a + 1; i < b && i < n; i++)
            v = std::max(v, db[i]);
        // from 3 dB under the floor to 35 dB over it, across the palette
        float t = (v - floor + 3.f) * (255.f / 38.f);
        if (!(t > 0)) // also NaN
            t = 0;
        row[x] = pal[t > 255 ? 255 : (int)t];
    }
    if (mark) { // a packet the radio decoded: a tick at both edges, a few rows tall
        markC = rgb565((mark >> 16) & 0xFF, (mark >> 8) & 0xFF, mark & 0xFF);
        markLeft = 4;
    }
    if (markLeft > 0) {
        markLeft--;
        const int tw = std::max(3, w / 120);
        for (int x = 0; x < tw; x++)
            row[x] = row[w - 1 - x] = markC;
    }
    if (!minMs || lv_tick_elaps(drawnAt) >= minMs) {
        drawnAt = lv_tick_get();
        lv_obj_invalidate(canvas);
    }
}
} // namespace hz
