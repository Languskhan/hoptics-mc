// The framebuffer copy: the row-at-a-time path gives exactly the same pixels as the per-pixel one, for RGB565 and
// XRGB8888 panels, any area, offsets that put it partly off the panel, and never writes outside the buffer. Also
// prints how much faster it is on a full 1080p frame. MIT licence.
#include "zero_fb.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

using hz::Fb;

static void perPixel(Fb &o, const lv_area_t *a, const uint16_t *s) // the reference: the old loop, unrotated
{
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++)
            hz::putPx(o, x + o.offX, y + o.offY, *s++);
}

static Fb panel(std::vector<uint8_t> &mem, int w, int h, int bpp, int offX, int offY)
{
    Fb o;
    o.w = w, o.h = h, o.bpp = bpp, o.stride = w * bpp / 8 + 16; // a padded stride, like some drivers give
    o.offX = offX, o.offY = offY;
    o.len = (size_t)o.stride * h;
    mem.assign(o.len + 64, 0xAB); // 64 guard bytes past the end
    o.mem = mem.data();
    return o;
}

int main()
{
    int fails = 0;
    std::mt19937 rng(11);
    for (int bpp : {16, 32})
        for (int i = 0; i < 4000; i++) {
            const int w = 8 + (int)(rng() % 200), h = 8 + (int)(rng() % 120);
            const int offX = (int)(rng() % 61) - 30, offY = (int)(rng() % 61) - 30;
            lv_area_t a;
            a.x1 = (int32_t)(rng() % (unsigned)w);
            a.y1 = (int32_t)(rng() % (unsigned)h);
            a.x2 = a.x1 + (int32_t)(rng() % (unsigned)(w + 40)); // may run past the panel's right and bottom edges
            a.y2 = a.y1 + (int32_t)(rng() % (unsigned)(h + 40));
            std::vector<uint16_t> src((size_t)(a.x2 - a.x1 + 1) * (a.y2 - a.y1 + 1));
            for (auto &c : src)
                c = (uint16_t)rng();
            std::vector<uint8_t> m1, m2;
            Fb p1 = panel(m1, w, h, bpp, offX, offY), p2 = panel(m2, w, h, bpp, offX, offY);
            perPixel(p1, &a, src.data());
            hz::flushTo(p2, &a, src.data());
            if (m1 != m2) {
                fails++;
                if (fails < 4)
                    printf("mismatch: bpp %d panel %dx%d off %d,%d area %d,%d-%d,%d\n", bpp, w, h, offX, offY,
                           (int)a.x1, (int)a.y1, (int)a.x2, (int)a.y2);
            }
            for (size_t k = p2.len; k < m2.size(); k++)
                fails += m2[k] != 0xAB; // nothing written past the buffer
        }
    // speed: a full 1080p frame, 80 rows at a time (the TV's draw buffer)
    for (int bpp : {16, 32}) {
        std::vector<uint8_t> m;
        Fb o = panel(m, 1920, 1080, bpp, 0, 0);
        std::vector<uint16_t> src((size_t)1920 * 80, 0x1234);
        auto run = [&](void (*f)(Fb &, const lv_area_t *, const uint16_t *)) {
            const auto t0 = std::chrono::steady_clock::now();
            for (int rep = 0; rep < 20; rep++)
                for (int y = 0; y < 1080; y += 80) {
                    lv_area_t a{0, y, 1919, y + 79};
                    f(o, &a, src.data());
                }
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 20;
        };
        const double slow = run(perPixel), fast = run(hz::flushTo);
        printf("1080p frame, %d bpp: per pixel %.2f ms, by row %.2f ms (%.0fx)\n", bpp, slow, fast, slow / fast);
    }
    // the TV-crop check: the Zero this was found on (EDID offered 1024x768 under a 1080p framebuffer), the fix, and
    // hostile or odd inputs
    struct C {
        const char *cmd, *modes;
        int w, h;
        bool risk;
    } cs[] = {
        {"console=tty1 rootwait quiet", "1024x768\n800x600\n", 1920, 1080, true},
        {"console=tty1 quiet video=HDMI-A-1:1920x1080@60D", "1024x768\n800x600\n", 1920, 1080, false},
        {"video=HDMI-A-1:1280x720@60D", "1024x768\n", 1920, 1080, false},
        {"xvideo=HDMI-A-1:1920x1080", "1024x768\n", 1920, 1080, true}, // not a setting of its own
        {"quiet", "1920x1080\n1920x1080i\n1280x720\n", 1920, 1080, false},
        {"quiet", "3840x2160\n1920x1080\n", 1920, 1080, false},
        {"quiet", "", 1920, 1080, false},                      // no list: nothing to say
        {"quiet", "garbage\nx\n99999999999x5\n-5x-5\n", 1920, 1080, false},
        {"quiet", "1280x720", 1920, 1080, true},               // no final newline
        {"quiet", "1024x768\n", 0, 0, false},
    };
    for (const C &c : cs)
        if (hz::tvCropRisk(c.cmd, c.modes, c.w, c.h) != c.risk) {
            printf("tvCropRisk(\"%s\", w %d): wrong\n", c.cmd, c.w);
            fails++;
        }
    fails += hz::tvCropRisk(nullptr, "1024x768\n", 1920, 1080) || hz::tvCropRisk("quiet", nullptr, 1920, 1080);
    printf(fails ? "%d FAILED\n" : "fb tests: ok\n", fails);
    return fails;
}
