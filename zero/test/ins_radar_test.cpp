// Insights radar: drawn headless at the page's size with real-looking, empty, far-away, huge and hostile data, under
// ASan/UBSan, in 80-row strips as on the TV. Checks: nothing painted outside the box, the same placements in every
// strip, no label over a mark, a label, a leader or the fixed text, north up and east right, the same data asks for
// no redraw, and the chart's object can go before or after the chart. INS_PNG=1 writes /tmp/ins_radar*.ppm for a look.
// MIT licence.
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

using hz::ins::Radar;
using hz::ins::RadarNode;

namespace hz
{
namespace ins
{
extern void (*radarPlacedForTest)(int kind, int index, const lv_area_t &box); // zero_ins_radar.cpp
}
} // namespace hz

// what the chart placed in its last frame: (kind, index) -> box (kind 0 mark, 1 fixed text, 2 label, 3 label on a
// leader, 4 that leader as the segment (x1,y1)-(x2,y2), 5 the count of nodes not shown, in x1, 6 a distance ring's
// bounding box, by its place in the chart's list). Every strip of a redraw must report the same
static std::map<std::pair<int, int>, lv_area_t> placed;
static int stripDiffs = 0;
static bool meet(const lv_area_t &a, const lv_area_t &b)
{
    return a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2;
}
// do two segments cross or touch? (exact orientation tests)
static bool segsMeet(const lv_area_t &a, const lv_area_t &b)
{
    auto side = [](int64_t px, int64_t py, int64_t qx, int64_t qy, int64_t rx, int64_t ry) {
        const int64_t v = (qx - px) * (ry - py) - (qy - py) * (rx - px);
        return (v > 0) - (v < 0);
    };
    auto on = [](const lv_area_t &s, int x, int y) {
        return std::min(s.x1, s.x2) <= x && x <= std::max(s.x1, s.x2) && std::min(s.y1, s.y2) <= y &&
               y <= std::max(s.y1, s.y2);
    };
    const int d1 = side(b.x1, b.y1, b.x2, b.y2, a.x1, a.y1), d2 = side(b.x1, b.y1, b.x2, b.y2, a.x2, a.y2);
    const int d3 = side(a.x1, a.y1, a.x2, a.y2, b.x1, b.y1), d4 = side(a.x1, a.y1, a.x2, a.y2, b.x2, b.y2);
    return (d1 * d2 < 0 && d3 * d4 < 0) || (!d1 && on(b, a.x1, a.y1)) || (!d2 && on(b, a.x2, a.y2)) ||
           (!d3 && on(a, b.x1, b.y1)) || (!d4 && on(a, b.x2, b.y2));
}
// does segment s meet box r? (an end inside, or crossing an edge)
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
// the labels of the last frame, and how many clash: a label over a mark, the fixed text or another label; a leader
// through a label (not its own), the fixed text or another leader
static int labelsPlaced(int &clashes)
{
    clashes = 0;
    int n = 0;
    for (const auto &l : placed) {
        if (l.first.first == 4) {
            for (const auto &o : placed) {
                const bool own = o.first.second == l.first.second;
                if ((o.first.first == 1 || ((o.first.first == 2 || o.first.first == 3) && !own)) &&
                    segMeets(l.second, o.second))
                    clashes++;
                if (o.first.first == 4 && o.first.second > l.first.second && segsMeet(l.second, o.second))
                    clashes++;
            }
            continue;
        }
        if (l.first.first < 2 || l.first.first >= 5)
            continue;
        n++;
        for (const auto &o : placed)
            if (o.first.first != 4 && o.first.first < 5 && o.first != l.first && meet(l.second, o.second) &&
                !(o.first.first >= 2 && o.first.second < l.first.second)) {
                if (getenv("INS_DEBUG"))
                    printf("    label %d meets kind %d #%d\n", l.first.second, o.first.first, o.first.second);
                clashes++;
            }
    }
    return n;
}

static constexpr int DW = 960, DH = 880, CX = 30, CY = 30;
static int CW = 900, CH = 420; // the chart's size (the page's own, 808 x 812, near the end)
static uint16_t frame[DW * DH];
static int draws = 0;
static int fails = 0;

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const uint16_t *p = (const uint16_t *)px;
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++, p++)
            if (x >= 0 && x < DW && y >= 0 && y < DH)
                frame[y * DW + x] = *p;
    lv_display_flush_ready(d);
}

