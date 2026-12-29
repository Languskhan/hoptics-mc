// Insights heat map: draws any data (empty, one row, too many rows, huge counts, any clock hour, hostile names) without
// a sanitizer report, never paints outside its object, and skips the redraw when set() is handed the same data.
// INS_PNG=1 also writes pictures (/tmp/ins_heat*.ppm) for a look; INS_PNG_TV=1 the dashboard's size. MIT licence.
#include "zero_insights.h"
#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

LV_FONT_DECLARE(hx_emoji_18)
LV_FONT_DECLARE(hx_emoji_24)

namespace
{
constexpr int DW = 1920, DH = 1080, CX = 110, CY = 90, CW = 1700, CH = 900;
uint16_t fb[DW * DH];
const uint16_t kOutside = 0xF81F; // magenta: anything else outside the chart is a spill
int draws = 0;
int fails = 0;

void check(bool ok, const char *what)
{
    if (!ok) {
        printf("FAIL: %s\n", what);
        fails++;
    }
}

// nothing outside the chart's box changed from the screen's colour
bool noSpill()
{
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++)
            if ((x < CX || x >= CX + CW || y < CY || y >= CY + CH) && fb[y * DW + x] != kOutside)
                return false;
    return true;
}

void redraw(const char *what)
{
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(nullptr);
    check(noSpill(), what);
}

hz::ins::HeatRow row(const char *name, uint32_t base, int quietFrom = -1, int quietTo = -1)
{
    hz::ins::HeatRow r;
    r.name = name;
    for (int i = 0; i < 24; i++) {
        uint32_t v = base + (uint32_t)((i * 7 + base) % 11) * base / 6;
        if (i >= quietFrom && i <= quietTo)
            v = 0;
        r.hours[(size_t)i] = v;
    }
    return r;
}

hz::ins::Heat realistic()
{
    hz::ins::Heat h;
    h.nowHour = 17;
    h.rows.push_back(row("BLUFFS_G3_OH", 420));
    h.rows.push_back(row("Arden Solar Rptr", 260));
    h.rows.push_back(row("Auburn W6EK", 180, 13, 17)); // silent for 5 hours (hours 13..17 of the 24)
    h.rows.push_back(row("Folsom Lake Hill", 140));
    h.rows.push_back(row("Roseville RPT \xF0\x9F\x93\xA1", 95));
    h.rows.push_back(row("Orangevale Base", 60));
    hz::ins::HeatRow m; // a mobile: only on the road at commute times (7-9 and 16-18 o'clock)
    m.name = "mcnsx-mobile";
    for (int i = 0; i < 24; i++) {
        const int hour = ((h.nowHour - (23 - i)) % 24 + 24) % 24;
        m.hours[(size_t)i] = (hour >= 7 && hour <= 8) ? 38 + hour : (hour >= 16 && hour <= 17) ? 52 - hour : 0;
    }
    h.rows.push_back(m);
    h.rows.push_back(row("Citrus Heights Node", 35));
    h.rows.push_back(row("Placerville Ridge Repeater (Hwy 50)", 22));
    h.rows.push_back(row("KO6NWN T-Deck", 9));
    h.rows.push_back(row("Sac-River-Obs", 4));
    h.rows.push_back(row("Granite Bay", 1));
    return h;
}

