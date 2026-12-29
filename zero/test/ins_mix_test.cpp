// Insights "mix and limits": the donut, its legend and the bullet graphs draw any data safely (empty, huge counts, 50
// slices, broken ranges, INT_MIN / INT_MAX values, hostile names), never outside the chart's box, and set() with the
// same data asks for no redraw. INS_PNG=1 writes pictures (/tmp/ins_mix*.ppm) for a look. MIT licence.
#include "zero_insights.h"
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

LV_FONT_DECLARE(hx_emoji_18)
LV_FONT_DECLARE(hx_emoji_24)

using namespace hz::ins;

namespace
{
constexpr int DW = 1920, DH = 1080, OX = 60, OY = 80, CW = 976, CH = 400; // the card's size at 1080p
uint16_t fb[DW * DH];
int draws = 0, fails = 0;
uint16_t cardPx = 0;

void check(bool ok, const char *what)
{
    if (!ok) {
        printf("FAIL: %s\n", what);
        fails++;
    }
}

void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const int w = a->x2 - a->x1 + 1;
    for (int y = a->y1; y <= a->y2; y++)
        memcpy(&fb[y * DW + a->x1], (const uint16_t *)px + (size_t)(y - a->y1) * w, (size_t)w * 2);
    lv_display_flush_ready(d);
}

void savePpm(const char *path, int x0, int y0, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = y0; y < y0 + h; y++)
        for (int x = x0; x < x0 + w; x++) {
            const uint16_t v = fb[y * DW + x];
            const unsigned char rgb[3] = {(unsigned char)((v >> 11) * 255 / 31), (unsigned char)(((v >> 5) & 63) * 255 / 63),
                                          (unsigned char)((v & 31) * 255 / 31)};
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

// every pixel outside the chart's box still the card's colour
void outsideClean(const char *what)
{
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++)
            if ((x < OX || x >= OX + CW || y < OY || y >= OY + CH) && fb[y * DW + x] != cardPx) {
                printf("FAIL: %s: drew outside the chart at %d,%d\n", what, x, y);
                fails++;
                return;
            }
}

Gauge gauge(const char *label, const char *unit, int v, int lo, int hi, int mark, const char *ml, const char *note)
{
    Gauge g;
    g.label = label, g.unit = unit, g.value10 = v, g.lo10 = lo, g.hi10 = hi, g.mark10 = mark, g.markLabel = ml;
    g.note = note, g.have = true;
    return g;
}

Mix realistic()
{
    Mix m;
    m.windowS = 86400;
    m.slices = {{"Adverts", 612}, {"Text", 288}, {"Acks", 151}, {"Path", 97}, {"Trace", 41}, {"Requests", 30}, {"Other", 21}};
    m.gauges = {gauge("Channel busy", "%", 185, 0, 1000, 250, "busy above 25%", "Your radio's share of the air: fine."),
                gauge("Noise floor", " dBm", -1084, -1300, -800, -1120, "your usual -112",
                      "4 dB above your usual: something nearby is noisy."),
                gauge("Airtime used", "%", 32, 0, 100, 100, "the 10% duty limit", "Well under the limit.")};
    return m;
}
} // namespace

