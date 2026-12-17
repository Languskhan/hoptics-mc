// Insights link-quality chart: drawn headless at TV size with real-looking, empty, huge and hostile data, under
// ASan/UBSan. INS_PNG=1 also writes the realistic frame to /tmp/ins_quality.ppm for a look; INS_DEBUG=1 prints any
// label or leader clash the placement checks find. MIT licence.
#include "zero_insights.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

LV_FONT_DECLARE(hx_emoji_18)
LV_FONT_DECLARE(hx_emoji_24)

using hz::ins::QPoint;

namespace hz
{
namespace ins
{
extern void (*qualityPlacedForTest)(int kind, int index, const lv_area_t &box); // zero_ins_quality.cpp
}
} // namespace hz
// what the chart placed in its last frame: (kind, index) -> box (kind 0 bubble, 1 zone or limit name, 2 label, 3 label
// on a leader, 4 that leader itself as the segment (x1,y1)-(x2,y2)). Every strip of a redraw reports the same, so the
// last report stands
static std::map<std::pair<int, int>, lv_area_t> placed;
static int stripDiffs = 0; // a placement that came out different in another strip of the same redraw
static bool meet(const lv_area_t &a, const lv_area_t &b)
{
    return a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2;
}
// do two segments cross or touch? Exact (integer orientation tests), not sampled: two hairlines can cross between
// pixels without sharing one, which a pixel sampling would miss
static bool segsMeet(const lv_area_t &a, const lv_area_t &b)
{
    auto side = [](int64_t px, int64_t py, int64_t qx, int64_t qy, int64_t rx, int64_t ry) {
        const int64_t v = (qx - px) * (ry - py) - (qy - py) * (rx - px);
        return (v > 0) - (v < 0);
    };
    auto on = [](const lv_area_t &s, int x, int y) { // (x, y) within s's bounding box (for a collinear point)
        return std::min(s.x1, s.x2) <= x && x <= std::max(s.x1, s.x2) && std::min(s.y1, s.y2) <= y &&
               y <= std::max(s.y1, s.y2);
    };
    const int d1 = side(b.x1, b.y1, b.x2, b.y2, a.x1, a.y1), d2 = side(b.x1, b.y1, b.x2, b.y2, a.x2, a.y2);
    const int d3 = side(a.x1, a.y1, a.x2, a.y2, b.x1, b.y1), d4 = side(a.x1, a.y1, a.x2, a.y2, b.x2, b.y2);
    return (d1 * d2 < 0 && d3 * d4 < 0) || (!d1 && on(b, a.x1, a.y1)) || (!d2 && on(b, a.x2, a.y2)) ||
           (!d3 && on(a, b.x1, b.y1)) || (!d4 && on(a, b.x2, b.y2));
}
// does segment s, (x1,y1)-(x2,y2), meet box r? Exact: an end inside r, or s crossing or touching one of r's edges.
// (Sampling it a half pixel at a time would round a leader that passes a fraction of a pixel clear of a corner onto it)
static bool segMeets(const lv_area_t &s, const lv_area_t &r)
{
    auto in = [&r](int x, int y) { return x >= r.x1 && x <= r.x2 && y >= r.y1 && y <= r.y2; };
    if (in(s.x1, s.y1) || in(s.x2, s.y2))
        return true;
    const lv_area_t edges[4] = {{r.x1, r.y1, r.x2, r.y1}, {r.x2, r.y1, r.x2, r.y2}, {r.x2, r.y2, r.x1, r.y2},
                                {r.x1, r.y2, r.x1, r.y1}};
    for (const lv_area_t &e : edges)
        if (segsMeet(s, e))
            return true;
    return false;
}
// the labels of the last frame: how many, and whether any covers another label, a bubble or a zone or limit name,
// or a leader runs through a label (not its own), a zone or limit name, or another leader
static int labelsPlaced(int &clashes)
{
    clashes = 0;
    int n = 0;
    for (const auto &l : placed) {
        if (l.first.first == 4) {
            for (const auto &o : placed) {
                const bool own = o.first.second == l.first.second;
                if ((o.first.first == 1 || ((o.first.first == 2 || o.first.first == 3) && !own)) &&
                    segMeets(l.second, o.second)) {
                    if (getenv("INS_DEBUG"))
                        printf("    leader %d (%d,%d)-(%d,%d) meets kind %d #%d [%d,%d %d,%d]\n", l.first.second, l.second.x1,
                               l.second.y1, l.second.x2, l.second.y2, o.first.first, o.first.second, o.second.x1,
                               o.second.y1, o.second.x2, o.second.y2);
                    clashes++;
                }
                if (o.first.first == 4 && o.first.second > l.first.second && segsMeet(l.second, o.second)) {
                    if (getenv("INS_DEBUG"))
                        printf("    leaders %d (%d,%d)-(%d,%d) and %d (%d,%d)-(%d,%d) cross\n", l.first.second, l.second.x1, l.second.y1, l.second.x2, l.second.y2, o.first.second, o.second.x1, o.second.y1, o.second.x2, o.second.y2);
                    clashes++;
                }
            }
            continue;
        }
        if (l.first.first < 2)
            continue;
        n++;
        for (const auto &o : placed)
            if (o.first.first != 4 && o.first != l.first && meet(l.second, o.second) && // leaders: checked above
                !(o.first.first >= 2 && o.first.second < l.first.second))
                clashes++; // (two labels counted once)
    }
    return n;
}