void writePpm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", DW, DH);
    for (int i = 0; i < DW * DH; i++) {
        const uint16_t p = fb[i];
        const unsigned char rgb[3] = {(unsigned char)((p >> 11) * 255 / 31), (unsigned char)(((p >> 5) & 63) * 255 / 63),
                                      (unsigned char)((p & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
} // namespace

int main()
{
    lv_init();
    lv_display_t *disp = lv_display_create(DW, DH);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    // 80-row strips, as the TV draws (each strip runs the draw handler again with its own clip), copied into fb
    static uint16_t strip[DW * 80];
    lv_display_set_buffers(disp, strip, nullptr, sizeof(strip), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, [](lv_display_t *dp, const lv_area_t *a, uint8_t *px) {
        const int w = a->x2 - a->x1 + 1;
        for (int y = a->y1; y <= a->y2; y++)
            memcpy(&fb[y * DW + a->x1], (const uint16_t *)px + (size_t)(y - a->y1) * w, (size_t)w * 2);
        lv_display_flush_ready(dp);
    });
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0xFF00FF), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    // the chart sits on a card, as on the Insights page
    lv_obj_t *card = lv_obj_create(scr);
    lv_obj_remove_style_all(card);
    lv_obj_set_pos(card, CX, CY);
    lv_obj_set_size(card, CW, CH);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x131B24), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);

    hz::ins::Style s;
    s.small = &hx_emoji_18;
    s.body = &hx_emoji_24;
    s.head = &hx_emoji_24;
    s.bg = lv_color_hex(0x0A0F14);
    s.card = lv_color_hex(0x131B24);
    s.line = lv_color_hex(0x243141);
    s.text = lv_color_hex(0xE6EDF3);
    s.muted = lv_color_hex(0x8695A5);
    s.cyan = lv_color_hex(0x22D3EE);
    s.green = lv_color_hex(0x34D399);
    s.blue = lv_color_hex(0x60A5FA);
    s.violet = lv_color_hex(0xA78BFA);
    s.amber = lv_color_hex(0xFBBF24);
    s.red = lv_color_hex(0xF87171);
    s.scale = 2;

    hz::ins::HeatChart chart;
    lv_obj_t *o = chart.create(card, CW, CH, s);
    check(o && chart.obj() == o, "create");
    lv_obj_add_event_cb(o, [](lv_event_t *) { draws++; }, LV_EVENT_DRAW_MAIN, nullptr);

    // empty, then realistic
    redraw("empty");
    hz::ins::Heat h = realistic();
    chart.set(h);
    redraw("realistic");

    // the same data again: no redraw asked for
    lv_refr_now(nullptr);
    const int before = draws;
    chart.set(realistic());
    lv_refr_now(nullptr);
    check(draws == before, "identical data invalidated the chart");
    h.rows[0].hours[5]++;
    chart.set(h);
    lv_refr_now(nullptr);
    check(draws > before, "changed data did not redraw");

    // which way the hours run and the colour scale: one row, silent except this hour ([23]) at the top of the scale and
    // a quieter hour 23 hours ago ([0]). The busiest cell is the lightest step, at the right; nothing heard is the
    // faint first step, still unlike the card; the old hour sits left of every silent cell
    {
        hz::ins::Heat dir;
        hz::ins::HeatRow r;
        r.name = "dir";
        r.hours[23] = 100;
        r.hours[0] = 4;
        dir.rows.push_back(r);
        chart.set(dir);
        redraw("direction");
        // the colours: the top step, the silent step, and step 2 (4 of 100: the square root puts it at 0.2, step 2)
        const uint16_t top = lv_color_to_u16(lv_color_hex(0xB4EEF0)), none = lv_color_to_u16(lv_color_hex(0x1A2734)),
                       old = lv_color_to_u16(lv_color_hex(0x11505F)), cardPx = lv_color_to_u16(lv_color_hex(0x131B24));
        // one line through the row's cells (the key under the grid has the same colours, so it's left out): a few
        // pixels below the first pixel of the top colour, clear of the rounded corners
        int line = -1;
        for (int y = CY; y < CY + CH && line < 0; y++)
            for (int x = CX; x < CX + CW; x++)
                if (fb[y * DW + x] == top) {
                    line = y + 6;
                    break;
                }
        int topMin = DW, noneMin = DW, noneMax = -1, oldMax = -1;
        for (int y = std::max(line, CY); y == line; y++)
            for (int x = CX; x < CX + CW; x++) {
                const uint16_t p = fb[y * DW + x];
                if (p == top)
                    topMin = std::min(topMin, x);
                else if (p == none)
                    noneMin = std::min(noneMin, x), noneMax = std::max(noneMax, x);
                else if (p == old)
                    oldMax = std::max(oldMax, x);
            }
        check(topMin < DW && noneMax >= 0, "the busiest and silent hours have their colours");
        check(none != cardPx, "a silent hour looks like the card");
        check(topMin > noneMax, "this hour isn't the rightmost cell");
        check(oldMax >= 0 && oldMax < noneMin, "23 hours ago isn't the leftmost cell");
    }

    // one row
    hz::ins::Heat one;
    one.rows.push_back(row("solo", 3));
    chart.set(one);
    redraw("one row");

    // 40 rows (only kHeatRows drawn)
    hz::ins::Heat many;
    for (int i = 0; i < 40; i++)
        many.rows.push_back(row(("node " + std::to_string(i)).c_str(), (uint32_t)(40 - i)));
    chart.set(many);
    redraw("40 rows");

    // all-zero rows
    hz::ins::Heat zero;
    for (int i = 0; i < 5; i++)
        zero.rows.push_back(row("quiet", 0));
    chart.set(zero);
    redraw("all zero");

    // UINT32_MAX everywhere (the 24 h sum overflows 32 bits)
    hz::ins::Heat huge;
    for (int i = 0; i < 12; i++) {
        hz::ins::HeatRow r;
        r.name = "max";
        r.hours.fill(UINT32_MAX);
        huge.rows.push_back(r);
    }
    chart.set(huge);
    redraw("UINT32_MAX");

    // hostile clock hours
    for (int nh : {-7, 24, INT_MAX, INT_MIN, -1, 9999}) {
        h.nowHour = nh;
        chart.set(h);
        redraw("nowHour");
    }

    // hostile names: 10 KB, invalid UTF-8, control characters, emoji, a lone lead byte at the end, empty
    hz::ins::Heat bad = realistic();
    bad.rows[0].name = std::string(10240, 'W');
    bad.rows[1].name = "\xFF\xFE\xC0\x80\xED\xA0\x80 broken \xE2\x82";
    bad.rows[2].name = "tab\there\nnew\rline\x1B[31mred\x7F";
    bad.rows[3].name = std::string(300, '\xF0');
    bad.rows[4].name = "\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1"
                       "\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1";
    bad.rows[5].name = "";
    bad.rows[6].name = std::string("nul\0inside", 10);
    bad.rows[7].name = "\xF0\x9F";
    std::string mixed;
    for (int i = 0; i < 4000; i++)
        mixed += (char)(i * 37 + 11);
    bad.rows[8].name = mixed;
    bad.rows[9].name = "\xE2\x96\xA4" "BD6E sacmesh"; // U+25A4, which no font here has: dropped, not a hollow box
    bad.rows[10].name = "\xE4\xB8\xAD\xE6\x96\x87  "; // nothing drawable (CJK): "(unnamed)"
    chart.set(bad);
    redraw("hostile names");
    if (getenv("INS_PNG"))
        writePpm("/tmp/ins_heat_hostile.ppm");
    { // names are cleaned in set(): the same hostile data again must still skip the redraw
        const int b0 = draws;
        chart.set(bad);
        lv_refr_now(nullptr);
        check(draws == b0, "identical hostile names invalidated the chart");
        // and they were cleaned as promised: the same rows with the names as they should come out are the same data
        // (no redraw). Row 4's emoji, which the font has, stay as they are
        hz::ins::Heat want = bad;
        want.rows[9].name = "BD6E sacmesh";
        want.rows[10].name = "(unnamed)";
        want.rows[5].name = "(unnamed)";
        chart.set(want);
        lv_refr_now(nullptr);
        check(draws == b0, "names not cleaned as promised (a missing glyph kept, an emoji dropped, or no (unnamed))");
    }

    // a tiny chart, and a narrow one: no division by zero, nothing outside
    {
        hz::ins::HeatChart tiny, narrow;
        tiny.create(card, 3, 2, s);
        tiny.set(bad);
        narrow.create(card, 140, 60, s);
        narrow.set(many);
        redraw("tiny charts");
        lv_obj_delete(tiny.obj()); // the objects go before the charts that draw them
        lv_obj_delete(narrow.obj());
    }

    // the chart's object deleted first, then set(): no use of the freed object
    {
        hz::ins::HeatChart gone;
        lv_obj_t *g = gone.create(card, 100, 100, s);
        lv_obj_delete(g);
        gone.set(h);
        check(gone.obj() == nullptr, "obj() after delete");
    }

    // made again on the same chart (the dashboard's new layout): the new object is made, then the old one deleted.
    // The chart keeps drawing on the new object, and the old one no longer draws it
    {
        hz::ins::HeatChart again;
        lv_obj_t *old = again.create(card, 300, 200, s);
        again.set(h);
        lv_obj_t *fresh = again.create(card, 400, 220, s);
        lv_obj_delete(old);
        check(again.obj() == fresh, "re-create: deleting the old object forgot the new one");
        int freshDraws = 0;
        lv_obj_add_event_cb(fresh, [](lv_event_t *e) { (*(int *)lv_event_get_user_data(e))++; }, LV_EVENT_DRAW_MAIN,
                            &freshDraws);
        hz::ins::Heat h2 = h;
        h2.rows[0].hours[0]++;
        again.set(h2);
        lv_refr_now(nullptr);
        check(freshDraws > 0, "re-create: set() did not redraw the new object");
        lv_obj_delete(fresh);
        check(again.obj() == nullptr, "re-create: obj() after deleting the new object");
        // the other order: the old object outlives the remake and is deleted after the chart is gone
        hz::ins::HeatChart *c2 = new hz::ins::HeatChart;
        lv_obj_t *keep = c2->create(card, 100, 100, s);
        c2->create(card, 100, 100, s);
        delete c2;
        lv_obj_invalidate(keep);
        lv_refr_now(nullptr); // ASan: the old object must not call into the freed chart
        lv_obj_delete(keep);
        redraw("re-create");
    }

    { // the size the dashboard gives it at 1080p (about 1040-1072 x 340-416): INS_PNG_TV writes both
        lv_obj_set_size(o, 1040, 340);
        chart.set(realistic());
        redraw("tv size");
        if (getenv("INS_PNG_TV"))
            writePpm("/tmp/ins_heat_tv1.ppm");
        lv_obj_set_size(o, 1072, 416);
        redraw("tv size 2");
        if (getenv("INS_PNG_TV"))
            writePpm("/tmp/ins_heat_tv2.ppm");
        lv_obj_set_size(o, CW, CH);
    }

    if (getenv("INS_PNG")) {
        chart.set(realistic());
        redraw("picture");
        writePpm("/tmp/ins_heat.ppm");
        hz::ins::Heat e;
        chart.set(e);
        redraw("picture empty");
        writePpm("/tmp/ins_heat_empty.ppm");
    }

    if (fails) {
        printf("ins heat tests: %d FAILED\n", fails);
        return 1;
    }
    printf("ins heat tests: ok\n");
    return 0;
}
