// Insights relay flow: the chart draws any data safely (empty, huge, bad indexes, hostile names), never outside its
// box, and set() with the same data doesn't redraw. INS_PNG=path also writes a picture (PPM) of realistic data;
// INS_BENCH=n times n full redraws at the TV's size and at 1700x900.
// MIT licence.
#include "zero_insights.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

LV_FONT_DECLARE(hx_emoji_18)
LV_FONT_DECLARE(hx_emoji_24)

using namespace hz::ins;

static const int DW = 1920, DH = 1080, OX = 110, OY = 90, CW = 1700, CH = 900;
static uint16_t fb[DW * DH];
static int draws = 0;

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const uint16_t *p = (const uint16_t *)px;
    const int w = a->x2 - a->x1 + 1;
    for (int y = a->y1; y <= a->y2; y++)
        memcpy(&fb[y * DW + a->x1], p + (size_t)(y - a->y1) * w, (size_t)w * 2);
    lv_display_flush_ready(d);
}

static void savePpm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", DW, DH);
    for (int i = 0; i < DW * DH; i++) {
        const uint16_t v = fb[i];
        const unsigned char rgb[3] = {(unsigned char)((v >> 11) << 3 | (v >> 13)),
                                      (unsigned char)(((v >> 5) & 63) << 2 | ((v >> 9) & 3)),
                                      (unsigned char)((v & 31) << 3 | ((v >> 2) & 7))};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

int main()
{
    int fails = 0;
    lv_init();
    lv_display_t *disp = lv_display_create(DW, DH);
    static uint16_t buf[DW * 80]; // the TV's partial buffer: 80 rows a pass, as on the device
    lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush);

    const lv_color_t card = lv_color_hex(0x131B24);
    lv_obj_t *scr = lv_screen_active();
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_color(scr, card, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    Style st;
    st.small = &hx_emoji_18;
    st.body = &hx_emoji_24;
    st.head = &lv_font_montserrat_32;
    st.bg = lv_color_hex(0x0A0F14);
    st.card = card;
    st.line = lv_color_hex(0x243141);
    st.text = lv_color_hex(0xE6EDF3);
    st.muted = lv_color_hex(0x8695A5);
    st.cyan = lv_color_hex(0x22D3EE);
    st.green = lv_color_hex(0x34D399);
    st.blue = lv_color_hex(0x60A5FA);
    st.violet = lv_color_hex(0xA78BFA);
    st.amber = lv_color_hex(0xFBBF24);
    st.red = lv_color_hex(0xF87171);
    st.scale = 2;

    FlowChart chart;
    lv_obj_t *o = chart.create(scr, CW, CH, st);
    lv_obj_set_pos(o, OX, OY);
    lv_obj_add_event_cb(o, [](lv_event_t *) { draws++; }, LV_EVENT_DRAW_MAIN, nullptr);

    // every pixel outside the chart's box keeps the card colour
    const uint16_t cardPx = lv_color_to_u16(card);
    auto outsideClean = [&](const char *what) {
        for (int y = 0; y < DH; y++)
            for (int x = 0; x < DW; x++) {
                const bool in = x >= OX && x < OX + CW && y >= OY && y < OY + CH;
                if (!in && fb[y * DW + x] != cardPx) {
                    printf("%s: drew outside the chart at %d,%d\n", what, x, y);
                    fails++;
                    return;
                }
            }
    };
    auto run = [&](const Flow &f, const char *what) {
        chart.set(f);
        const auto t0 = std::chrono::steady_clock::now();
        lv_refr_now(disp);
        const long ms = (long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        printf("  %-14s %ld ms\n", what, ms);
        outsideClean(what);
    };

    Flow real;
    real.senders = {"Auburn W6EK", "Roseville North", "mcnsx-mobile", "Citrus Heights \xF0\x9F\x93\xA1", "Fair Oaks Base",
                    "Carmichael", "Rancho Cordova"};
    real.carriers = {"BLUFFS_G3_OH", "Arden Solar Rptr", "Folsom Lake Rptr", "Direct"};
    real.links = {{0, 0, 412}, {0, 2, 96},  {1, 0, 233}, {1, 1, 150}, {2, 3, 288}, {2, 0, 41}, {3, 1, 177},
                  {3, 0, 52},  {4, 2, 140}, {4, 3, 36},  {5, 1, 98},  {5, 0, 30}, {6, 2, 71},  {6, 1, 12}};
    run(real, "realistic");
    if (const char *p = getenv("INS_PNG"))
        savePpm(p);

    // the same data again: no redraw
    const int before = draws;
    chart.set(real);
    lv_refr_now(disp);
    if (draws != before) {
        printf("set() with the same data redrew\n");
        fails++;
    }
    Flow moved = real;
    moved.links[0].packets++;
    chart.set(moved);
    lv_refr_now(disp);
    if (draws == before) {
        printf("set() with new data didn't redraw\n");
        fails++;
    }

    // names are cleaned in set(): a character no font can draw is left out (no hollow box), so a name that differs
    // only by one is the same picture (no redraw), and one with nothing drawable left reads "(unnamed)"
    {
        Flow a = moved, b = moved;
        a.senders[0] += " \xE4\xB8\x80";      // U+4E00: in none of the dashboard's fonts
        a.carriers[0] = "\xE4\xB8\x80\xE4\xB8\x81"; // nothing drawable
        b.carriers[0] = "";
        chart.set(a);
        lv_refr_now(disp);
        const int n = draws;
        chart.set(b);
        lv_refr_now(disp);
        if (draws != n) {
            printf("names the font can't draw weren't cleaned the same way\n");
            fails++;
        }
        chart.set(real);
        lv_refr_now(disp);
    }

    run(Flow{}, "empty");
    Flow noLinks = real;
    noLinks.links.clear();
    run(noLinks, "no links");

    Flow one;
    one.senders = {"solo"};
    one.carriers = {"Direct"};
    one.links = {{0, 0, 1}};
    run(one, "one sender");

    // more than the chart draws, every count at the top of uint32
    Flow big;
    for (int i = 0; i < 50; i++)
        big.senders.push_back("sender " + std::to_string(i));
    for (int j = 0; j < 20; j++)
        big.carriers.push_back(j == 19 ? "Direct" : "rptr " + std::to_string(j));
    for (int i = 0; i < 50; i++)
        for (int j = 0; j < 20; j++)
            big.links.push_back({i, j, UINT32_MAX});
    run(big, "huge");
    if (const char *p = getenv("INS_PNG_HUGE"))
        savePpm(p);

    // bad indexes, zero packets, repeated links
    Flow bad = real;
    bad.links = {{-1, 0, 5}, {0, -1, 5}, {7, 0, 5}, {0, 4, 5}, {INT32_MIN, INT32_MAX, UINT32_MAX}, {100000, 3, 9},
                 {0, 0, 0}, {1, 1, 0}, {2, 2, 3}, {2, 2, 3}, {2, 2, UINT32_MAX}, {3, 3, 1}};
    run(bad, "bad indexes");
    Flow allBad = real;
    allBad.links = {{-1, 0, 5}, {0, 99, 5}, {1, 1, 0}};
    run(allBad, "all bad");

    // hostile names: 10 KB of junk, invalid UTF-8, control characters, a cut emoji, only emoji, empty
    Flow h;
    std::string junk(10240, '\0');
    for (size_t i = 0; i < junk.size(); i++)
        junk[i] = (char)(i * 131 + 7);
    h.senders = {junk, "\xFF\xFE\xC0\x80\xED\xA0\x80 bad utf8", "line\nbreak\r\ttab\x1b[31m", "\xF0\x9F\x93",
                 std::string(40, '\xF0') + "\x9F", "\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1", "",
                 std::string(10240, 'W'), "%s%n%x", "\xE2\x80\xAE right-to-left"};
    h.carriers = {junk, std::string(10240, 'M'), "", "\x7f\x01\x02", "Direct"};
    for (int i = 0; i < 10; i++)
        for (int j = 0; j < 5; j++)
            h.links.push_back({i, j, (uint32_t)(1 + i * 7 + j * 1000)});
    run(h, "hostile names");
    if (const char *p = getenv("INS_PNG_HOSTILE"))
        savePpm(p);

    // a tiny chart and an odd scale: still no drawing outside
    {
        FlowChart tiny;
        Style s2 = st;
        s2.scale = 9999;
        lv_obj_t *t = tiny.create(scr, 3, 2, s2);
        lv_obj_set_pos(t, 5, 5);
        tiny.set(real);
        Style s3 = st;
        s3.scale = -5;
        s3.small = s3.body = s3.head = nullptr;
        FlowChart odd;
        lv_obj_t *t2 = odd.create(scr, 200, 60, s3);
        lv_obj_set_pos(t2, 1700, 1010);
        odd.set(h);
        lv_obj_invalidate(scr);
        lv_refr_now(disp);
        for (int y = 0; y < DH; y++)
            for (int x = 0; x < DW; x++) {
                const bool in = (x >= OX && x < OX + CW && y >= OY && y < OY + CH) || (x >= 5 && x < 8 && y >= 5 && y < 7) ||
                                (x >= 1700 && x < 1900 && y >= 1010 && y < 1070);
                if (!in && fb[y * DW + x] != cardPx) {
                    printf("small charts drew outside at %d,%d\n", x, y);
                    fails++;
                    y = DH;
                    break;
                }
            }
        lv_obj_delete(t);
        lv_obj_delete(t2);
        if (tiny.obj() || odd.obj()) {
            printf("a deleted object still held\n");
            fails++;
        }
        tiny.set(h); // its object is gone: nothing to touch
        lv_refr_now(disp);
    }
    { // a chart gone before its object: the object no longer calls into it
        lv_obj_t *keep;
        {
            FlowChart gone;
            keep = gone.create(scr, 300, 200, st);
            gone.set(real);
        }
        lv_obj_invalidate(keep);
        lv_refr_now(disp);
        lv_obj_delete(keep);
        lv_refr_now(disp);
    }

    { // create() again on the same chart (the dashboard rebuilds its screen), then the old object is deleted: the
      // chart keeps its new object and still draws there
        lv_obj_t *box = lv_obj_create(scr);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, 600, 300);
        FlowChart again;
        lv_obj_t *first = again.create(box, 600, 300, st);
        again.set(real);
        lv_refr_now(disp);
        lv_obj_t *second = again.create(scr, 600, 300, st);
        lv_obj_set_pos(second, OX, OY);
        int drawn = 0;
        lv_obj_add_event_cb(second, [](lv_event_t *e) { (*(int *)lv_event_get_user_data(e))++; }, LV_EVENT_DRAW_MAIN, &drawn);
        lv_obj_delete(box); // the old object (with its parent) goes after the new one is made, as in build()
        if (again.obj() != second) {
            printf("deleting the old object dropped the new one\n");
            fails++;
        }
        again.set(moved);
        lv_refr_now(disp);
        if (!drawn || fb[(OY + 150) * DW + OX + 300] == cardPx) {
            printf("the chart didn't draw on its new object\n");
            fails++;
        }
        (void)first;
        lv_obj_delete(second);
        if (again.obj()) {
            printf("a deleted object still held\n");
            fails++;
        }
    }
    { // made twice, then the chart is gone while its OLD object lives on: redrawing that object must not reach the
      // freed chart (ASan would catch it)
        lv_obj_t *old;
        {
            FlowChart twice;
            old = twice.create(scr, 400, 200, st);
            twice.set(real);
            lv_refr_now(disp);
            lv_obj_t *fresh = twice.create(scr, 400, 200, st);
            lv_obj_set_pos(fresh, 700, 500);
            lv_obj_set_user_data(old, fresh);
        }
        lv_obj_invalidate(old);
        lv_refr_now(disp);
        lv_obj_t *fresh = (lv_obj_t *)lv_obj_get_user_data(old);
        lv_obj_invalidate(fresh);
        lv_refr_now(disp);
        lv_obj_delete(fresh);
        lv_obj_delete(old);
        lv_refr_now(disp);
    }
    { // the size the dashboard gives it on a 1080p TV, ten senders (some with a packet or two): the names keep their
      // own rows. INS_PNG_TV=path writes it
        Flow tv;
        tv.senders = {"Hilltop Base", "Orangevale Port", "Auburn W6EK", "Folsom Ridge Rptr", "SacMesh Room",
                      "Roseville North", "Citrus Heights", "Fair Oaks", "BD6E sacmesh", "Others"};
        tv.carriers = {"BD6E sacmesh", "Folsom Ridge Rptr", "Auburn W6EK", "Other repeaters", "Direct"};
        const uint32_t n[10] = {351, 322, 320, 320, 317, 90, 40, 12, 8, 1};
        for (int i = 0; i < 10; i++)
            for (int j = 0; j < 5; j++)
                if ((i + j) % 3 || j == 4)
                    tv.links.push_back({i, j, n[i] / 3 + 1});
        const int TX = 40, TY = 90, TW = 1840, TH = 376;
        lv_obj_set_pos(o, TX, TY);
        lv_obj_set_size(o, TW, TH);
        // the names' column (left of the sender bars): each label a run of inked rows of its own, and the closest two
        // at least minGap blank rows apart (names that only just miss each other read as one). INS_GAPS=1 prints them
        auto nameRows = [&]() {
            const int x2 = TX + TW * 22 / 100 - 16; // the sender bars' left edge, less the labels' margin
            int runs = 0, gap = 1 << 20, blank = 1 << 20;
            for (int y = TY + 20 + 16; y < TY + TH; y++) { // under the column head (small line + 8 units)
                bool ink = false;
                for (int x = TX; x < x2 && !ink; x++)
                    ink = fb[y * DW + x] != cardPx;
                if (ink && blank) {
                    if (runs)
                        gap = std::min(gap, blank);
                    runs++;
                }
                blank = ink ? 0 : blank + 1;
            }
            return std::make_pair(runs, gap);
        };
        auto tvFrame = [&](const Flow &f, const char *env, int names, int minGap) {
            chart.set(f);
            lv_refr_now(disp);
            if (const char *p = getenv(env))
                savePpm(p);
            const auto r = nameRows();
            if (getenv("INS_GAPS"))
                printf("  %s: %d name rows, closest %d px apart\n", env, r.first, r.second);
            if (r.first != names || r.second < minGap) {
                printf("tv size: %d name rows of %d, closest %d px apart\n", r.first, names, r.second);
                fails++;
            }
            for (int y = 0; y < DH; y++)
                for (int x = 0; x < DW; x++)
                    if (!(x >= TX && x < TX + TW && y >= TY && y < TY + TH) && fb[y * DW + x] != cardPx) {
                        printf("tv size: drew outside at %d,%d\n", x, y);
                        fails++;
                        y = DH;
                        break;
                    }
        };
        // six senders as the page showed them: five busy ones and one with 8 packets, whose small bar sits right
        // under the busy one before it (its label must keep a gap). INS_PNG_TV6=path writes it
        Flow six;
        six.senders = {"Hilltop Base", "Orangevale Port", "Folsom Ridge Rptr", "Auburn W6EK", "SacMesh Room", "BD6E sacmesh"};
        six.carriers = tv.carriers;
        const uint32_t n6[6] = {344, 334, 319, 317, 313, 8};
        for (int i = 0; i < 6; i++)
            for (int j = 0; j < 5; j++)
                if ((i + j) % 3 || j == 4)
                    six.links.push_back({i, j, n6[i] / 3 + 1});
        tvFrame(six, "INS_PNG_TV6", 6, 18); // the body font, with room to spare
        // ten senders, the last four with a packet each
        Flow ones = tv;
        ones.links.clear();
        const uint32_t n1[10] = {351, 322, 320, 320, 317, 90, 1, 1, 1, 1};
        for (int i = 0; i < 10; i++)
            ones.links.push_back({i, i % 5, n1[i]});
        tvFrame(ones, "INS_PNG_TV1", 10, 12); // the small font, the column full
        tvFrame(tv, "INS_PNG_TV", 10, 12);
        // the cost of a full redraw at this size and at the big one: INS_BENCH=n times each (build with -O2 and no
        // sanitizers for numbers that mean anything)
        if (const char *b = getenv("INS_BENCH")) {
            const int n = std::max(1, atoi(b));
            for (int pass = 0; pass < 2; pass++) {
                const auto t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < n; i++) {
                    lv_obj_invalidate(o);
                    lv_refr_now(disp);
                }
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                printf("  bench %dx%d: %.2f ms a redraw\n", pass ? CW : TW, pass ? CH : TH, ms / n);
                lv_obj_set_pos(o, OX, OY);
                lv_obj_set_size(o, CW, CH);
                lv_refr_now(disp);
            }
        }
        lv_obj_set_pos(o, OX, OY);
        lv_obj_set_size(o, CW, CH);
    }

    { // data handed in before create() keeps its emoji (checked against the real font at create()), and the same
      // data again afterwards asks for no redraw
        FlowChart early;
        Flow e;
        e.senders = {"Roof \xF0\x9F\x93\xA1", "\x01\x02"};
        e.carriers = {"Direct"};
        e.links = {{0, 0, 5}, {1, 0, 2}};
        early.set(e);
        lv_obj_t *eo = early.create(scr, 600, 200, st);
        lv_refr_now(disp);
        int ed = 0;
        lv_obj_add_event_cb(eo, [](lv_event_t *ev) { (*(int *)lv_event_get_user_data(ev))++; }, LV_EVENT_DRAW_MAIN, &ed);
        early.set(e);
        lv_refr_now(disp);
        if (ed) {
            printf("data set before create() changed when set again (an emoji dropped?)\n");
            fails++;
        }
        lv_obj_delete(eo);
    }

    if (fails)
        printf("ins flow tests: %d FAILED\n", fails);
    else
        printf("ins flow tests: ok\n");
    return fails ? 1 : 0;
}
