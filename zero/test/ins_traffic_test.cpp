// Insights traffic chart: draws any data (empty, quiet, huge counts, any noise reading, any clock hour) without a
// sanitizer report, never paints outside its object, puts the busiest hour where it belongs, skips the redraw when
// set() is handed the same data, and survives its object being made again or deleted. INS_PNG=1 writes pictures
// (/tmp/ins_traffic*.ppm); INS_BENCH=n times n full redraws. MIT licence.
#include "zero_insights.h"
#include <chrono>
#include <cmath>
#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>

LV_FONT_DECLARE(hx_emoji_18)
LV_FONT_DECLARE(hx_emoji_24)

using hz::ins::Traffic;

namespace
{
constexpr int DW = 1920, DH = 1080, CX = 110, CY = 90, CW = 900, CH = 420; // the page's size, about
uint16_t fb[DW * DH];
const uint16_t kOutside = 0xF81F; // magenta: anything else outside the chart is a spill
int draws = 0, fails = 0;

void check(bool ok, const char *what)
{
    if (!ok) {
        printf("FAIL: %s\n", what);
        fails++;
    }
}

bool noSpill(int x0, int y0, int w, int h)
{
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++)
            if ((x < x0 || x >= x0 + w || y < y0 || y >= y0 + h) && fb[y * DW + x] != kOutside)
                return false;
    return true;
}

void redraw(const char *what)
{
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(nullptr);
    check(noSpill(CX, CY, CW, CH), what);
}

void writePpm(const char *path, int w = CW, int h = CH)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = CY; y < CY + h; y++)
        for (int x = CX; x < CX + w; x++) {
            const uint16_t p = fb[y * DW + x];
            const unsigned char rgb[3] = {(unsigned char)((p >> 11) * 255 / 31), (unsigned char)(((p >> 5) & 63) * 255 / 63),
                                          (unsigned char)((p & 31) * 255 / 31)};
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

// a day as a mesh has it: busier in the evening, a quiet night, a mobile's commute through repeaters, and the noise
// floor drifting with an hour missing
Traffic realistic()
{
    Traffic t;
    t.nowHour = 17;
    for (int i = 0; i < 24; i++) {
        const int hour = ((t.nowHour - (23 - i)) % 24 + 24) % 24;
        const bool night = hour >= 1 && hour <= 5, evening = hour >= 18 && hour <= 22;
        t.direct[(size_t)i] = (uint32_t)(night ? 20 + i % 3 : evening ? 120 + 7 * (i % 4) : 70 + 5 * (i % 5));
        t.one[(size_t)i] = (uint32_t)(night ? 8 : 40 + 3 * (i % 6) + ((hour == 7 || hour == 8 || hour == 16) ? 45 : 0));
        t.more[(size_t)i] = (uint32_t)(night ? 2 : 15 + 2 * (i % 5));
        t.noise[(size_t)i] = (int16_t)(i == 9 ? 0 : -112 + (int)std::lround(3 * std::sin(i / 3.0)) - (night ? 3 : 0));
    }
    return t;
}
} // namespace

