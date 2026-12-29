// Hoptics Zero: a Linux framebuffer and copying LVGL's drawn areas onto it (turned, scaled up whole, or straight
// across a row at a time). Header-only so the tests can check the fast path against the per-pixel one. MIT licence.
#pragma once
#include "lvgl.h"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <linux/fb.h>

namespace hz
{
struct Fb {
    int fd = -1;
    uint8_t *mem = nullptr;
    size_t len = 0;
    int w = 0, h = 0, bpp = 0, stride = 0;
    int uiW = 320, uiH = 170, rot = 0, scale = 1, offX = 0, offY = 0;
    fb_var_screeninfo v{};
};

inline void putPx(Fb &o, int x, int y, uint16_t c)
{
    if ((unsigned)x >= (unsigned)o.w || (unsigned)y >= (unsigned)o.h)
        return;
    const size_t off = (size_t)y * o.stride + (size_t)x * (o.bpp / 8);
    if (off + o.bpp / 8 > o.len)
        return;
    if (o.bpp == 16) {
        *(uint16_t *)(o.mem + off) = c;
    } else { // XRGB8888 from RGB565
        const uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
        *(uint32_t *)(o.mem + off) = 0xFF000000u | ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
    }
}

// the TV's dashboard (and any upright, unscaled screen): a row at a time, clipped to the panel once per row instead of
// per pixel. RGB565 panels are a straight copy; XRGB8888 ones convert in a tight loop
inline void flushRows(Fb &o, const lv_area_t *a, const uint16_t *s)
{
    const int w = a->x2 - a->x1 + 1;
    if (w <= 0 || (o.bpp != 16 && o.bpp != 32))
        return;
    const size_t bpx = (size_t)o.bpp / 8;
    for (int y = a->y1; y <= a->y2; y++, s += w) {
        const int fy = y + o.offY;
        int fx = a->x1 + o.offX, n = w;
        const uint16_t *src = s;
        if (fx < 0)
            src -= fx, n += fx, fx = 0;
        if (fx + n > o.w)
            n = o.w - fx;
        if ((unsigned)fy >= (unsigned)o.h || n <= 0)
            continue;
        const size_t off = (size_t)fy * o.stride + (size_t)fx * bpx;
        if (off + (size_t)n * bpx > o.len)
            continue;
        if (o.bpp == 16) {
            memcpy(o.mem + off, src, (size_t)n * 2);
        } else {
            uint32_t *d = (uint32_t *)(o.mem + off);
            for (int i = 0; i < n; i++) {
                const uint32_t c = src[i], r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
                d[i] = 0xFF000000u | ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
            }
        }
    }
}

inline void flushTo(Fb &o, const lv_area_t *a, const uint16_t *s)
{
    if (o.rot == 0 && o.scale == 1)
        return flushRows(o, a, s);
    const int W = o.uiW, H = o.uiH, S = o.scale;
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++) {
            const uint16_t c = *s++;
            int fx = x, fy = y; // where this UI pixel lands on the panel
            switch (o.rot) {
            case 90: fx = H - 1 - y, fy = x; break;
            case 180: fx = W - 1 - x, fy = H - 1 - y; break;
            case 270: fx = y, fy = W - 1 - x; break;
            default: break;
            }
            if (S == 1) {
                putPx(o, fx + o.offX, fy + o.offY, c);
            } else {
                for (int dy = 0; dy < S; dy++)
                    for (int dx = 0; dx < S; dx++)
                        putPx(o, o.offX + fx * S + dx, o.offY + fy * S + dy, c);
            }
        }
}

// will the TV show only a zoomed-in corner? The framebuffer is sized at boot, but if the TV's EDID offers nothing that
// big, HDMI runs at a smaller mode and crops it. cmdline: the kernel's (/proc/cmdline); modes: the HDMI connector's
// list (/sys/class/drm/cardN-HDMI-A-1/modes, one "1920x1080" or "1920x1080i" a line). A video=HDMI-A-1 setting
// forces the mode, and an empty list says nothing either way: no risk then.
inline bool tvCropRisk(const char *cmdline, const char *modes, int fbW, int fbH)
{
    if (!cmdline || !modes || fbW <= 0 || fbH <= 0)
        return false;
    for (const char *p = strstr(cmdline, "video=HDMI-A-1"); p; p = strstr(p + 1, "video=HDMI-A-1"))
        if (p == cmdline || p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n')
            return false;
    long maxW = 0, maxH = 0;
    bool any = false;
    for (const char *l = modes; *l;) {
        char *end = nullptr;
        const long w = strtol(l, &end, 10);
        if (end != l && *end == 'x') {
            const char *h0 = end + 1;
            const long h = strtol(h0, &end, 10);
            if (end != h0 && w > 0 && h > 0 && w < 100000 && h < 100000) {
                any = true;
                maxW = w > maxW ? w : maxW;
                maxH = h > maxH ? h : maxH;
            }
        }
        const char *nl = strchr(l, '\n');
        if (!nl)
            break;
        l = nl + 1;
    }
    return any && (maxW < fbW || maxH < fbH);
}

} // namespace hz