static void writePpm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", DW, DH);
    for (int i = 0; i < DW * DH; i++) {
        const uint16_t v = frame[i];
        const unsigned char rgb[3] = {(unsigned char)(((v >> 11) & 31) * 255 / 31),
                                      (unsigned char)(((v >> 5) & 63) * 255 / 63), (unsigned char)((v & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static const int32_t kLat = 38678500, kLon = -121225800; // Orangevale, CA

// a node at km and bearing (degrees from north) from us
static RadarNode at(const char *name, double km, double brg, double snr, uint32_t pk, int hops, bool rep)
{
    RadarNode n;
    n.name = name;
    const double b = brg * 3.14159265358979 / 180.0;
    n.lat = kLat + (int32_t)std::lround(km * std::cos(b) / 111.195 * 1e6);
    n.lon = kLon + (int32_t)std::lround(km * std::sin(b) / (111.195 * std::cos(kLat / 1e6 * 3.14159265358979 / 180.0)) * 1e6);
    n.snr4 = (int)std::lround(snr * 4);
    n.packets = pk;
    n.hops = hops;
    n.repeater = rep;
    return n;
}

static Radar realistic()
{
    Radar r;
    r.haveSelf = true, r.lat = kLat, r.lon = kLon;
    r.nodes = {at("BLUFFS_G3_OH", 1.2, 45, 11.5, 1840, 0, true),      at("Arden Solar Rptr", 9.8, 225, 6, 620, 0, true),
               at("Folsom Lake Rptr", 8.0, 110, 3, 410, 1, true),     at("Auburn W6EK", 28, 20, -4, 300, 0, true),
               at("Placerville Hill", 38, 95, -12, 44, 2, true),      at("Roseville North", 12, 290, 2, 160, 1, false),
               at("mcnsx-mobile", 4, 180, 8, 75, 0, false),           at("Citrus Heights", 5, 265, 0, 52, 1, false),
               at("Granite Bay", 6, 355, 0, 9, -1, false),            at("El Dorado Hills", 15, 130, 0, 95, 1, true),
               at("Sac Downtown", 30, 245, -6, 310, 2, true),         at("Rancho Cordova", 14, 200, -2, 38, 2, false)};
    RadarNode nowhere; // no position
    nowhere.name = "Nowhere", nowhere.packets = 500;
    r.nodes.push_back(nowhere);
    r.nodes.push_back(at("Typo'd advert", 900, 10, 1, 20, 3, false)); // too far: counted, not drawn
    return r;
}

int main()
{
    lv_init();
    lv_display_t *disp = lv_display_create(DW, DH);
    static uint16_t buf[DW * 80]; // 80-row strips, as the TV draws: the draw handler runs once per strip
    lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush);
    lv_obj_t *scr = lv_screen_active();
    const lv_color_t bgc = lv_color_hex(0x131B24);
    lv_obj_set_style_bg_color(scr, bgc, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    const uint16_t bgPx = lv_color_to_u16(bgc);

    hz::ins::Style st;
    st.small = &hx_emoji_18, st.body = &hx_emoji_24, st.head = &lv_font_montserrat_32;
    st.bg = lv_color_hex(0x0A0F14), st.card = bgc, st.line = lv_color_hex(0x243141);
    st.text = lv_color_hex(0xE6EDF3), st.muted = lv_color_hex(0x8695A5), st.cyan = lv_color_hex(0x22D3EE);
    st.green = lv_color_hex(0x34D399), st.blue = lv_color_hex(0x60A5FA), st.violet = lv_color_hex(0xA78BFA);
    st.amber = lv_color_hex(0xFBBF24), st.red = lv_color_hex(0xF87171);
    st.scale = 2;

    hz::ins::RadarChart chart;
    lv_obj_t *o = chart.create(scr, CW, CH, st);
    lv_obj_set_pos(o, CX, CY);
    lv_obj_add_event_cb(o, [](lv_event_t *) { draws++; }, LV_EVENT_DRAW_MAIN, nullptr);
    hz::ins::radarPlacedForTest = [](int kind, int index, const lv_area_t &b) {
        auto it = placed.find({kind, index});
        if (it != placed.end() && memcmp(&it->second, &b, sizeof b) != 0)
            stripDiffs++;
        placed[{kind, index}] = b;
    };

    // a full redraw, then the checks every frame must pass
    int shot = 0;
    auto frameOf = [&](const Radar &r, const char *what, int wantLabels) {
        chart.set(r);
        placed.clear();
        stripDiffs = 0;
        lv_obj_invalidate(o);
        lv_refr_now(disp);
        for (int y = 0; y < DH; y++)
            for (int x = 0; x < DW; x++)
                if ((x < CX || x >= CX + CW || y < CY || y >= CY + CH) && frame[y * DW + x] != bgPx) {
                    printf("%s: painted outside the chart at %d,%d\n", what, x, y);
                    fails++;
                    y = DH;
                    break;
                }
        int clashes = 0;
        const int got = labelsPlaced(clashes);
        printf("  %-22s %d labels\n", what, got);
        if (stripDiffs || clashes || (wantLabels >= 0 && got != wantLabels)) {
            printf("%s: %d labels (want %d), %d clashes, %d strip differences\n", what, got, wantLabels, clashes,
                   stripDiffs);
            fails++;
        }
        if (getenv("INS_PNG")) {
            char path[64];
            snprintf(path, sizeof path, shot ? "/tmp/ins_radar_%d.ppm" : "/tmp/ins_radar.ppm", shot);
            writePpm(path);
        }
        shot++;
    };

    const Radar real = realistic();
    // a click: each mark picks its own node (by its key), the empty scope picks nothing
    {
        Radar r = real;
        for (size_t i = 0; i < r.nodes.size(); i++)
            r.nodes[i].key = "key" + std::to_string(i);
        frameOf(r, "picks", -1);
        int good = 0, bad = 0;
        for (const auto &pl : placed)
            if (pl.first.first == 0) { // a mark: its centre
                const lv_area_t &b = pl.second;
                const hz::ins::Pick p = chart.pick((b.x1 + b.x2) / 2, (b.y1 + b.y2) / 2);
                if (p.kind == hz::ins::Pick::NODE && p.key.rfind("key", 0) == 0)
                    good++;
                else
                    bad++;
            }
        const hz::ins::Pick none = chart.pick(-5, -5), far = chart.pick(CX + CW + 50, CY + 5);
        if (!good || bad || none.kind != hz::ins::Pick::NONE || far.kind != hz::ins::Pick::NONE) {
            printf("picks: %d marks pick their node, %d don't\n", good, bad);
            fails++;
        }
    }
    frameOf(real, "realistic", 12); // every placed node named
    // the rings: the outer one a step past the farthest node (38 km: 50 km) and at most three inside it, the steps
    // nearest 3/4, 1/2 and 1/4 of the radius on the square-root scale: 20, 10 and 2 km. Not every step of the list
    {
        std::vector<int> rings;
        for (const auto &p : placed)
            if (p.first.first == 6)
                rings.push_back(p.first.second);
        // kRing: 0.5 1 2 5 10 20 50 ... -> 2 km is 2, 10 km 4, 20 km 5, 50 km 6
        if (rings != std::vector<int>{2, 4, 5, 6}) {
            printf("realistic: %zu rings:", rings.size());
            for (int k : rings)
                printf(" %d", k);
            printf(" (want 2 4 5 6)\n");
            fails++;
        }
    }

    // the rings at the ends of the list: one node on our own spot (the 500 m ring alone), one at 700 m (1 km and the
    // 500 m inside it), nodes all at one distance, and the outermost (a node at 290 km: 300 km, then 200, 100 and 20)
    {
        struct Case {
            const char *what;
            std::vector<RadarNode> nodes;
            std::vector<int> want; // kRing indexes, innermost first
        };
        const Case cases[] = {
            {"rings, on our spot", {at("Here", 0, 0, 0, 5, 0, false)}, {0}},
            {"rings, 700 m", {at("Near", 0.7, 30, 0, 5, 0, false)}, {0, 1}},
            {"rings, one distance", {at("A", 12, 10, 0, 5, 0, false), at("B", 12, 130, 0, 4, 1, false), at("C", 12, 250, 0, 3, 2, true)}, {1, 3, 4, 5}},
            {"rings, 290 km", {at("Far away", 290, 300, 0, 5, 3, true)}, {5, 7, 8, 9}}};
        for (const Case &c : cases) {
            Radar r;
            r.haveSelf = true, r.lat = kLat, r.lon = kLon;
            r.nodes = c.nodes;
            frameOf(r, c.what, (int)c.nodes.size());
            std::vector<int> rings;
            for (const auto &p : placed)
                if (p.first.first == 6)
                    rings.push_back(p.first.second);
            if (rings != c.want) {
                printf("%s:", c.what);
                for (int k : rings)
                    printf(" %d", k);
                printf(" (want");
                for (int k : c.want)
                    printf(" %d", k);
                printf(")\n");
                fails++;
            }
        }
    }

    // north up, east right: a node due east sits right of the centre on its row, one due north straight above
    {
        Radar r;
        r.haveSelf = true, r.lat = kLat, r.lon = kLon;
        r.nodes = {at("East", 20, 90, 0, 9, 0, false), at("North", 10, 0, 0, 8, 0, false)};
        frameOf(r, "compass", 2);
        const lv_area_t e = placed[{0, 0}], nn = placed[{0, 1}];
        // the centre: halfway across; up from halfway by half the key's height (the key takes the bottom two lines),
        // so it's read from the east node, which sits on the centre's row
        const int cx = CX + CW / 2, cy = (e.y1 + e.y2) / 2;
        if (cy > CY + CH / 2 || cy < CY + CH / 2 - 60) {
            printf("compass: centre row %d, the box's middle %d\n", cy, CY + CH / 2);
            fails++;
        }
        // the key: fixed text, bottom left, its last line on the box's last row
        bool key = false;
        for (const auto &p : placed)
            key = key || (p.first.first == 1 && p.second.x1 == CX && p.second.y2 == CY + CH - 1);
        if (!key) {
            printf("compass: no key in the bottom left\n");
            fails++;
        }
        const int ex = (e.x1 + e.x2) / 2, ey = (e.y1 + e.y2) / 2, nx = (nn.x1 + nn.x2) / 2, ny = (nn.y1 + nn.y2) / 2;
        // the outer ring is the list's step past the farthest (20 km: 50 km), and distance runs on a square-root
        // scale, so the 20 km node sits sqrt(20 / 10) = 1.41 times as far out as the 10 km one
        const double ratio = cy > ny ? (double)(ex - cx) / (cy - ny) : 0;
        if (std::abs(ey - cy) > 1 || ex <= cx || std::abs(nx - cx) > 1 || ny >= cy || ratio < 1.36 || ratio > 1.47) {
            printf("compass: east at %d,%d, north at %d,%d (centre %d,%d)\n", ex, ey, nx, ny, cx, cy);
            fails++;
        }
    }

    // the same data again: no redraw
    chart.set(real);
    lv_refr_now(disp);
    draws = 0;
    chart.set(realistic());
    lv_refr_now(disp);
    if (draws) {
        printf("the same data redrew (%d)\n", draws);
        fails++;
    }
    Radar moved = real;
    moved.nodes[0].snr4++;
    chart.set(moved);
    lv_refr_now(disp);
    if (!draws) {
        printf("new data never redrew\n");
        fails++;
    }
    // only the count of nodes not shown changes (one more without a position): the note must still be redrawn
    {
        chart.set(real);
        lv_refr_now(disp);
        draws = 0;
        Radar more = real;
        RadarNode nowhere;
        nowhere.name = "Also nowhere";
        more.nodes.push_back(nowhere);
        chart.set(more);
        lv_refr_now(disp);
        if (!draws) {
            printf("a new count of nodes not shown never redrew\n");
            fails++;
        }
    }
    // the builder's own count of what it left out (extraNotShown): the same nodes with only that changed redraw, and the
    // note counts it on top of the chart's own 2 (Nowhere, the typo'd advert); at UINT32_MAX the sum saturates
    // (the hook reports at most INT32_MAX: a wrapped sum would show as 1)
    {
        chart.set(real);
        lv_refr_now(disp);
        draws = 0;
        Radar ex = real;
        ex.extraNotShown = 30;
        chart.set(ex);
        lv_refr_now(disp);
        if (!draws) {
            printf("extraNotShown alone never redrew\n");
            fails++;
        }
        frameOf(ex, "builder's count", 12);
        auto c = placed.find({5, 0});
        if (c == placed.end() || c->second.x1 != 32) {
            printf("extraNotShown: %d not shown, want 32\n", c == placed.end() ? -1 : (int)c->second.x1);
            fails++;
        }
        ex.extraNotShown = UINT32_MAX;
        frameOf(ex, "builder's count, saturated", 12);
        c = placed.find({5, 0});
        if (c == placed.end() || c->second.x1 != INT32_MAX) {
            printf("extraNotShown at UINT32_MAX: %d not shown\n", c == placed.end() ? -1 : (int)c->second.x1);
            fails++;
        }
    }

    // no position for us, then nothing placeable
    Radar noSelf = real;
    noSelf.haveSelf = false;
    frameOf(noSelf, "no position for us", 0);
    frameOf(Radar{}, "empty", 0);
    {
        Radar far;
        far.haveSelf = true, far.lat = kLat, far.lon = kLon;
        for (int i = 0; i < 30; i++)
            far.nodes.push_back(at(("Far " + std::to_string(i)).c_str(), 301 + i * 50, i * 12, 0, 5, 1, false));
        RadarNode zero;
        zero.name = "Zero";
        far.nodes.push_back(zero);
        frameOf(far, "all too far", 0);
    }

    // 200 nodes in 50 km (the busiest 40 drawn), and 40 on one spot (named once each place: they all differ)
    {
        Radar many;
        many.haveSelf = true, many.lat = kLat, many.lon = kLon;
        for (int i = 0; i < 200; i++)
            many.nodes.push_back(at(("N" + std::to_string(i)).c_str(), 0.3 + (i * 37 % 500) / 10.0, i * 47 % 360,
                                    (i % 30) - 15, (uint32_t)(i * 13 % 997), i % 5 - 1, i % 3 == 0));
        frameOf(many, "200 nodes", -1);
        { // 40 drawn, and the other 160 counted as not shown (none lost when the pool is cut along the way)
            int marks = 0;
            for (const auto &p : placed)
                marks += p.first.first == 0;
            const auto c = placed.find({5, 0});
            if (marks != 40 || c == placed.end() || c->second.x1 != 160) {
                printf("200 nodes: %d marks, %d not shown\n", marks, c == placed.end() ? -1 : (int)c->second.x1);
                fails++;
            }
        }
        Radar pile;
        pile.haveSelf = true, pile.lat = kLat, pile.lon = kLon;
        for (int i = 0; i < 40; i++)
            pile.nodes.push_back(at(("Placerville Ridge Rptr " + std::to_string(i)).c_str(), 7, 60, i % 9, 10 + i, i % 4,
                                    i % 2 == 0));
        frameOf(pile, "40 on one spot", -1);
        Radar home = pile; // all on our own spot
        for (RadarNode &n : home.nodes)
            n.lat = kLat, n.lon = kLon;
        frameOf(home, "40 on our spot", -1);
    }

    // hostile numbers and names
    {
        Radar h;
        h.haveSelf = true, h.lat = INT32_MAX, h.lon = INT32_MIN; // clamped: the north pole, the date line
        const int32_t vals[] = {INT32_MIN, INT32_MAX, -1, 1, 90000000, -180000000};
        for (int32_t la : vals)
            for (int32_t lo : vals) {
                RadarNode n;
                n.name = "x";
                n.lat = la, n.lon = lo, n.snr4 = la, n.hops = lo, n.packets = UINT32_MAX;
                h.nodes.push_back(n);
            }
        frameOf(h, "INT_MIN / INT_MAX", -1);
        Radar bad = real;
        bad.lat = kLat, bad.lon = kLon;
        const std::string names[] = {std::string(10240, 'W'), std::string(10240, '\x07'), "\xF0\x9F\x9F",
                                     "\xFF\xFE\xC0\x80 broken", "\x1b[31mred\r\n", std::string("nul\0inside", 10),
                                     "\xF0\x9F\x93\xA1\xF0\x9F\x93\xA1 dish", "", std::string(5000, '\xE2'),
                                     "\xED\xA0\x80 surrogate", "\xE4\xB8\x80 no glyph", "%s%n%x"};
        for (size_t i = 0; i < 12; i++)
            bad.nodes[i].name = names[i];
        frameOf(bad, "hostile names", -1);
        // the same hostile data again: cleaned the same way, so no redraw
        draws = 0;
        chart.set(bad);
        lv_refr_now(disp);
        if (draws) {
            printf("hostile names: the same data redrew\n");
            fails++;
        }
    }
    // at the page's own size (808 x 812 at 1080p): every node named, nothing covered (INS_PNG: /tmp/ins_radar_tv.ppm)
    {
        CW = 808, CH = 812;
        lv_obj_set_size(o, CW, CH);
        frameOf(real, "page size", 12);
        if (getenv("INS_PNG"))
            writePpm("/tmp/ins_radar_tv.ppm");
        CW = 900, CH = 420;
        lv_obj_set_size(o, CW, CH);
    }
    hz::ins::radarPlacedForTest = nullptr;

    // lifetimes: data before create() (emoji kept until the font is known), the object deleted first, create() twice
    {
        hz::ins::RadarChart early;
        Radar e = real;
        e.nodes[0].name = "Roof \xF0\x9F\x93\xA1";
        early.set(e);
        lv_obj_t *eo = early.create(scr, 400, 300, st);
        lv_refr_now(disp);
        int ed = 0;
        lv_obj_add_event_cb(eo, [](lv_event_t *ev) { (*(int *)lv_event_get_user_data(ev))++; }, LV_EVENT_DRAW_MAIN, &ed);
        early.set(e); // the same: no redraw (the emoji was kept, so set() cleans it to the same name)
        lv_refr_now(disp);
        if (ed) {
            printf("data set before create() changed when set again\n");
            fails++;
        }
        lv_obj_delete(eo);
        if (early.obj()) {
            printf("a deleted object still held\n");
            fails++;
        }
        early.set(real); // no object: kept, nothing touched
    }
    {
        hz::ins::RadarChart again;
        lv_obj_t *box = lv_obj_create(scr);
        lv_obj_remove_style_all(box);
        lv_obj_t *first = again.create(box, 300, 200, st);
        again.set(real);
        lv_refr_now(disp);
        lv_obj_t *second = again.create(scr, 300, 200, st);
        lv_obj_delete(box); // the old object goes after the new one is made, as in a rebuilt layout
        if (again.obj() != second) {
            printf("re-create: deleting the old object dropped the new one\n");
            fails++;
        }
        (void)first;
        lv_obj_delete(second);
    }
    { // made twice, then the chart gone while its OLD object lives on: that object must not call into it (ASan)
        lv_obj_t *old;
        {
            hz::ins::RadarChart twice;
            old = twice.create(scr, 300, 200, st);
            twice.set(real);
            lv_refr_now(disp);
            lv_obj_delete(twice.create(scr, 300, 200, st));
        }
        lv_obj_invalidate(old);
        lv_refr_now(disp);
        lv_obj_delete(old);
    }
    {
        lv_obj_t *keep;
        {
            hz::ins::RadarChart gone;
            keep = gone.create(scr, 300, 200, st);
            gone.set(real);
        }
        lv_obj_invalidate(keep);
        lv_refr_now(disp); // the chart is gone: its object must not call into it (ASan)
        lv_obj_delete(keep);
    }
    {
        hz::ins::RadarChart tiny;
        hz::ins::Style s2 = st;
        s2.scale = INT_MAX;
        tiny.create(scr, 3, 2, s2);
        tiny.set(real);
        lv_refr_now(disp);
        lv_obj_delete(tiny.obj());
    }

    if (fails)
        printf("ins radar tests: %d FAILED\n", fails);
    else
        printf("ins radar tests: ok\n");
    return fails ? 1 : 0;
}
