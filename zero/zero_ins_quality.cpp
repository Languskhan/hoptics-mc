// Hoptics Zero: the Insights page's link-quality chart (see zero_insights.h). Every node heard, placed by its RSSI
// (across, stronger to the right) and SNR (up), the bubble's size its packet count, its colour how its latest
// packet came (direct, or 1, 2, 3+ hops), a diamond for a repeater. Three bands behind say how healthy the link is. MIT licence, see LICENSE.
#include "zero_insights.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace hz
{
namespace ins
{
// for the test only (ins_quality_test.cpp sets it; null otherwise): each frame's bubbles (kind 0), zone and limit
// names (1), name labels placed beside their bubble (2) or out on a leader (3), and the leaders themselves (4: x1,y1
// is the end at the bubble, x2,y2 the end at the label; not a normalised area). Called once per strip of a redraw
void (*qualityPlacedForTest)(int kind, int index, const lv_area_t &box) = nullptr;
namespace
{
// the readings kept: RSSI -135 to -40 dBm, SNR -25 to +15 dB (held in quarter dB, as MeshCore reports it); anything
// outside is pulled in to the edge. The axes zoom inside -140..-30 dBm and -30..+20 dB to fit what is shown (draw())
constexpr int kRssiMin = -135, kRssiMax = -40;
constexpr int kSnrMinQ = -100, kSnrMaxQ = 60;
// the bands: solid at +5 dB and up, usable down to the decode limit, at the edge below it. The limit is the LoRa
// demodulator's SNR floor for the spreading factor (Semtech SX126x datasheet: SF5 -2.5 dB ... SF12 -20 dB, 2.5 dB a
// step, so -10 * (sf - 4) in quarter dB). SF7 until told otherwise: MeshCore's recommended USA / Canada preset (the
// PRESETS list in hoptics/ui/hx_ui.cpp: 910.525 MHz, 62.5 kHz, SF7)
constexpr int kSolidQ = 20;
constexpr int kSfMin = 5, kSfMax = 12;
// the limit line's labels, one per spreading factor, static so the text outlives the frame
const char *const kLimitText[] = {"SF5 decode limit -2.5 dB",  "SF6 decode limit -5 dB",    "SF7 decode limit -7.5 dB",
                                  "SF8 decode limit -10 dB",   "SF9 decode limit -12.5 dB", "SF10 decode limit -15 dB",
                                  "SF11 decode limit -17.5 dB", "SF12 decode limit -20 dB"};
constexpr size_t kNameBytes = 24; // a label's longest name; past that it reads as "..."

// out-of-range numbers pulled in before any arithmetic, so INT_MIN and INT_MAX never overflow
int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

lv_color_t hopColour(const Style &st, int hops)
{
    return hops < 0 ? st.muted : hops == 0 ? st.green : hops == 1 ? st.cyan : hops == 2 ? st.blue : st.violet;
}

bool overlaps(const lv_area_t &a, const lv_area_t &b)
{
    return a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2;
}

bool inside(const lv_area_t &in, const lv_area_t &out)
{
    return in.x1 >= out.x1 && in.y1 >= out.y1 && in.x2 <= out.x2 && in.y2 <= out.y2;
}

lv_point_t textSize(const lv_font_t *f, const char *t)
{
    lv_point_t p{0, 0};
    lv_text_get_size(&p, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p;
}

// text whose bytes outlive the frame (static strings, or names kept in the chart's data, which set() only changes
// between frames), so LVGL needn't copy it: text_local stays 0. Never pass a stack buffer here
void text(lv_layer_t *layer, const lv_font_t *f, lv_color_t c, lv_opa_t opa, const char *t, int x, int y)
{
    if (!t[0])
        return;
    const lv_point_t sz = textSize(f, t);
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = f;
    d.color = c;
    d.opa = opa;
    d.text = t;
    lv_area_t a{x, y, x + sz.x - 1, y + sz.y - 1};
    if (!overlaps(a, layer->_clip_area))
        return; // the screen is drawn in strips and draw() runs for each: no task for what this strip can't show
    lv_draw_label(layer, &d, &a);
}

void fillRect(lv_layer_t *layer, int x1, int y1, int x2, int y2, lv_color_t c, lv_opa_t opa, int radius = 0)
{
    if (x2 < x1 || y2 < y1)
        return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = c;
    d.bg_opa = opa;
    d.radius = radius;
    lv_area_t a{x1, y1, x2, y2};
    if (!overlaps(a, layer->_clip_area))
        return;
    lv_draw_rect(layer, &d, &a);
}

void line(lv_layer_t *layer, int x1, int y1, int x2, int y2, lv_color_t c, int w, lv_opa_t opa = LV_OPA_COVER,
          int dash = 0, int gap = 0, bool round = false)
{
    const lv_area_t box{std::min(x1, x2) - w, std::min(y1, y2) - w, std::max(x1, x2) + w, std::max(y1, y2) + w};
    if (!overlaps(box, layer->_clip_area))
        return;
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1.x = x1;
    d.p1.y = y1;
    d.p2.x = x2;
    d.p2.y = y2;
    d.color = c;
    d.width = w;
    d.opa = opa;
    d.dash_width = dash;
    d.dash_gap = gap;
    d.round_start = d.round_end = round;
    lv_draw_line(layer, &d);
}

// a repeater's mark: a diamond, filled see-through, with a solid rim
void diamond(lv_layer_t *layer, int cx, int cy, int d, lv_color_t c, lv_opa_t fill, int rim)
{
    if (!overlaps({cx - d - rim, cy - d - rim, cx + d + rim, cy + d + rim}, layer->_clip_area))
        return;
    lv_draw_triangle_dsc_t t;
    lv_draw_triangle_dsc_init(&t);
    t.color = c;
    t.opa = fill;
    t.p[0].x = cx - d, t.p[0].y = cy;
    t.p[1].x = cx, t.p[1].y = cy - d;
    t.p[2].x = cx + d, t.p[2].y = cy;
    lv_draw_triangle(layer, &t);
    t.p[1].y = cy + d;
    lv_draw_triangle(layer, &t);
    line(layer, cx - d, cy, cx, cy - d, c, rim, LV_OPA_COVER, 0, 0, true);
    line(layer, cx, cy - d, cx + d, cy, c, rim, LV_OPA_COVER, 0, 0, true);
    line(layer, cx + d, cy, cx, cy + d, c, rim, LV_OPA_COVER, 0, 0, true);
    line(layer, cx, cy + d, cx - d, cy, c, rim, LV_OPA_COVER, 0, 0, true);
}

// a companion's mark: a circle, filled see-through, with a solid rim
void circle(lv_layer_t *layer, int cx, int cy, int r, lv_color_t c, lv_opa_t fill, int rim)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_color = c;
    d.bg_opa = fill;
    d.border_color = c;
    d.border_width = rim;
    d.border_opa = LV_OPA_COVER;
    lv_area_t a{cx - r, cy - r, cx + r, cy + r};
    if (!overlaps(a, layer->_clip_area))
        return;
    lv_draw_rect(layer, &d, &a);
}

// v rounded down / up to a multiple of m (m > 0; v is small, nothing overflows)
int floorTo(int v, int m)
{
    return v >= 0 ? v / m * m : -((-v + m - 1) / m) * m;
}
int ceilTo(int v, int m)
{
    return -floorTo(-v, m);
}

// the axis numbers: every multiple of 5 from -140 to +20, made once into static strings, because the label draw keeps
// a pointer to its text (text_local 0) until the frame is done
constexpr int kNumLo = -140, kNumHi = 20;
const char *axisNumber(int v)
{
    static char t[(kNumHi - kNumLo) / 5 + 1][6];
    static bool made = false;
    if (!made) {
        for (int i = 0; i <= (kNumHi - kNumLo) / 5; i++)
            snprintf(t[i], sizeof t[i], "%d", kNumLo + i * 5);
        made = true;
    }
    if (v < kNumLo || v > kNumHi || v % 5)
        return "";
    return t[(v - kNumLo) / 5];
}

// the range an axis shows: the readings' span padded by pad, out to whole multiples of round, widened (both ways in
// turn, by round) to at least minSpan so one or two points don't zoom absurdly, and kept inside [lo, hi]
void axisRange(int dataLo, int dataHi, int pad, int round, int minSpan, int lo, int hi, int &outLo, int &outHi)
{
    int a = std::max(lo, floorTo(dataLo - pad, round)), b = std::min(hi, ceilTo(dataHi + pad, round));
    for (bool down = true; b - a < minSpan && (a > lo || b < hi); down = !down) {
        if (down && a > lo)
            a = std::max(lo, a - round);
        else if (b < hi)
            b = std::min(hi, b + round);
    }
    outLo = a, outHi = b;
}
} // namespace

lv_obj_t *QualityChart::create(lv_obj_t *parent, int w, int h, const Style &s)
{
    st = s;
    st.scale = clampi(st.scale, 1, 8);
    // made again (a layout rebuilt): the old object lets go of this chart first, so it never draws it again and its
    // later delete can't clear the new object
    if (o)
        lv_obj_remove_event_cb_with_user_data(o, nullptr, this);
    o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, std::max(1, w), std::max(1, h));
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_add_event_cb(o, onDraw, LV_EVENT_DRAW_MAIN, this);
    lv_obj_add_event_cb(o, onDraw, LV_EVENT_DELETE, this);
    return o;
}

void QualityChart::set(const std::vector<QPoint> &pts)
{
    // what will be drawn, worked out here (every few seconds) rather than in every frame: points with no reading
    // dropped, the busiest kQPoints kept and ordered busiest first (so big bubbles go down first and small ones stay
    // on top, and the busiest get their labels first), names made safe and short
    std::vector<QPoint> next;
    next.reserve(std::min(pts.size(), (size_t)kQPoints * 4));
    for (const QPoint &p : pts)
        if (p.rssi != 0) {
            if (next.size() >= (size_t)kQPoints * 4) { // a flood: keep a bounded pool, still the busiest of it
                std::stable_sort(next.begin(), next.end(),
                                 [](const QPoint &a, const QPoint &b) { return a.packets > b.packets; });
                next.resize(kQPoints);
            }
            next.push_back(p);
        }
    std::stable_sort(next.begin(), next.end(), [](const QPoint &a, const QPoint &b) { return a.packets > b.packets; });
    if (next.size() > (size_t)kQPoints)
        next.resize(kQPoints);
    for (QPoint &p : next) {
        // cut first (screenName stops reading past its cap, so a 10 KB name costs no more than a short one), then
        // drop what the label font can't draw (no hollow boxes), then cut to the label's length
        // (before create() there is no label font yet: LVGL's default one stands in, so no hollow box is ever kept)
        p.name = screenName(fontSafe(screenName(p.name, kNameBytes * 4), st.small ? st.small : LV_FONT_DEFAULT),
                            kNameBytes);
        if (p.name.empty())
            p.name = "(unnamed)"; // still says which bubble is which
        p.rssi = clampi(p.rssi, kRssiMin, kRssiMax);
        p.snr4 = clampi(p.snr4, kSnrMinQ, kSnrMaxQ);
        p.hops = clampi(p.hops, -1, 3);
    }
    if (same(next, data))
        return;
    // kept even without an object (not made yet, or deleted while the layout is rebuilt), so the next one shows it.
    // The names drawn are read straight from data (no copy per label: text_local 0). That is safe because data only
    // changes here, outside a refresh, and LVGL finishes every draw task before lv_refr returns
    data.swap(next);
    if (o)
        lv_obj_invalidate(o);
}

void QualityChart::setSf(int v)
{
    v = clampi(v, kSfMin, kSfMax);
    if (v == sf)
        return;
    sf = v;
    if (o)
        lv_obj_invalidate(o);
}

void QualityChart::onDraw(lv_event_t *e)
{
    QualityChart *c = (QualityChart *)lv_event_get_user_data(e);
    // only this chart's current object counts: an older one (create() called again) is not ours to clear or draw
    if (!c || !c->o || lv_event_get_target(e) != c->o)
        return;
    if (lv_event_get_code(e) == LV_EVENT_DELETE) {
        c->o = nullptr; // the object is gone: set() and the destructor must not touch it again
        return;
    }
    if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN)
        return;
    lv_layer_t *layer = lv_event_get_layer(e);
    if (!layer)
        return;
    lv_area_t a;
    lv_obj_get_coords(c->o, &a);
    c->draw(layer, a);
}