int main()
{
    lv_init();
    lv_display_t *disp = lv_display_create(DW, DH);
    static uint16_t buf[DW * 80]; // the TV's 80-row strips: the draw handler runs once per strip, each with its clip
    lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush);
    const lv_color_t card = lv_color_hex(0x131B24);
    cardPx = lv_color_to_u16(card);
    lv_obj_t *scr = lv_screen_active();
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_color(scr, card, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    Style st;
    st.small = &hx_emoji_18, st.body = &hx_emoji_24, st.head = &lv_font_montserrat_32;
    st.bg = lv_color_hex(0x0A0F14), st.card = card, st.line = lv_color_hex(0x243141);
    st.text = lv_color_hex(0xE6EDF3), st.muted = lv_color_hex(0x8695A5), st.cyan = lv_color_hex(0x22D3EE);
    st.green = lv_color_hex(0x34D399), st.blue = lv_color_hex(0x60A5FA), st.violet = lv_color_hex(0xA78BFA);
    st.amber = lv_color_hex(0xFBBF24), st.red = lv_color_hex(0xF87171);
    st.scale = 2;

    MixChart chart;
    lv_obj_t *o = chart.create(scr, CW, CH, st);
    lv_obj_set_pos(o, OX, OY);
    check(chart.obj() == o && !lv_obj_is_clickable(o) && !lv_obj_is_scrollable(o), "create: the object and its flags");
    lv_obj_add_event_cb(o, [](lv_event_t *) { draws++; }, LV_EVENT_DRAW_MAIN, nullptr);
    int shot = 0;
    auto run = [&](const Mix &m, const char *what) {
        chart.set(m);
        lv_obj_invalidate(scr);
        lv_refr_now(disp);
        outsideClean(what);
        if (getenv("INS_PNG")) {
            char p[64];
            snprintf(p, sizeof p, "/tmp/ins_mix_%d.ppm", shot);
            savePpm(p, OX, OY, CW, CH);
        }
        shot++;
    };

    run(realistic(), "realistic");
    if (getenv("INS_PNG"))
        savePpm("/tmp/ins_mix.ppm", OX, OY, CW, CH);

    // the same data again: no redraw; a change: a redraw
    {
        lv_refr_now(disp);
        const int before = draws;
        chart.set(realistic());
        lv_refr_now(disp);
        check(draws == before, "identical data redrew");
        Mix m = realistic();
        m.gauges[1].value10++;
        chart.set(m);
        lv_refr_now(disp);
        check(draws > before, "changed data didn't redraw");
    }

    // the Radio view at the TV's size: long type names (the legend must have room for them), the transmit time not
    // known yet, the noise floor with no usual yet (no mark, its label says why) and a note too long for one line
    Mix tv;
    tv.windowS = 86400;
    tv.slices = {{"Adverts", 352}, {"Acks", 333}, {"Direct messages", 323}, {"Channel messages", 316},
                 {"Path replies", 313}, {"Meshtastic", 242}, {"Other", 651}};
    {
        Gauge tx = gauge("Your transmit time", "%", 0, 0, 100, 100, "", "");
        tx.have = false;
        Gauge nf = gauge("Noise floor", " dBm", -1040, -1300, -800, 0, "usual: after 30 min",
                         "lower is quieter; it takes half an hour of readings to learn your usual level here");
        nf.haveMark = false;
        tv.gauges = {tx, nf, gauge("Packets, last 60 min", "", 2420, 0, 6000, 1010, "usual 101 an hour",
                                   "both radios; the usual is over 23 h")};
    }
    run(tv, "the TV's radio view");
    if (getenv("INS_PNG"))
        savePpm("/tmp/ins_mix_tv.ppm", OX, OY, CW, CH);

    // the reference mark: drawn across the bar when there is one, none at all when haveMark is false (only its label)
    {
        const uint16_t cyanPx = lv_color_to_u16(st.cyan), textPx = lv_color_to_u16(st.text);
        auto markPixels = [&]() { // st.text pixels in the rows of the right half that the cyan value bar fills
            int marks = 0, barRows = 0;
            for (int y = OY; y < OY + CH; y++) {
                int cyan = 0, txt = 0;
                for (int x = OX + CW / 2; x < OX + CW; x++)
                    cyan += fb[y * DW + x] == cyanPx, txt += fb[y * DW + x] == textPx;
                if (cyan >= 20)
                    barRows++, marks += txt;
            }
            return barRows ? marks : -1;
        };
        Mix m;
        m.slices = {{"Adverts", 10}};
        m.gauges = {gauge("Noise floor", " dBm", -1040, -1300, -800, -1120, "your usual -112", "")};
        run(m, "a mark");
        const int with = markPixels();
        m.gauges[0].haveMark = false;
        m.gauges[0].markLabel = "usual: after 30 min";
        run(m, "no mark yet");
        const int without = markPixels();
        if (with <= 0 || without != 0) {
            printf("FAIL: the mark: %d pixels with one, %d without\n", with, without);
            fails++;
        }
    }

    // the fullest stack the card gets: three known gauges, each with a note too long for one line (two-line notes
    // would overflow 400 px, so they go back to one line each), then three not known yet with long notes. Every
    // gauge is still drawn: three value bars, in three separate bands of rows
    {
        const uint16_t cyanPx = lv_color_to_u16(st.cyan);
        auto bars = [&]() {
            int runs = 0;
            bool in = false;
            for (int y = OY; y < OY + CH; y++) {
                int cyan = 0;
                for (int x = OX + CW / 2; x < OX + CW; x++)
                    cyan += fb[y * DW + x] == cyanPx;
                if (cyan >= 20 && !in)
                    runs++;
                in = cyan >= 20;
            }
            return runs;
        };
        const char *longNote = "a note long enough that it can never fit on one line of the gauges' half of the card";
        Mix m = tv;
        m.gauges = {gauge("Your transmit time", "%", 42, 0, 100, 100, "the 10% limit", longNote),
                    gauge("Noise floor", " dBm", -1040, -1300, -800, -1120, "your usual -112", longNote),
                    gauge("Time receiving", "%", 310, 0, 1000, 500, "usual 25%", longNote)};
        run(m, "three gauges, long notes");
        const int known = bars();
        for (Gauge &g : m.gauges)
            g.have = false;
        run(m, "three not known yet");
        if (known != 3) {
            printf("FAIL: three known gauges with long notes: %d bars drawn\n", known);
            fails++;
        }
    }

    run(Mix{}, "empty"); // "Nothing to show yet."
    {
        Mix m;
        m.gauges = {gauge("Channel busy", "%", 100, 0, 1000, 250, "busy above 25%", "fine")};
        m.gauges[0].have = false;
        run(m, "nothing known"); // still nothing to show
        m.gauges[0].have = true;
        run(m, "gauges only"); // an empty ring, one gauge
    }
    {
        Mix m = realistic();
        m.gauges.clear();
        m.slices = {{"Adverts", 5}};
        run(m, "one slice, no gauges");
    }
    {
        // huge counts (the total past 32 bits), 50 slices (the rest folded into "Other"), zero slices, a sliver
        Mix m;
        m.windowS = UINT64_MAX;
        for (int i = 0; i < 50; i++)
            m.slices.push_back({"Type " + std::to_string(i), i == 7 ? 0u : i == 49 ? 1u : UINT32_MAX - (uint32_t)i});
        // and gauges at the ends of int: a broken range, a value and mark far outside it, INT_MIN and INT_MAX
        m.gauges = {gauge("Reversed", "%", 50, 100, 0, 999999, "mark", "lo above hi"),
                    gauge("Empty range", "%", INT_MIN, 7, 7, INT_MAX, "mark", "lo equals hi"),
                    gauge("Far out", " dBm", INT_MAX, INT_MIN, INT_MAX, INT_MIN, "edges", "the widest range there is"),
                    gauge("Fourth", "%", 1, 0, 10, 5, "never shown", "kGauges is 3")};
        run(m, "huge");
    }
    {
        // hostile names: 10 KB, broken UTF-8, control characters, a glyph no font has, emoji, empty, "Other" twice
        Mix m = realistic();
        std::string junk(10240, '\0');
        for (size_t i = 0; i < junk.size(); i++)
            junk[i] = (char)(i * 131 + 7);
        m.slices = {{junk, 900}, {"\xFF\xFE\xC0\x80 bad", 400}, {"tab\there\nnew\x1b[31m", 300}, {"\xE2\x96\xA4", 200},
                    {"\xF0\x9F\x93\xA1 radio", 150}, {"", 100}, {"Other", 50}, {"Other", 25}, {std::string(10240, 'W'), 10}};
        m.gauges[0].label = std::string(10240, 'L');
        m.gauges[0].unit = "\x07%\xE2\x96\xA4";
        m.gauges[1].markLabel = junk;
        m.gauges[2].note = std::string(5000, '\xE2');
        run(m, "hostile names");
        // cleaned in set(): the same hostile data again asks for no redraw
        lv_refr_now(disp);
        const int before = draws;
        chart.set(m);
        lv_refr_now(disp);
        check(draws == before, "identical hostile data redrew");
    }

    // lifetimes: a tiny chart, data before create(), delete then set(), made again then the old object deleted, and
    // the chart gone while its old object lives on
    {
        MixChart tiny;
        tiny.create(scr, 3, 2, st);
        tiny.set(realistic());
        lv_obj_set_pos(tiny.obj(), OX, OY);
        Style none = st;
        none.small = none.body = none.head = nullptr; // no fonts handed in: LVGL's default stands in
        none.scale = INT_MIN;
        MixChart bare;
        Mix withEmoji = realistic();
        withEmoji.slices[0].name = "\xF0\x9F\x93\xA1 Adverts"; // in the chart's font, not in LVGL's default one
        bare.set(withEmoji); // before create(): kept
        lv_obj_t *bo = bare.create(scr, 300, 150, none);
        lv_obj_set_pos(bo, OX + 10, OY + 10);
        { // data handed in before create() keeps the emoji its font has: the same data after create() is no change
            MixChart early;
            early.set(withEmoji);
            lv_obj_t *eo = early.create(scr, 300, 150, st);
            lv_refr_now(disp);
            int ed = 0;
            lv_obj_add_event_cb(eo, [](lv_event_t *e) { (*(int *)lv_event_get_user_data(e))++; }, LV_EVENT_DRAW_MAIN, &ed);
            early.set(withEmoji);
            lv_refr_now(disp);
            check(ed == 0, "data set before create() lost a character its font has");
            lv_obj_delete(eo);
        }
        lv_obj_invalidate(scr);
        lv_refr_now(disp);
        outsideClean("tiny and bare charts");
        lv_obj_delete(tiny.obj());
        check(tiny.obj() == nullptr, "delete: obj() still set");
        tiny.set(Mix{}); // no object: nothing touched
        lv_obj_delete(bo);

        MixChart again;
        lv_obj_t *old = again.create(scr, 200, 100, st);
        again.set(realistic());
        lv_obj_t *fresh = again.create(scr, 200, 100, st);
        lv_obj_delete(old);
        check(again.obj() == fresh, "re-create: deleting the old object forgot the new one");
        int fd = 0;
        lv_obj_add_event_cb(fresh, [](lv_event_t *e) { (*(int *)lv_event_get_user_data(e))++; }, LV_EVENT_DRAW_MAIN, &fd);
        Mix m = realistic();
        m.windowS = 3600;
        again.set(m);
        lv_refr_now(disp);
        check(fd > 0, "re-create: the new object didn't redraw");
        lv_obj_delete(fresh);
        check(again.obj() == nullptr, "re-create: the new object's delete not seen");

        MixChart *gone = new MixChart;
        lv_obj_t *keep = gone->create(scr, 100, 100, st);
        gone->set(realistic());
        gone->create(scr, 100, 100, st);
        delete gone; // detaches from its second object only; the first was let go in create()
        lv_obj_invalidate(keep);
        lv_refr_now(disp); // ASan: the old object must not call into the freed chart
        lv_obj_delete(keep);
        lv_obj_invalidate(scr);
        lv_refr_now(disp);
    }

    if (fails)
        printf("ins mix tests: %d FAILED\n", fails);
    else
        printf("ins mix tests: ok\n");
    return fails ? 1 : 0;
}