static constexpr int W = 1760, H = 960;
static uint16_t frame[W * H]; // the whole picture, gathered from the partial flushes
static int draws = 0;

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const uint16_t *p = (const uint16_t *)px;
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++, p++)
            if (x >= 0 && x < W && y >= 0 && y < H)
                frame[y * W + x] = *p;
    lv_display_flush_ready(d);
}

static void writePpm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        const uint16_t v = frame[i];
        const unsigned char rgb[3] = {(unsigned char)(((v >> 11) & 31) * 255 / 31),
                                      (unsigned char)(((v >> 5) & 63) * 255 / 63), (unsigned char)((v & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static QPoint pt(const char *n, int rssi, double snr, uint32_t pk, int hops, bool rep)
{
    QPoint p;
    p.name = n;
    p.rssi = rssi;
    p.snr4 = (int)(snr * 4);
    p.packets = pk;
    p.hops = hops;
    p.repeater = rep;
    return p;
}

int main()
{
    int fails = 0;
    lv_init();
    lv_display_t *disp = lv_display_create(W, H);
    static uint16_t buf[W * 40];
    lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush);
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x131B24), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    hz::ins::Style st;
    st.small = &hx_emoji_18, st.body = &hx_emoji_24, st.head = &lv_font_montserrat_32;
    st.bg = lv_color_hex(0x0A0F14), st.card = lv_color_hex(0x131B24), st.line = lv_color_hex(0x243141);
    st.text = lv_color_hex(0xE6EDF3), st.muted = lv_color_hex(0x8695A5), st.cyan = lv_color_hex(0x22D3EE);
    st.green = lv_color_hex(0x34D399), st.blue = lv_color_hex(0x60A5FA), st.violet = lv_color_hex(0xA78BFA);
    st.amber = lv_color_hex(0xFBBF24), st.red = lv_color_hex(0xF87171);
    st.scale = 2;

    hz::ins::QualityChart chart;
    lv_obj_t *o = chart.create(scr, 1700, 900, st);
    lv_obj_set_pos(o, 30, 30);
    lv_obj_add_event_cb(o, [](lv_event_t *) { draws++; }, LV_EVENT_DRAW_MAIN, nullptr);
    if (chart.obj() != o || lv_obj_is_clickable(o) || lv_obj_is_scrollable(o)) {
        printf("create: wrong object flags\n");
        fails++;
    }
    lv_refr_now(disp);

    const std::vector<QPoint> real = {
        pt("BLUFFS_G3_OH", -58, 11.5, 1840, 0, true),      pt("Orangevale Ridge", -74, 9.25, 620, 0, true),
        pt("Folsom Lake RPT", -88, 6.5, 410, 1, true),       pt("Citrus Hts", -96, 4.0, 160, 1, false),
        pt("Fair Oaks Mobile", -101, 2.25, 75, 1, false),     pt("Roseville W", -104, -1.5, 240, 1, true),
        pt("Granite Bay", -92, 7.75, 52, 0, false),           pt("Auburn W6EK", -109, -4.25, 130, 2, true),
        pt("Rancho Cordova", -112, -6.0, 38, 2, false),       pt("El Dorado Hills", -116, -8.5, 95, 2, true),
        pt("Placerville Hill", -121, -12.75, 44, 3, true),    pt("Shingle Spgs", -118, -10.5, 9, 3, false),
        pt("Elk Grove T-Deck", -124, -14.0, 4, -1, false),    pt("Sac Downtown", -99, 0.5, 310, 2, true)};
    auto frameOf = [&](const std::vector<QPoint> &v, const char *what) {
        draws = 0;
        chart.set(v);
        lv_refr_now(disp);
        if (draws == 0) {
            printf("%s: new data never redrew\n", what);
            fails++;
        }
        // nothing painted outside the chart's 1700 x 900 box at (30, 30): the screen's colour all round
        const uint16_t bg = lv_color_to_u16(lv_color_hex(0x131B24));
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                if ((x < 30 || x >= 1730 || y < 30 || y >= 930) && frame[y * W + x] != bg) {
                    printf("%s: painted outside the chart at %d,%d\n", what, x, y);
                    fails++;
                    y = H;
                    break;
                }
        static int shot = 0;
        if (getenv("INS_PNG") && shot++ > 0) { // the later frames too, numbered, for a look at the hard cases
            char path[64];
            snprintf(path, sizeof(path), "/tmp/ins_quality_%d.ppm", shot - 1);
            writePpm(path);
        }
    };

    frameOf(real, "realistic");
    if (getenv("INS_PNG"))
        writePpm("/tmp/ins_quality.ppm");

    // the spreading factor: a change moves the limit line (a redraw), the same one again doesn't, junk is clamped
    {
        auto sfDraws = [&](int v) {
            draws = 0;
            chart.setSf(v);
            lv_refr_now(disp);
            return draws;
        };
        if (sfDraws(9) == 0) {
            printf("setSf(9) never redrew\n");
            fails++;
        }
        if (getenv("INS_PNG"))
            writePpm("/tmp/ins_quality_sf9.ppm");
        if (sfDraws(9) != 0) {
            printf("setSf(9) twice redrew\n");
            fails++;
        }
        if (sfDraws(-5) == 0 || sfDraws(INT_MIN) != 0) { // both clamp to SF5: one change, then none
            printf("setSf low clamp\n");
            fails++;
        }
        if (sfDraws(INT_MAX) == 0 || sfDraws(12) != 0) { // clamps to SF12
            printf("setSf high clamp\n");
            fails++;
        }
        if (getenv("INS_PNG"))
            writePpm("/tmp/ins_quality_sf12.ppm");
        sfDraws(7);
    }

    // the same data again: no redraw
    draws = 0;
    chart.set(std::vector<QPoint>(real));
    lv_refr_now(disp);
    if (draws != 0) {
        printf("same data redrew (%d)\n", draws);
        fails++;
    }

    frameOf({}, "empty");
    {
        std::vector<QPoint> zeros(30, pt("zero", 0, 5, 10, 0, false)); // all unknown RSSI: drawn as empty
        draws = 0;
        chart.set(zeros);
        lv_refr_now(disp);
        if (draws != 0) { // the chart was already empty, so nothing changed
            printf("all-zero RSSI redrew an empty chart\n");
            fails++;
        }
    }
    {
        std::vector<QPoint> many;
        for (int i = 0; i < 200; i++)
            many.push_back(pt(("N" + std::to_string(i)).c_str(), -40 - i % 100, (i % 36) - 20, (uint32_t)(i * 37 % 500),
                              i % 6 - 1, i % 3 == 0));
        frameOf(many, "200 points");
    }
    {
        std::vector<QPoint> ext = {pt("min", INT_MIN, 0, 1, 0, false),  pt("max", INT_MAX, 0, 1, 1, true),
                                   pt("snrmin", -90, 0, 1, INT_MIN, false), pt("snrmax", -90, 0, 1, INT_MAX, true),
                                   pt("huge", -70, 0, UINT32_MAX, 2, true), pt("none", -100, 0, 0, 3, false)};
        ext[2].snr4 = INT_MIN, ext[3].snr4 = INT_MAX, ext[0].snr4 = INT_MAX, ext[1].snr4 = INT_MIN;
        frameOf(ext, "extremes");
    }
    {
        std::vector<QPoint> stack;
        for (int i = 0; i < 40; i++)
            stack.push_back(pt(("Same spot " + std::to_string(i)).c_str(), -90, 2.0, 50, i % 4, i % 2));
        frameOf(stack, "40 stacked");
    }
    {
        std::vector<QPoint> bad;
        const std::string names[] = {std::string(10240, 'Z'), std::string(10240, '\x07'), "\xF0\x9F\x9F", "\xFF\xFE\xC0\x80",
                                     "\x1b[31mred\r\n", std::string("nul\0inside", 10), "\xF0\x9F\x98\x80\xF0\x9F\x98\x80 emoji",
                                     "", std::string(5000, '\xE2'), "\xED\xA0\x80 surrogate", "\xE4\xB8\xAD\xE6\x96\x87"};
        int i = 0;
        for (const std::string &n : names) {
            QPoint p = pt("", -60 - i * 7, 10 - i * 3, (uint32_t)(i + 1), i % 5 - 1, i % 2);
            p.name = n;
            bad.push_back(p);
            i++;
        }
        frameOf(bad, "hostile names");
    }
    // a tiny chart: too small to plot, still safe
    {
        hz::ins::QualityChart tiny;
        hz::ins::Style s2 = st;
        s2.scale = INT_MAX;
        tiny.create(scr, 3, 2, s2);
        tiny.set(real);
        lv_refr_now(disp);
        lv_obj_delete(tiny.obj());
        if (tiny.obj() != nullptr) {
            printf("delete: the chart still holds its deleted object\n");
            fails++;
        }
        tiny.setSf(10); // likewise: no object, nothing touched
        tiny.set({}); // after its object is gone: a no-op, no use-after-free (ASan would stop here)
    }
    {
        // the chart gone before its object: the object never calls back into it
        auto *gone = new hz::ins::QualityChart;
        lv_obj_t *keep = gone->create(scr, 400, 300, st);
        gone->set(real);
        delete gone;
        lv_obj_invalidate(keep);
        lv_refr_now(disp);
        lv_obj_delete(keep);
    }
    // made twice, then the chart gone while its OLD object lives on: redrawing the old object must not reach the
    // freed chart (ASan stops here if it does)
    {
        auto *twice = new hz::ins::QualityChart;
        lv_obj_t *first = twice->create(scr, 400, 300, st);
        twice->set(real);
        lv_refr_now(disp);
        twice->create(scr, 400, 300, st);
        delete twice; // detaches only from the second object
        lv_obj_invalidate(first);
        lv_refr_now(disp);
        lv_obj_delete(first);
        lv_refr_now(disp);
    }

    // the axes zoom to the readings: one point, all at one spot, a clump like a real mesh, a wide spread, the very
    // ends of the range (each drawn; INS_PNG keeps them as ins_quality_zoom_N.ppm)
    {
        const std::vector<QPoint> clump = {
            pt("MT Dave V4-R8", -98, 2.5, 459, 0, false),  pt("Auburn W6EK", -95, 6.0, 454, 1, true),
            pt("SacMesh Room", -94, 3.25, 322, 0, false), pt("MT Roof Node", -97, -3.0, 417, 0, false),
            pt("Hilltop Base", -87, 0.75, 352, 1, false), pt("Folsom Ridge Rptr", -85, -4.5, 442, 1, true),
            pt("\xE2\x96\xA4" "BD6E sacmesh \xE2\x9A\xA1", -91, -8.0, 135, 2, true),   pt("Orangevale Port", -90, 1.0, 316, 0, false)};
        const std::vector<std::vector<QPoint>> cases = {
            {pt("only", -92, 4.0, 10, 0, false)},
            std::vector<QPoint>(12, pt("same", -88, -2.0, 30, 1, true)),
            clump,
            {pt("near", -45, 14.0, 900, 0, true), pt("far", -133, -24.0, 2, 3, false), pt("mid", -95, 0, 60, 1, false)},
            {pt("lo", INT_MIN, -9999, 1, 0, false), pt("hi", INT_MAX, 9999, 1, 0, false)}};
        int k = 0;
        for (const auto &c : cases) {
            frameOf(c, "zoom");
            if (getenv("INS_PNG")) {
                char path[64];
                snprintf(path, sizeof(path), "/tmp/ins_quality_zoom_%d.ppm", k);
                writePpm(path);
            }
            k++;
        }
        // the clump at the page's size: buildInsights gives the chart a 388 x 208 card, so (776 - 2 * 16) x
        // (416 - 2 * 16 - 44) = 744 x 340 px at 1080p. Nothing may be painted outside it
        hz::ins::QualityChart page;
        lv_obj_t *po = page.create(scr, 744, 340, st);
        lv_obj_set_pos(po, 30, 30);
        lv_obj_set_style_bg_color(po, lv_color_hex(0x131B24), 0);
        lv_obj_set_style_bg_opa(po, LV_OPA_COVER, 0);
        lv_obj_move_foreground(po);
        page.set(clump);
        lv_obj_set_hidden(o, true); // only the page-sized chart on the screen
        lv_obj_invalidate(scr);
        lv_refr_now(disp);
        if (getenv("INS_PNG"))
            writePpm("/tmp/ins_quality_page.ppm");
        const uint16_t bgc = lv_color_to_u16(lv_color_hex(0x131B24));
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                if ((x < 30 || x >= 30 + 744 || y < 30 || y >= 30 + 340) && frame[y * W + x] != bgc) {
                    printf("page size: painted outside the chart at %d,%d\n", x, y);
                    fails++;
                    y = H;
                    break;
                }
        // every bubble named, nothing covered: the test's clump, the clump as tv_shots shows it (SF9; the small
        // repeater at -91 / -2.5 dB used to go unnamed), and a 20-node pile that names as many as there is room for
        hz::ins::qualityPlacedForTest = [](int kind, int index, const lv_area_t &b) {
            auto it = placed.find({kind, index});
            if (it != placed.end() && memcmp(&it->second, &b, sizeof b) != 0)
                stripDiffs++; // every strip of a redraw must place the same
            placed[{kind, index}] = b;
        };
        const std::vector<QPoint> shot = {
            pt("MT Dave V4-R8", -98, 2.5, 458, 2, false),     pt("Orangevale Port", -96, 2.5, 321, 0, false),
            pt("SacMesh Room", -91, 6.0, 313, 2, false),      pt("MT Roof Node", -99, -3.5, 412, 0, false),
            pt("Auburn W6EK", -96, -3.0, 447, 0, true),       pt("\xE2\x96\xA4" "BD6E sacmesh \xE2\x9A\xA1", -91, -2.5, 135, 0, true),
            pt("Hilltop Base", -88, -6.5, 338, 1, false),     pt("Folsom Ridge Rptr", -83, -9.0, 435, 0, true)};
        std::vector<QPoint> pile;
        for (int i = 0; i < 20; i++)
            pile.push_back(pt(("Pile node " + std::to_string(i)).c_str(), -95 + (i * 7) % 11, (i * 5) % 13 - 6.0,
                              (uint32_t)(50 + i * 13), i % 4, i % 3 == 0));
        struct Case {
            const char *what;
            const std::vector<QPoint> *v;
            int sf, want; // want: every one labelled (-1: as many as fit)
        };
        // and the worst the page can be handed: 40 nodes (kQPoints) piled on one spot, with long names
        std::vector<QPoint> pile40;
        for (int i = 0; i < 40; i++)
            pile40.push_back(pt(("Placerville Ridge Rptr " + std::to_string(i)).c_str(), -92 + i % 3, (i % 5) - 2.0,
                                (uint32_t)(10 + i), i % 4, i % 2 == 0));
        const Case labelCases[] = {{"test clump", &clump, 7, 8}, {"tv clump", &shot, 9, 8}, {"20-node pile", &pile, 7, -1},
                                   {"40-node pile, long names", &pile40, 7, -1}};
        int shotN = 0;
        for (const Case &c : labelCases) {
            placed.clear();
            page.setSf(c.sf);
            page.set({});
            page.set(*c.v);
            lv_refr_now(disp);
            int clashes = 0;
            stripDiffs = 0;
            placed.clear();
            lv_obj_invalidate(po);
            lv_refr_now(disp); // a full redraw (several strips) with the placements read back from each
            const int got = labelsPlaced(clashes);
            if (stripDiffs) {
                printf("%s: placements differ between strips (%d)\n", c.what, stripDiffs);
                fails++;
            }
            printf("  labels, %s: %d of %zu\n", c.what, got, c.v->size());
            if (clashes || (c.want >= 0 && got != c.want) || got == 0) {
                printf("%s: %d labels, %d covering something\n", c.what, got, clashes);
                fails++;
            }
            if (getenv("INS_PNG")) {
                char path[64];
                snprintf(path, sizeof(path), "/tmp/ins_quality_labels_%d.ppm", shotN);
                writePpm(path);
            }
            shotN++;
        }
        hz::ins::qualityPlacedForTest = nullptr;
        lv_obj_set_hidden(o, false);
        lv_obj_delete(po);
    }

    { // data handed in before create() (or while the object is gone) is kept and shown once there is an object
        hz::ins::QualityChart early;
        early.set(real);
        lv_obj_t *eo = early.create(scr, 500, 300, st);
        int ed = 0;
        lv_obj_add_event_cb(eo, [](lv_event_t *e) { (*(int *)lv_event_get_user_data(e))++; }, LV_EVENT_DRAW_MAIN, &ed);
        lv_refr_now(disp);
        draws = 0;
        early.set(real); // the same data: kept from before, so no redraw asked for
        lv_obj_add_event_cb(eo, [](lv_event_t *) { draws++; }, LV_EVENT_DRAW_MAIN, nullptr);
        lv_refr_now(disp);
        if (!ed || draws) {
            printf("data set before create() was lost (%d, %d)\n", ed, draws);
            fails++;
        }
        lv_obj_delete(eo);
    }
    { // a name with a character no font here can draw (U+4E00), handed in before create(): left out then too (LVGL's
      // default font stands in), not kept as a hollow box until the data next changes. The same data after create()
      // is then the same picture, so no redraw
        hz::ins::QualityChart early;
        const std::vector<QPoint> v = {pt("\xE4\xB8\x80 ok", -90, 2.0, 10, 0, false)};
        early.set(v);
        lv_obj_t *eo = early.create(scr, 500, 300, st);
        lv_refr_now(disp);
        int ed = 0;
        lv_obj_add_event_cb(eo, [](lv_event_t *e) { (*(int *)lv_event_get_user_data(e))++; }, LV_EVENT_DRAW_MAIN, &ed);
        early.set(v);
        lv_refr_now(disp);
        if (ed) {
            printf("a name set before create() kept a character the font lacks\n");
            fails++;
        }
        lv_obj_delete(eo);
    }
    // made again on the same chart (a layout rebuilt: new object first, then the old one deleted): the chart keeps
    // its new object, draws it, and the old one never calls back into it
    {
        hz::ins::QualityChart again;
        lv_obj_t *old = again.create(scr, 400, 300, st);
        again.set(real);
        lv_refr_now(disp);
        lv_obj_t *now = again.create(scr, 500, 300, st);
        lv_obj_add_event_cb(now, [](lv_event_t *) { draws++; }, LV_EVENT_DRAW_MAIN, nullptr);
        lv_obj_delete(old);
        if (again.obj() != now || now == old) {
            printf("create again: the chart lost its new object when the old one went\n");
            fails++;
        }
        draws = 0;
        again.set({});
        again.set(real);
        lv_refr_now(disp);
        if (draws == 0) {
            printf("create again: the new object never redrew\n");
            fails++;
        }
        lv_obj_delete(now);
        if (again.obj() != nullptr) {
            printf("create again: the new object's delete not seen\n");
            fails++;
        }
    }

    if (fails)
        printf("ins quality tests: %d FAILED\n", fails);
    else
        printf("ins quality tests: ok\n");
    return fails ? 1 : 0;
}