void QualityChart::draw(lv_layer_t *layer, const lv_area_t &a)
{
    hits.clear(); // noted again at the end, once everything is placed (every strip places it the same)
    if (!st.small || !st.body)
        return;
    const int s = st.scale;
    const lv_font_t *fs = st.small;
    const int lh = lv_font_get_line_height(fs);
    const int thin = std::max(1, s / 2), rim = std::max(1, s);

    // the frame: the SNR title and the key on top, the SNR numbers on the left, the RSSI numbers and title below
    const int gutter = textSize(fs, "-30").x + 6 * s;
    const int right = textSize(fs, "-40").x / 2 + 2 * s;
    const int top = lh + 8 * s, bottom = 2 * lh + 8 * s;
    const int px1 = a.x1 + gutter, px2 = a.x2 - right, py1 = a.y1 + top, py2 = a.y2 - bottom;
    const int pw = px2 - px1, ph = py2 - py1;
    if (pw < 40 * s || ph < 30 * s)
        return; // too small to say anything honest
    const lv_area_t plot{px1, py1, px2, py2};
    const int sfc = clampi(sf, kSfMin, kSfMax);
    const int limitQ = -10 * (sfc - 4);

    // the axes zoom to the readings, so a mesh where everyone sits at -100..-85 dBm spreads across the plot instead
    // of piling into one clump. RSSI: 5 dB of room each side, whole 10 dB, at least 30 dB wide. SNR: always takes in
    // the decode limit (with 5 dB under it for the "at the edge" zone) and the +5 dB "solid" line (with 2.5 dB over),
    // whole 5 dB, at least 20 dB tall. No readings: the full range
    int rLo = kRssiMin, rHi = kRssiMax, qLo = kSnrMinQ, qHi = kSnrMaxQ;
    if (!data.empty()) {
        rLo = kRssiMax, rHi = kRssiMin, qLo = kSnrMaxQ, qHi = kSnrMinQ;
        for (const QPoint &p : data) {
            rLo = std::min(rLo, p.rssi), rHi = std::max(rHi, p.rssi);
            qLo = std::min(qLo, p.snr4), qHi = std::max(qHi, p.snr4);
        }
    }
    int xLo, xHi, yLo, yHi; // dBm, and quarter dB
    axisRange(rLo, rHi, 5, 10, 30, kNumLo, -30, xLo, xHi);
    axisRange(std::min(qLo, limitQ - 10), std::max(qHi, kSolidQ), 10, 20, 80, -120, 80, yLo, yHi);
    auto xOf = [&](int rssi) { return px1 + (int)((int64_t)(rssi - xLo) * pw / (xHi - xLo)); };
    auto yOf = [&](int q) { return py1 + (int)((int64_t)(yHi - q) * ph / (yHi - yLo)); };
    const int ySolid = yOf(kSolidQ), yEdge = yOf(limitQ);
    // tick steps: the finest of 5, 10 or 20 dB whose numbers keep clear of each other
    const int numW = textSize(fs, "-130").x + 10 * s;
    int xStep = 5;
    while (xStep < 40 && (int64_t)pw * xStep / (xHi - xLo) < numW)
        xStep *= 2;
    int yStepQ = 20; // 5, 10 or 20 dB
    while (yStepQ < 80 && (int64_t)ph * yStepQ / (yHi - yLo) < lh + 4 * s)
        yStepQ *= 2;

    // the bands, faint, so the bubbles stay the loudest thing
    fillRect(layer, px1, py1, px2, ySolid - 1, st.green, 20);
    fillRect(layer, px1, ySolid, px2, yEdge - 1, st.amber, 16);
    fillRect(layer, px1, yEdge, px2, py2, st.red, 20);

    // the grid, numbered
    for (int q = ceilTo(yLo, yStepQ); q <= yHi; q += yStepQ) {
        const int y = yOf(q);
        line(layer, px1, y, px2, y, st.line, q == 0 ? rim : thin); // 0 dB a touch firmer
        const char *t = axisNumber(q / 4);
        const lv_point_t sz = textSize(fs, t);
        // the bottom number sits just above the RSSI numbers rather than into the corner one
        text(layer, fs, st.muted, LV_OPA_COVER, t, px1 - 4 * s - sz.x,
             clampi(y - lh / 2, a.y1, std::min(a.y2, py2 + 3 * s) - lh));
    }
    for (int v = ceilTo(xLo, xStep); v <= xHi; v += xStep) {
        const int x = xOf(v);
        line(layer, x, py1, x, py2, st.line, thin);
        const char *t = axisNumber(v);
        const lv_point_t sz = textSize(fs, t);
        text(layer, fs, st.muted, LV_OPA_COVER, t, clampi(x - sz.x / 2, a.x1, a.x2 - sz.x), py2 + 3 * s);
    }
    line(layer, px1, py1, px1, py2, st.line, rim); // the axes, firmer than the grid
    line(layer, px1, py2, px2, py2, st.line, rim);

    // titles: SNR above its numbers, RSSI centred under its own
    text(layer, fs, st.text, LV_OPA_COVER, "SNR, dB", px1, a.y1 + 2 * s);
    static const char *xTitle = "RSSI, dBm  (stronger " LV_SYMBOL_RIGHT ")";
    const lv_point_t xt = textSize(fs, xTitle);
    text(layer, fs, st.text, LV_OPA_COVER, xTitle, px1 + (pw - xt.x) / 2, py2 + 5 * s + lh);

    // text that the name labels must keep clear of: the zone names and the limit line's label. Their places are
    // held now, but they are drawn after the bubbles, on a dark backing, so a bubble never covers them
    struct Fixed {
        const char *t;
        lv_color_t c;
        lv_opa_t opa;
        int x, y;
    };
    Fixed fixed[4];
    int nFixed = 0;
    lv_area_t taken[4]; // the zone and limit names: the labels keep clear of them
    int nTaken = 0;
    auto zoneName = [&](const char *t, lv_color_t c, int y) {
        const lv_point_t sz = textSize(fs, t);
        const int x = px2 - 6 * s - sz.x;
        fixed[nFixed++] = Fixed{t, c, LV_OPA_80, x, y};
        taken[nTaken++] = lv_area_t{x - 2 * s, y, px2, y + sz.y};
    };
    auto drawFixed = [&]() {
        for (int i = 0; i < nFixed; i++) {
            const lv_area_t &b = taken[i];
            fillRect(layer, b.x1, b.y1, b.x2 - 1, b.y2, st.bg, LV_OPA_50, 3 * s);
            text(layer, fs, fixed[i].c, fixed[i].opa, fixed[i].t, fixed[i].x, fixed[i].y);
        }
    };
    // each zone's name only where it fits inside its band (a thin band on a small plot would push it into the next)
    if (ySolid - py1 >= lh + 4 * s)
        zoneName("solid", st.green, py1 + 3 * s);
    if (yEdge - ySolid >= lh + 4 * s)
        zoneName("usable", st.amber, ySolid + 3 * s);
    if (py2 - yEdge >= lh + 4 * s)
        zoneName("at the edge", st.red, yEdge + 3 * s);

    // the decode limit: dashed, with its name just under it at the left
    line(layer, px1, yEdge, px2, yEdge, st.red, rim, LV_OPA_COVER, 6 * s, 4 * s);
    {
        const char *t = kLimitText[sfc - kSfMin];
        const lv_point_t sz = textSize(fs, t);
        const int x = px1 + 6 * s, y = yEdge + 3 * s;
        if (y + sz.y < py2) {
            fixed[nFixed++] = Fixed{t, st.red, LV_OPA_COVER, x, y};
            taken[nTaken++] = lv_area_t{x - 2 * s, y, x + sz.x + 2 * s, y + sz.y};
        }
    }

    // the key, right-aligned on the title row: hop colours, then the repeater's diamond; left out if it can't fit
    {
        struct Key {
            const char *t;
            lv_color_t c;
            bool diamond;
        };
        // the full key, or on a narrower chart (the Insights page's own size) a short one: the hop counts as bare
        // numbers and no "unknown", so the colours are still explained wherever there is any room at all
        const Key full[] = {{"direct", st.green, false}, {"1 hop", st.cyan, false},  {"2 hops", st.blue, false},
                            {"3+ hops", st.violet, false}, {"unknown", st.muted, false}, {"repeater", st.muted, true}};
        const Key brief[] = {{"direct", st.green, false}, {"1", st.cyan, false},       {"2", st.blue, false},
                             {"3+ hops", st.violet, false}, {"repeater", st.muted, true}};
        const int mark = std::max(3, lh / 4), pad = 2 * mark + 4 * s;
        const int room = px2 - (px1 + textSize(fs, "SNR, dB").x + 20 * s);
        auto width = [&](const Key *ks, size_t n, int gap) {
            int w = -gap;
            for (size_t i = 0; i < n; i++)
                w += pad + textSize(fs, ks[i].t).x + gap;
            return w;
        };
        const Key *keys = full;
        size_t nk = sizeof full / sizeof full[0];
        int gap = 14 * s;
        if (width(full, nk, gap) >= room) {
            keys = brief, nk = sizeof brief / sizeof brief[0], gap = 8 * s;
        }
        const int total = width(keys, nk, gap);
        int x = px2 - total;
        const int y = a.y1 + 2 * s, cy = y + lh / 2;
        if (total < room)
            for (size_t i = 0; i < nk; i++) {
                const Key &k = keys[i];
                if (k.diamond)
                    diamond(layer, x + mark, cy, mark + 1, st.text, LV_OPA_40, std::max(1, s / 2));
                else
                    circle(layer, x + mark, cy, mark, k.c, LV_OPA_COVER, 0);
                text(layer, fs, st.muted, LV_OPA_COVER, k.t, x + pad, y);
                x += pad + textSize(fs, k.t).x + gap;
            }
    }

    if (data.empty()) {
        drawFixed();
        static const char *t = "No signal readings yet.";
        const lv_point_t sz = textSize(st.body, t);
        text(layer, st.body, st.muted, LV_OPA_COVER, t, px1 + (pw - sz.x) / 2, py1 + (ph - sz.y) / 2);
        return;
    }

    // the bubbles: area grows with packets (radius with the square root), against the busiest node shown; data is
    // already busiest first, so the big ones go down first and the small ones land on top
    // the biggest bubble: at most 14 units, smaller on a small plot, and smaller still in a crowd (past 12 points,
    // by the square root of the count) so the busy few never bury the rest
    const size_t n = std::min(data.size(), (size_t)kQPoints);
    const int rMin = 4 * s;
    int rMax = std::min({14 * s, ph / 12, pw / 24});
    if (n > 12)
        rMax = (int)(rMax * std::sqrt(12.0 / (double)n));
    rMax = std::max(rMin, rMax);
    const double top1 = std::sqrt((double)std::max<uint32_t>(1, data[0].packets));
    lv_area_t bub[kQPoints];
    int cxs[kQPoints], cys[kQPoints], exts[kQPoints];
    for (size_t i = 0; i < n; i++) {
        const QPoint &p = data[i];
        const double f = std::min(1.0, std::sqrt((double)p.packets) / top1);
        const int r = rMin + (int)std::lround((rMax - rMin) * f);
        const int ext = p.repeater ? r * 13 / 10 : r; // a diamond's tips reach a bit further for the same area
        // far enough in that the whole mark stays inside the plot, clear of the key and the axis numbers (a reading
        // at the very edge of the range moves in by at most the mark's own size)
        const int cx = clampi(xOf(p.rssi), px1 + ext + rim, std::max(px1 + ext + rim, px2 - ext - rim));
        const int cy = clampi(yOf(p.snr4), py1 + ext + rim, std::max(py1 + ext + rim, py2 - ext - rim));
        cxs[i] = cx, cys[i] = cy, exts[i] = ext;
        bub[i] = lv_area_t{cx - ext, cy - ext, cx + ext, cy + ext};
        const lv_color_t col = hopColour(st, p.hops);
        if (p.repeater)
            diamond(layer, cx, cy, ext, col, 110, rim);
        else
            circle(layer, cx, cy, r, col, 110, rim);
    }

    drawFixed();

    // the names, busiest first. Each goes beside its bubble where there's room: right, left, nudged up or down, above,
    // below, on a diagonal. Failing that, farther out (10 rings of 12 directions, nearest first) with a thin leader
    // line back to the bubble. A label never covers a bubble, another label, a leader or a zone or limit name (with a
    // small gap round those), and a leader never runs through another bubble, a label or another leader; a name is left
    // out only when no spot is free. The
    // placement is the same in every strip of a redraw (it never looks at the strip's clip), and all of it lives in
    // fixed arrays
    const int padX = 4 * s, padY = 1 * s, off = 3 * s, gapL = s, gapZ = 3 * s;
    lv_area_t box[kQPoints];
    bool has[kQPoints] = {}, lead[kQPoints] = {};
    int lx1[kQPoints], ly1[kQPoints], lx2[kQPoints], ly2[kQPoints]; // the leaders
    const int nZone = nFixed;                                         // taken[0..nZone): the zone and limit names
    auto grow = [](const lv_area_t &r, int g) { return lv_area_t{r.x1 - g, r.y1 - g, r.x2 + g, r.y2 + g}; };
    auto segHits = [](int x1, int y1, int x2, int y2, const lv_area_t &r) { // the segment meets r (Liang-Barsky)
        const double dx = x2 - x1, dy = y2 - y1;
        const double pp[4] = {-dx, dx, -dy, dy}, qq[4] = {(double)x1 - r.x1, (double)r.x2 - x1, (double)y1 - r.y1,
                                                         (double)r.y2 - y1};
        double t0 = 0, t1 = 1;
        for (int k = 0; k < 4; k++) {
            if (pp[k] == 0) {
                if (qq[k] < 0)
                    return false;
            } else if (pp[k] < 0) {
                t0 = std::max(t0, qq[k] / pp[k]);
            } else {
                t1 = std::min(t1, qq[k] / pp[k]);
            }
        }
        return t0 <= t1;
    };
    auto segCross = [](int ax, int ay, int bx, int by, int cx, int cy, int dx, int dy) { // two segments meet
        auto side = [](int64_t px, int64_t py, int64_t qx, int64_t qy, int64_t rx, int64_t ry) {
            const int64_t v = (qx - px) * (ry - py) - (qy - py) * (rx - px);
            return (v > 0) - (v < 0);
        };
        const int d1 = side(cx, cy, dx, dy, ax, ay), d2 = side(cx, cy, dx, dy, bx, by);
        const int d3 = side(ax, ay, bx, by, cx, cy), d4 = side(ax, ay, bx, by, dx, dy);
        if (d1 * d2 < 0 && d3 * d4 < 0)
            return true;
        auto on = [](int px, int py, int qx, int qy, int rx, int ry) { // r on segment pq (collinear)
            return std::min(px, qx) <= rx && rx <= std::max(px, qx) && std::min(py, qy) <= ry && ry <= std::max(py, qy);
        };
        return (!d1 && on(cx, cy, dx, dy, ax, ay)) || (!d2 && on(cx, cy, dx, dy, bx, by)) ||
               (!d3 && on(ax, ay, bx, by, cx, cy)) || (!d4 && on(ax, ay, bx, by, dx, dy));
    };
    // two leaders too close to tell apart: crossing, or one's end within g px of the other. Leaders are hairlines, so
    // two that pass within a pixel of each other read as one joined line on the screen, though they never meet; 2 px
    // keeps a visible gap without costing a crowd its labels
    auto segNear = [&](int ax, int ay, int bx, int by, int cx, int cy, int dx, int dy, int g) {
        if (segCross(ax, ay, bx, by, cx, cy, dx, dy))
            return true;
        auto dist2 = [](double px, double py, double x1, double y1, double x2, double y2) { // point to segment, squared
            const double vx = x2 - x1, vy = y2 - y1, l2 = vx * vx + vy * vy;
            const double t = l2 > 0 ? std::max(0.0, std::min(1.0, ((px - x1) * vx + (py - y1) * vy) / l2)) : 0.0;
            const double qx = x1 + t * vx - px, qy = y1 + t * vy - py;
            return qx * qx + qy * qy;
        };
        const double g2 = (double)g * g;
        return dist2(ax, ay, cx, cy, dx, dy) < g2 || dist2(bx, by, cx, cy, dx, dy) < g2 ||
               dist2(cx, cy, ax, ay, bx, by) < g2 || dist2(dx, dy, ax, ay, bx, by) < g2;
    };
    // 12 directions, the most natural first: right, left, then the diagonals, then straight up and down
    static const double kDir[12][2] = {{1, 0},       {-1, 0},     {0.87, -0.5}, {0.87, 0.5}, {-0.87, -0.5}, {-0.87, 0.5},
                                       {0.5, -0.87}, {0.5, 0.87}, {-0.5, -0.87}, {-0.5, 0.87}, {0, -1},      {0, 1}};
    for (size_t i = 0; i < n; i++) {
        const char *t = data[i].name.c_str();
        const lv_point_t sz = textSize(fs, t);
        const int w = sz.x + 2 * padX, h = sz.y + 2 * padY;
        if (!*t || w > pw / 2)
            continue;
        const int cx = cxs[i], cy = cys[i], e = exts[i];
        bool repeat = false; // the same name on the same spot already has its label: once is enough
        for (size_t k = 0; k < i && !repeat; k++)
            repeat = cxs[k] == cx && cys[k] == cy && data[k].name == data[i].name;
        if (repeat)
            continue;
        // is this spot free? (and, for a far one, its leader from (sx, sy) to the box's nearest point)
        auto freeAt = [&](const lv_area_t &bx, bool far, bool overBubbles, int &sx, int &sy, int &ex, int &ey) {
            if (!inside(bx, plot))
                return false;
            for (int k = 0; k < nZone; k++)
                if (overlaps(bx, grow(taken[k], gapZ)))
                    return false;
            for (size_t k = 0; k < n; k++)
                if (overlaps(bx, bub[k]) || (k < i && has[k] && overlaps(grow(bx, gapL), box[k])) ||
                    (k < i && lead[k] && segHits(lx1[k], ly1[k], lx2[k], ly2[k], bx)))
                    return false;
            if (!far)
                return true;
            ex = clampi(cx, bx.x1, bx.x2), ey = clampi(cy, bx.y1, bx.y2);
            const double dx = ex - cx, dy = ey - cy, len = std::sqrt(dx * dx + dy * dy);
            if (len < e + 2 * s)
                return false;
            sx = cx + (int)std::lround(dx / len * (e + rim)), sy = cy + (int)std::lround(dy / len * (e + rim));
            for (int k = 0; k < nZone; k++)
                if (segHits(sx, sy, ex, ey, taken[k]))
                    return false;
            for (size_t k = 0; k < n; k++)
                if ((!overBubbles && k != i && segHits(sx, sy, ex, ey, bub[k])) ||
                    (k < i && has[k] && segHits(sx, sy, ex, ey, box[k])) ||
                    (k < i && lead[k] && segNear(sx, sy, ex, ey, lx1[k], ly1[k], lx2[k], ly2[k], 2)))
                    return false; // a leader runs through no other bubble, label or leader
            return true;
        };
        int sx = 0, sy = 0, ex = 0, ey = 0;
        const int rx = cx + e + off, lxx = cx - e - off - w, my = cy - h / 2, dg = e * 7 / 10 + off;
        const int near[12][2] = {{rx, my},         {lxx, my},         {rx, my - h + 2 * s}, {rx, my + h - 2 * s},
                                 {lxx, my - h + 2 * s}, {lxx, my + h - 2 * s}, {cx - w / 2, cy - e - off - h},
                                 {cx - w / 2, cy + e + off}, {cx + dg, cy - dg - h}, {cx + dg, cy + dg},
                                 {cx - dg - w, cy - dg - h}, {cx - dg - w, cy + dg}};
        for (const auto &cd : near) {
            const lv_area_t bx{cd[0], cd[1], cd[0] + w - 1, cd[1] + h - 1};
            if (freeAt(bx, false, false, sx, sy, ex, ey)) {
                box[i] = bx, has[i] = true;
                break;
            }
        }
        // far out: first with a leader that crosses no other bubble, then (a crowd) one that may
        for (int pass = 0; pass < 2 && !has[i]; pass++)
        for (int ring = 1; ring <= 10 && !has[i]; ring++) {
            const int d = e + off + ring * h; // each ring a label's height farther out
            for (const auto &dir : kDir) {
                const int ax = cx + (int)std::lround(dir[0] * d), ay = cy + (int)std::lround(dir[1] * d);
                // the box hangs off the anchor on the far side (right of it going right, above it going up...), slid
                // back inside the plot when it would stick out
                int bx1 = dir[0] > 0.3 ? ax : dir[0] < -0.3 ? ax - w + 1 : ax - w / 2;
                int by1 = dir[1] > 0.3 ? ay : dir[1] < -0.3 ? ay - h + 1 : ay - h / 2;
                bx1 = clampi(bx1, px1, std::max(px1, px2 - w + 1)), by1 = clampi(by1, py1, std::max(py1, py2 - h + 1));
                const lv_area_t bx{bx1, by1, bx1 + w - 1, by1 + h - 1};
                if (freeAt(bx, true, pass == 1, sx, sy, ex, ey)) {
                    box[i] = bx, has[i] = lead[i] = true;
                    lx1[i] = sx, ly1[i] = sy, lx2[i] = ex, ly2[i] = ey;
                    break;
                }
            }
        }
    }
    // drawn: the leaders first, then the labels over them, each on a dark backing so the grid never cuts the letters
    for (size_t i = 0; i < n; i++)
        if (lead[i])
            line(layer, lx1[i], ly1[i], lx2[i], ly2[i], st.muted, thin, LV_OPA_80);
    for (size_t i = 0; i < n; i++)
        if (has[i]) {
            fillRect(layer, box[i].x1, box[i].y1, box[i].x2, box[i].y2, st.bg, LV_OPA_80, 3 * s);
            text(layer, fs, st.text, LV_OPA_COVER, data[i].name.c_str(), box[i].x1 + padX, box[i].y1 + padY);
        }
    // what a click picks: the marks, then the labels over them (a label wins where it covers a mark)
    for (size_t i = 0; i < n; i++)
        hits.add(a, bub[i], (int)i, 0);
    for (size_t i = 0; i < n; i++)
        if (has[i])
            hits.add(a, box[i], (int)i, 1);
    if (qualityPlacedForTest) {
        for (size_t i = 0; i < n; i++) {
            qualityPlacedForTest(0, (int)i, bub[i]);
            if (has[i])
                qualityPlacedForTest(lead[i] ? 3 : 2, (int)i, box[i]);
            if (lead[i])
                qualityPlacedForTest(4, (int)i, lv_area_t{lx1[i], ly1[i], lx2[i], ly2[i]});
        }
        for (int k = 0; k < nZone; k++)
            qualityPlacedForTest(1, k, taken[k]);
    }
}

Pick QualityChart::pick(int x, int y) const
{
    Pick p;
    if (!o)
        return p;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    if (const auto *h = hits.at(x - a.x1, y - a.y1))
        if (h->index >= 0 && (size_t)h->index < data.size()) {
            p.kind = Pick::NODE;
            p.index = h->index;
            p.key = data[(size_t)h->index].key;
        }
    return p;
}

} // namespace ins
} // namespace hz