int main()
{
    lv_init();
    lv_display_t *disp = lv_display_create(DW, DH);
    static uint16_t strip[DW * 80]; // the TV's partial buffer: 80 rows a pass
    lv_display_set_buffers(disp, strip, nullptr, sizeof(strip), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, [](lv_display_t *d, const lv_area_t *a, uint8_t *px) {
        const uint16_t *p = (const uint16_t *)px;
        const int w = a->x2 - a->x1 + 1;
        for (int y = a->y1; y <= a->y2; y++)
            memcpy(&fb[y * DW + a->x1], p + (size_t)(y - a->y1) * w, (size_t)w * 2);
        lv_display_flush_ready(d);
    });
    lv_obj_t *scr = lv_screen_active();
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0xFF00FF), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_t *card = lv_obj_create(scr); // the chart on its card, as on the page
    lv_obj_remove_style_all(card);
    lv_obj_set_pos(card, CX, CY);
    lv_obj_set_size(card, CW, CH);
    const lv_color_t cardC = lv_color_hex(0x131B24);
    lv_obj_set_style_bg_color(card, cardC, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);

    hz::ins::Style s;
    s.small = &hx_emoji_18, s.body = &hx_emoji_24, s.head = &hx_emoji_24;
    s.bg = lv_color_hex(0x0A0F14), s.card = cardC, s.line = lv_color_hex(0x243141);
    s.text = lv_color_hex(0xE6EDF3), s.muted = lv_color_hex(0x8695A5), s.cyan = lv_color_hex(0x22D3EE);
    s.green = lv_color_hex(0x34D399), s.blue = lv_color_hex(0x60A5FA), s.violet = lv_color_hex(0xA78BFA);
    s.amber = lv_color_hex(0xFBBF24), s.red = lv_color_hex(0xF87171);
    s.scale = 2;

    hz::ins::TrafficChart chart;
    lv_obj_t *o = chart.create(card, CW, CH, s);
    check(o && chart.obj() == o, "create");
    lv_obj_add_event_cb(o, [](lv_event_t *) { draws++; }, LV_EVENT_DRAW_MAIN, nullptr);

    redraw("empty");
    if (getenv("INS_PNG"))
        writePpm("/tmp/ins_traffic_empty.ppm");
    chart.set(realistic());
    redraw("realistic");
    if (getenv("INS_PNG"))
        writePpm("/tmp/ins_traffic.ppm");

    // the same data again: no redraw; a change: one
    {
        lv_refr_now(nullptr);
        const int before = draws;
        chart.set(realistic());
        lv_refr_now(nullptr);
        check(draws == before, "identical data redrew");
        Traffic t = realistic();
        t.noise[3]++;
        chart.set(t);
        lv_refr_now(nullptr);
        check(draws > before, "changed data did not redraw");
    }

    // which way round: one busy hour ([20], three hours ago) among quiet ones. Its column stands out across the
    // chart's middle row, and it sits about 20.5/24 of the way across the plot, not at 3.5/24
    {
        Traffic t;
        t.nowHour = 12;
        for (int i = 0; i < 24; i++)
            t.direct[(size_t)i] = 1;
        t.direct[20] = 400;
        chart.set(t);
        redraw("one busy hour");
        const uint16_t cardPx = lv_color_to_u16(cardC);
        const int y = CY + CH / 2;
        int first = -1, last = -1;
        for (int x = CX + CW / 10; x < CX + CW * 95 / 100; x++) { // inside the plot, past the axis numbers
            const uint16_t p = fb[y * DW + x];
            const bool green = p != cardPx && ((p >> 5) & 63) > 2 * ((p >> 11) & 31) + 4; // more green than red
            if (green) {
                if (first < 0)
                    first = x;
                last = x;
            }
        }
        const double mid = first < 0 ? -1 : ((first + last) / 2.0 - CX) / CW;
        if (first < 0 || mid < 0.75 || mid > 0.95 || last - first > CW / 12) {
            printf("busy hour at %.2f of the width (%d..%d)\n", mid, first, last);
            fails++;
        }
        if (getenv("INS_PNG"))
            writePpm("/tmp/ins_traffic_busy.ppm");
    }

    // hostile and extreme: every count at UINT32_MAX (the stacks pass 32 bits), noise at the ends of int16 and every
    // other hour missing, clock hours that aren't hours
    {
        Traffic t;
        t.direct.fill(UINT32_MAX), t.one.fill(UINT32_MAX), t.more.fill(UINT32_MAX);
        for (int i = 0; i < 24; i++)
            t.noise[(size_t)i] = (int16_t)(i % 3 == 0 ? INT16_MIN : i % 3 == 1 ? INT16_MAX : 0);
        for (int nh : {INT_MIN, -7, 24, INT_MAX, 9999}) {
            t.nowHour = nh;
            chart.set(t);
            redraw("UINT32_MAX and noise extremes");
        }
        if (getenv("INS_PNG"))
            writePpm("/tmp/ins_traffic_huge.ppm");
        Traffic q; // nothing heard but the noise floor: an axis of 0..4, the line on its own
        for (int i = 0; i < 24; i++)
            q.noise[(size_t)i] = (int16_t)(-118 + i % 2);
        chart.set(q);
        redraw("noise only");
        Traffic one; // a single noise reading and a single packet
        one.noise[23] = -100, one.more[0] = 1;
        chart.set(one);
        redraw("one of each");
        if (getenv("INS_PNG"))
            writePpm("/tmp/ins_traffic_one.ppm");
        Traffic flat; // the same noise every hour (the axis still has a span)
        flat.noise.fill(-90);
        chart.set(flat);
        redraw("flat noise");
    }

    // small and odd sizes, an odd scale and no fonts: nothing outside their boxes, no division by zero
    {
        hz::ins::TrafficChart tiny, narrow;
        hz::ins::Style s2 = s;
        s2.scale = INT_MAX;
        s2.small = s2.body = nullptr;
        lv_obj_set_pos(tiny.create(card, 3, 2, s2), 0, 0);
        tiny.set(realistic());
        lv_obj_set_pos(narrow.create(card, 180, 70, s), 40, 40);
        narrow.set(realistic());
        redraw("small charts");
        lv_obj_delete(tiny.obj());
        lv_obj_delete(narrow.obj());
        check(!tiny.obj() && !narrow.obj(), "deleted objects still held");
        tiny.set(Traffic{}); // no object: kept, nothing touched
    }

    // lifetimes: made again on the same chart, then the old object deleted (a rebuilt layout): the chart keeps and
    // draws its new object; and the chart gone while its old object lives on: the old one never calls back into it
    {
        hz::ins::TrafficChart again;
        lv_obj_t *first = again.create(card, 300, 200, s);
        again.set(realistic());
        lv_refr_now(nullptr);
        lv_obj_t *second = again.create(card, 300, 200, s);
        int drawn = 0;
        lv_obj_add_event_cb(second, [](lv_event_t *e) { (*(int *)lv_event_get_user_data(e))++; }, LV_EVENT_DRAW_MAIN,
                            &drawn);
        lv_obj_delete(first);
        check(again.obj() == second, "the old object's delete dropped the new one");
        again.set(Traffic{});
        lv_refr_now(nullptr);
        check(drawn > 0, "the new object never drew");
        lv_obj_delete(second);
        check(!again.obj(), "the new object's delete not seen");

        lv_obj_t *old;
        {
            hz::ins::TrafficChart twice;
            old = twice.create(card, 300, 200, s);
            twice.set(realistic());
            lv_refr_now(nullptr);
            lv_obj_delete(twice.create(card, 300, 200, s));
        } // the chart is gone; its first object lives
        lv_obj_invalidate(old);
        lv_refr_now(nullptr); // ASan stops here if the old object still calls into the freed chart
        lv_obj_delete(old);

        hz::ins::TrafficChart early; // data handed in before create() is shown once there is an object
        early.set(realistic());
        lv_obj_t *eo = early.create(card, 300, 200, s);
        int ed = 0;
        lv_obj_add_event_cb(eo, [](lv_event_t *e) { (*(int *)lv_event_get_user_data(e))++; }, LV_EVENT_DRAW_MAIN, &ed);
        lv_refr_now(nullptr);
        check(ed > 0, "data set before create() not drawn");
        lv_obj_delete(eo);
    }
    redraw("after the lifetimes");

    // the size the page gives it at 1080p (976 x 312 px): the realistic day, and the first hour after a start (one
    // hour of packets and one noise reading, as tv_shots shows it). The lone reading is a level across its whole hour,
    // not a speck: amber pixels span most of the last column. INS_PNG writes both
    {
        const int TW = 976, TH = 312;
        lv_obj_set_size(card, TW, TH);
        lv_obj_set_size(o, TW, TH);
        chart.set(realistic());
        lv_obj_invalidate(scr);
        lv_refr_now(nullptr);
        check(noSpill(CX, CY, TW, TH), "tv size");
        if (getenv("INS_PNG"))
            writePpm("/tmp/ins_traffic_tv.ppm", TW, TH);
        Traffic first;
        first.nowHour = 21;
        first.direct[23] = 60, first.one[23] = 25, first.more[23] = 9, first.noise[23] = -104;
        chart.set(first);
        lv_obj_invalidate(scr);
        lv_refr_now(nullptr);
        check(noSpill(CX, CY, TW, TH), "tv size, first hour");
        if (getenv("INS_PNG"))
            writePpm("/tmp/ins_traffic_tv_first.ppm", TW, TH);
        // the widest run of amber on any row of the chart's right part: the lone reading's bar
        const uint16_t amber = lv_color_to_u16(s.amber);
        int widest = 0;
        for (int y = CY; y < CY + TH; y++) {
            int run = 0;
            for (int x = CX + TW * 3 / 4; x < CX + TW; x++) {
                run = fb[y * DW + x] == amber ? run + 1 : 0;
                widest = std::max(widest, run);
            }
        }
        if (widest < TW / 24 / 2) {
            printf("a lone noise reading is %d px wide (an hour is about %d)\n", widest, TW / 24);
            fails++;
        }
        // the noise from one end of its range to the other on this short chart: the dB numbers keep clear of each
        // other (a coarser step), and so do the packet numbers. Read back as the rows of amber text on the right
        Traffic wide = realistic();
        for (int i = 0; i < 24; i++)
            wide.noise[(size_t)i] = (int16_t)(i % 2 ? -140 : -40);
        chart.set(wide);
        lv_obj_invalidate(scr);
        lv_refr_now(nullptr);
        check(noSpill(CX, CY, TW, TH), "tv size, noise -140 to -40");
        if (getenv("INS_PNG"))
            writePpm("/tmp/ins_traffic_tv_wide.ppm", TW, TH);
        { // the right-hand numbers: each a run of rows with amber in them; one starts at least a line and a little
            // (the chart's own spacing, lh + 2 units) below the one before, so no two crowd each other
            const int lh = lv_font_get_line_height(s.small);
            int runs = 0, prevStart = -1000, closest = 1000, run = 0;
            for (int y = CY + 30; y < CY + TH; y++) { // under the "dBm" heading
                bool any = false;
                for (int x = CX + TW - 46; x < CX + TW && !any; x++) { // right of the plot (and its line)
                    const uint16_t p = fb[y * DW + x]; // amber-ish, so a glyph's softened edge counts too
                    any = (p >> 11) >= 12 && ((p >> 5) & 63) >= 16 && (p & 31) <= 10;
                }
                run = any ? run + 1 : 0;
                if (run == 1) {
                    if (runs)
                        closest = std::min(closest, y - prevStart);
                    prevStart = y, runs++;
                }
            }
            if (runs < 3 || closest < lh + 2 * s.scale - 1) {
                printf("noise numbers: %d of them, the closest %d px apart (a line is %d): crowded\n", runs, closest, lh);
                fails++;
            }
        }
        lv_obj_set_size(card, CW, CH);
        lv_obj_set_size(o, CW, CH);
    }

    if (const char *b = getenv("INS_BENCH")) {
        chart.set(realistic());
        const int n = std::max(1, atoi(b));
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < n; i++) {
            lv_obj_invalidate(o);
            lv_refr_now(nullptr);
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        printf("  bench %dx%d: %.2f ms a redraw\n", CW, CH, ms / n);
    }

    if (fails) {
        printf("ins traffic tests: %d FAILED\n", fails);
        return 1;
    }
    printf("ins traffic tests: ok\n");
    return 0;
}
