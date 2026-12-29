// Hoptics Zero: the Insights page's "mix and limits" card (see zero_insights.h). Left: a donut of the packet types
// heard, the busiest first, the total in its middle and a legend beside it (count and share). Right: up to three
// bullet graphs, each a value against its range with a reference mark (a limit, or your usual) and a plain note.
// MIT licence, see LICENSE.
//
// Everything in Mix is outside input: names and labels come from the builder (types from the air), counts up to
// UINT32_MAX, values any int. Nothing here trusts them: lists are capped, sums are 64-bit, ranges are checked before
// any division, every value is clamped onto its bar, and every name is cleaned and cut in set().
#include "zero_insights.h"
#include <algorithm>
#include <cmath>
#include <cinttypes>
#include <cstdio>
#include <cstring>

namespace hz
{
namespace ins
{
namespace
{
constexpr size_t kNameBytes = 32, kNoteBytes = 96;

int clampi(int64_t v, int64_t lo, int64_t hi)
{
    return (int)(v < lo ? lo : v > hi ? hi : v);
}

bool meets(const lv_area_t &a, const lv_area_t &b)
{
    return a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2;
}

int textW(const lv_font_t *f, const char *t)
{
    lv_point_t p{0, 0};
    lv_text_get_size(&p, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

// "987", "12,345", "123,456", then "1.24M", "21.5G": a count that stays short whatever it is
void fmtCount(char *b, size_t n, uint64_t v)
{
    if (v < 1000000) {
        if (v < 1000)
            snprintf(b, n, "%" PRIu64, v);
        else
            snprintf(b, n, "%" PRIu64 ",%03" PRIu64, v / 1000, v % 1000);
        return;
    }
    static const char unit[] = "MGTPE";
    double d = (double)v / 1e6;
    int u = 0;
    while (d >= 999.5 && u < 4)
        d /= 1000.0, u++;
    snprintf(b, n, d < 9.995 ? "%.2f%c" : d < 99.95 ? "%.1f%c" : "%.0f%c", d, unit[u]);
}

// a value in tenths: "18.5", "25" (the decimal only when there is one), any int (INT_MIN included)
void fmtTenths(char *b, size_t n, int v10, const std::string &unit)
{
    const int64_t v = v10;
    const uint64_t m = (uint64_t)(v < 0 ? -v : v);
    if (m % 10)
        snprintf(b, n, "%s%" PRIu64 ".%" PRIu64 "%s", v < 0 ? "-" : "", m / 10, m % 10, unit.c_str());
    else
        snprintf(b, n, "%s%" PRIu64 "%s", v < 0 ? "-" : "", m / 10, unit.c_str());
}

// one line of text in box, clipped to it; nothing at all when the box misses the strip being drawn. local: the text
// lives on the caller's stack, so LVGL keeps its own copy until the task runs
void text(lv_layer_t *layer, const lv_area_t &box, const char *t, const lv_font_t *f, lv_color_t c,
          lv_text_align_t align, bool local)
{
    const lv_area_t keep = layer->_clip_area;
    if (!t[0] || box.x1 > box.x2 || box.y1 > box.y2 || !meets(box, keep))
        return;
    const int lh = lv_font_get_line_height(f);
    lv_area_t a = box;
    a.y1 = box.y1 + ((box.y2 - box.y1 + 1) - lh) / 2;
    a.y2 = a.y1 + lh - 1;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.text = t;
    d.text_local = local;
    d.font = f;
    d.color = c;
    d.align = align;
    d.flag = LV_TEXT_FLAG_EXPAND; // one line, never wrapped
    layer->_clip_area = {std::max(keep.x1, box.x1), std::max(keep.y1, box.y1), std::min(keep.x2, box.x2),
                         std::min(keep.y2, box.y2)};
    lv_draw_label(layer, &d, &a);
    layer->_clip_area = keep;
}

void fill(lv_layer_t *layer, int x1, int y1, int x2, int y2, lv_color_t c, lv_opa_t opa, int radius = 0)
{
    const lv_area_t r{x1, y1, x2, y2};
    if (x2 < x1 || y2 < y1 || !meets(r, layer->_clip_area))
        return;
    lv_draw_fill_dsc_t d;
    lv_draw_fill_dsc_init(&d);
    d.color = c;
    d.opa = opa;
    d.radius = radius;
    lv_draw_fill(layer, &d, &r);
}

void arc(lv_layer_t *layer, int cx, int cy, int r, int width, int start, int end, lv_color_t c, lv_opa_t opa)
{
    const lv_area_t box{cx - r, cy - r, cx + r, cy + r};
    if (r <= 0 || width <= 0 || !meets(box, layer->_clip_area))
        return;
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = c;
    d.opa = opa;
    d.width = width;
    d.center = {cx, cy};
    d.radius = (uint16_t)r;
    d.start_angle = start;
    d.end_angle = end;
    lv_draw_arc(layer, &d);
}

// s (already clean) cut on whole characters, with "...", until it fits maxW px ("" when not even that fits)
std::string fit(const std::string &s, const lv_font_t *f, int maxW)
{
    if (maxW <= 0)
        return std::string();
    if (textW(f, s.c_str()) <= maxW)
        return s;
    size_t lo = 0, hi = s.size(); // the longest cut that fits is in [lo, hi)
    while (hi - lo > 1) {
        const size_t mid = (lo + hi) / 2;
        if (textW(f, screenName(s, mid).c_str()) <= maxW)
            lo = mid;
        else
            hi = mid;
    }
    std::string r = screenName(s, lo);
    return textW(f, r.c_str()) <= maxW ? r : std::string();
}

// s (already clean) on at most two lines of maxW px: broken at the last space that lets the first line fit (or cut
// on a character when one word is too long), the rest on the second line, cut with "..." if it still doesn't fit
void wrap2(const std::string &s, const lv_font_t *f, int maxW, std::string &l1, std::string &l2)
{
    l2.clear();
    if (maxW <= 0) {
        l1.clear();
        return;
    }
    if (textW(f, s.c_str()) <= maxW) {
        l1 = s;
        return;
    }
    size_t cut = std::string::npos;
    for (size_t i = s.find(' '); i != std::string::npos; i = s.find(' ', i + 1)) {
        if (textW(f, s.substr(0, i).c_str()) > maxW)
            break;
        cut = i;
    }
    if (cut == std::string::npos) { // one long word: as much of it as fits, then the rest
        l1 = fit(s, f, maxW);
        const size_t used = l1.size() > 3 ? l1.size() - 3 : 0; // "..." added by the cut
        l1 = s.substr(0, used);
        l2 = fit(s.substr(used), f, maxW);
        return;
    }
    l1 = s.substr(0, cut);
    l2 = fit(s.substr(cut + 1), f, maxW);
}

// a name fit to draw: control characters out, broken UTF-8 out, cut on a whole character, only what the font has.
// Without a font yet (before create()) the font check waits for create(): checking against LVGL's default font
// would drop an emoji the real one has, for good
std::string clean(const std::string &s, size_t cap, const lv_font_t *f)
{
    const std::string c = screenName(s, cap);
    return f ? fontSafe(c, f) : c;
}
} // namespace

lv_obj_t *MixChart::create(lv_obj_t *parent, int w, int h, const Style &s)
{
    // made again (a layout rebuilt): the old object lets go of this chart first, so it never draws it again and its
    // later delete can't clear the new object
    if (o)
        lv_obj_remove_event_cb_with_user_data(o, nullptr, this);
    st = s;
    st.scale = clampi(st.scale, 1, 8);
    o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, std::max(1, w), std::max(1, h));
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_add_event_cb(o, onDraw, LV_EVENT_DRAW_MAIN, this);
    lv_obj_add_event_cb(o, onDraw, LV_EVENT_DELETE, this);
    // data handed in before there was a font: cleaned again against this one
    const Mix keep = std::move(data);
    data = Mix();
    set(keep);
    return o;
}

void MixChart::set(const Mix &m)
{
    // worked out here (every few seconds), not on every strip of every frame: empty slices dropped, the busiest
    // first, at most kMixSlices ("Other" takes in the rest, and keeps its place at the end), at most kGauges gauges,
    // every name and label cleaned. Compared after, so the same data asks for no redraw
    const lv_font_t *f = st.small; // null before create(): see clean()
    Mix next;
    next.windowS = m.windowS;
    uint64_t other = 0;
    for (const MixSlice &s : m.slices) {
        if (!s.packets)
            continue;
        MixSlice c;
        c.name = clean(s.name, kNameBytes, f);
        if (c.name.empty())
            c.name = "(unnamed)";
        c.packets = s.packets;
        if (c.name == "Other")
            other += c.packets;
        else
            next.slices.push_back(std::move(c));
    }
    std::stable_sort(next.slices.begin(), next.slices.end(),
                     [](const MixSlice &a, const MixSlice &b) { return a.packets > b.packets; });
    const size_t room = other || next.slices.size() > (size_t)kMixSlices ? kMixSlices - 1 : kMixSlices;
    for (size_t i = room; i < next.slices.size(); i++)
        other += next.slices[i].packets;
    if (next.slices.size() > room)
        next.slices.resize(room);
    if (other)
        next.slices.push_back({"Other", (uint32_t)std::min<uint64_t>(other, UINT32_MAX)});
    for (const Gauge &g : m.gauges) {
        if (next.gauges.size() >= (size_t)kGauges)
            break;
        Gauge c = g;
        c.label = clean(g.label, kNameBytes, f);
        // a unit keeps its leading space (" dBm"), which the cleaning would trim
        c.unit = clean(g.unit, 12, f);
        if (!c.unit.empty() && !g.unit.empty() && g.unit[0] == ' ')
            c.unit = " " + c.unit;
        c.markLabel = clean(g.markLabel, kNameBytes, f);
        c.note = clean(g.note, kNoteBytes, f);
        next.gauges.push_back(std::move(c));
    }
    if (same(next, data))
        return;
    // kept even without an object (not made yet, or deleted while the layout is rebuilt), so the next one shows it.
    // Names are drawn straight from data (text_local 0): it only changes here, outside a refresh
    std::swap(data, next);
    if (o)
        lv_obj_invalidate(o);
}

void MixChart::onDraw(lv_event_t *e)
{
    MixChart *c = (MixChart *)lv_event_get_user_data(e);
    // only this chart's current object counts: an older one (create() called again) is not ours to clear or draw
    if (!c || !c->o || lv_event_get_current_target_obj(e) != c->o)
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
    // nothing drawn outside the object, whatever the numbers say
    const lv_area_t keep = layer->_clip_area;
    if (!meets(keep, a))
        return;
    layer->_clip_area = {std::max(keep.x1, a.x1), std::max(keep.y1, a.y1), std::min(keep.x2, a.x2),
                         std::min(keep.y2, a.y2)};
    c->draw(layer, a);
    layer->_clip_area = keep;
}

void MixChart::draw(lv_layer_t *layer, const lv_area_t &a)
{
    rows.clear(), dR = 0, dN = 0; // what pick() reads, noted below as the mix is laid out
    const lv_font_t *fS = st.small ? st.small : LV_FONT_DEFAULT, *fB = st.body ? st.body : fS,
                    *fH = st.head ? st.head : fB;
    const int u = st.scale;
    const int W = a.x2 - a.x1 + 1, H = a.y2 - a.y1 + 1;
    const int lhS = lv_font_get_line_height(fS), lhB = lv_font_get_line_height(fB), lhH = lv_font_get_line_height(fH);
    char b[64];

    bool known = false;
    for (const Gauge &g : data.gauges)
        known = known || g.have;
    if (data.slices.empty() && !known) {
        text(layer, a, "Nothing to show yet.", fB, st.muted, LV_TEXT_ALIGN_CENTER, false);
        return;
    }

    // the split: the donut, then its legend as wide as its longest name needs, then the gauges in the rest. The
    // gauges keep at least 38% of the width; when that squeezes the left, the donut shrinks first (to 16% of the
    // width), and only then are names cut
    const int gap = 16 * u;
    int d = std::max(0, std::min(H - 4 * u, W * 24 / 100)); // the donut's size
    int nameW = 0, cntW = 0, pctW = textW(fS, "100%");
    for (const MixSlice &s : data.slices) {
        nameW = std::max(nameW, textW(fS, s.name.c_str()));
        fmtCount(b, sizeof b, s.packets);
        cntW = std::max(cntW, textW(fS, b));
    }
    const int legendW = 8 * u + 6 * u + nameW + 2 + 8 * u + cntW + 2 + 8 * u + pctW + 2;
    const int leftMax = W - gap - W * 38 / 100;
    if (4 * u + d + 12 * u + legendW > leftMax)
        d = std::max(std::min(d, W * 16 / 100), leftMax - legendW - 16 * u);
    const int leftW = std::min(leftMax, 4 * u + d + 12 * u + legendW), rx1 = a.x1 + leftW + gap;

    // ---- the mix ----
    {
        uint64_t total = 0;
        for (const MixSlice &s : data.slices)
            total += s.packets;
        const int n = (int)data.slices.size();
        const int r = d / 2, ring = std::max(2, r * 30 / 100);
        const int cx = a.x1 + r + 2 * u, cy = a.y1 + H / 2;
        if (r > 8 && total) {
            dCx = cx - a.x1, dCy = cy - a.y1, dR = r, dRing = ring;
        }
        if (r > 8) {
            if (!total) {
                arc(layer, cx, cy, r, ring, 0, 360, st.line, LV_OPA_COVER);
            } else {
                // whole degrees (LVGL's angles are integers here): a 2-degree gap after each slice, every slice at
                // least 2 degrees so a rare type still shows, the rest shared out by count (cumulative rounding, so the
                // slices always close the circle)
                const lv_color_t cyc[6] = {st.cyan, st.green, st.blue, st.violet, st.amber, st.red};
                const int g = n > 1 ? 2 : 0, minDeg = 2, share = 360 - n * (g + minDeg);
                uint64_t cum = 0;
                int start = 270; // twelve o'clock, then clockwise
                int prevEnd = 0;
                for (int i = 0; i < n; i++) {
                    cum += data.slices[(size_t)i].packets;
                    const int end = (int)((cum * (uint64_t)share + total / 2) / total); // cumulative share, 0..share
                    const int sweep = minDeg + end - prevEnd;
                    prevEnd = end;
                    const bool other = data.slices[(size_t)i].name == "Other" && i == n - 1;
                    const int s0 = start % 360, s1 = (start + sweep) % 360;
                    if (i < kMixSlices) {
                        dStart[(size_t)i] = n == 1 ? 0 : s0, dSweep[(size_t)i] = n == 1 ? 360 : sweep;
                        dN = i + 1;
                    }
                    if (n == 1)
                        arc(layer, cx, cy, r, ring, 0, 360, cyc[0], LV_OPA_COVER);
                    else
                        arc(layer, cx, cy, r, ring, s0, s1, other ? st.muted : cyc[i % 6], LV_OPA_COVER);
                    start += sweep + g;
                }
            }
            // the total in the middle, and what it covers under it
            fmtCount(b, sizeof b, total);
            const int inner = 2 * (r - ring) - 2 * u;
            text(layer, {cx - inner / 2, cy - lhH + u, cx + inner / 2, cy + u}, b, fH, st.text, LV_TEXT_ALIGN_CENTER, true);
            // (divided before rounding, so UINT64_MAX can't wrap; past 99 days it says only "packets")
            const uint64_t w = data.windowS;
            if (!w || w / 86400 > 99)
                snprintf(b, sizeof b, "packets");
            else if (w < 5400)
                snprintf(b, sizeof b, "packets, %" PRIu64 " min", w / 60 + (w % 60 >= 30));
            else if (w < 172800)
                snprintf(b, sizeof b, "packets, %" PRIu64 " h", w / 3600 + (w % 3600 >= 1800));
            else
                snprintf(b, sizeof b, "packets, %" PRIu64 " days", w / 86400 + (w % 86400 >= 43200));
            const std::string under = fit(b, fS, inner);
            text(layer, {cx - inner / 2, cy + u, cx + inner / 2, cy + u + lhS}, under.c_str(), fS, st.muted,
                 LV_TEXT_ALIGN_CENTER, true);
        }

        // the legend beside it: swatch, name, count, share
        const int lx1 = cx + r + 12 * u, lx2 = a.x1 + leftW - 1;
        const int rowH = lhS + 6 * u;
        // the share: rounded, "<1%" for a sliver (tenths of a % first, so 0.4% isn't shown as 0%)
        auto share = [&](char *pc, size_t cap, uint32_t v) {
            const uint64_t p10 = total ? ((uint64_t)v * 1000 + total / 2) / total : 0;
            if (p10 < 5)
                snprintf(pc, cap, "<1%%");
            else
                snprintf(pc, cap, "%" PRIu64 "%%", (p10 + 5) / 10);
        };
        // the count and share columns as wide as their widest entry, the names get the rest
        int cw = 0, pw = 0;
        for (const MixSlice &s : data.slices) {
            char t[24];
            fmtCount(t, sizeof t, s.packets);
            cw = std::max(cw, textW(fS, t));
            share(t, sizeof t, s.packets);
            pw = std::max(pw, textW(fS, t));
        }
        if (n && lx2 - lx1 > 40 * u) {
            const int top = cy - n * rowH / 2;
            const lv_color_t cyc[6] = {st.cyan, st.green, st.blue, st.violet, st.amber, st.red};
            for (int i = 0; i < n; i++) {
                const MixSlice &s = data.slices[(size_t)i];
                const int y1 = top + i * rowH, y2 = y1 + rowH - 1;
                if (y1 < a.y1 || y2 > a.y2)
                    continue;
                rows.add(a, {lx1, y1, lx2, y2}, i);
                if (!meets({lx1, y1, lx2, y2}, layer->_clip_area))
                    continue;
                const bool other = s.name == "Other" && i == n - 1;
                const int sw = 8 * u, sy = y1 + (rowH - sw) / 2;
                fill(layer, lx1, sy, lx1 + sw - 1, sy + sw - 1, other ? st.muted : cyc[i % 6], LV_OPA_COVER, 2 * u);
                char pc[24];
                share(pc, sizeof pc, s.packets);
                // right-aligned boxes end 2 px early: a glyph can overhang its advance a little
                const int px2 = lx2, px1 = px2 - pw - 2, cx2 = px1 - 8 * u, cx1 = cx2 - cw - 2;
                text(layer, {px1, y1, px2, y2}, pc, fS, st.muted, LV_TEXT_ALIGN_RIGHT, true);
                fmtCount(b, sizeof b, s.packets);
                text(layer, {cx1, y1, cx2, y2}, b, fS, st.text, LV_TEXT_ALIGN_RIGHT, true);
                const int nx1 = lx1 + sw + 6 * u, nx2 = cx1 - 8 * u;
                const std::string nm = fit(s.name, fS, nx2 - nx1 - 2);
                text(layer, {nx1, y1, nx2, y2}, nm.c_str(), fS, st.text, LV_TEXT_ALIGN_LEFT, true);
            }
        }
    }

    // ---- the limits ----
    {
        const int x1 = rx1, x2 = a.x2 - 2 * u; // a margin: glyphs overhang a little
        const int n = (int)std::min(data.gauges.size(), (size_t)kGauges);
        if (!n) {
            text(layer, {x1, a.y1, x2, a.y2}, "No limits known yet.", fS, st.muted, LV_TEXT_ALIGN_CENTER, false);
            return;
        }
        // each gauge: label and value on one line; then, when known, the bar, the mark's label and the note (two lines
        // at most). One not known yet is its label with "not known yet" under it, then its note: little room, and the
        // label gets the whole line. The heights are worked
        // out first, then the stack is spread down the half with an even gap (centred when there is room to spare)
        const int barH = 10 * u, rowH = std::max(lhB, lhH), w = x2 - x1 + 1;
        std::string n1[kGauges], n2[kGauges];
        int hgt[kGauges], total = 0;
        for (int i = 0; i < n; i++) {
            const Gauge &g = data.gauges[(size_t)i];
            wrap2(g.note, fS, w - 2, n1[i], n2[i]);
            const int noteH = (n1[i].empty() ? 0 : lhS) + (n2[i].empty() ? 0 : lhS);
            hgt[i] = g.have ? rowH + 4 * u + barH + 4 * u + lhS + 2 * u + noteH : lhB + lhS + noteH;
            total += hgt[i];
        }
        // too tall for the half: the notes go back to one line each (cut with "...") before any gauge is left out
        if (total + 6 * u * (n - 1) > H)
            for (int i = 0; i < n; i++)
                if (!n2[i].empty()) {
                    n1[i] = fit(data.gauges[(size_t)i].note, fS, w - 2);
                    n2[i].clear();
                    hgt[i] -= lhS, total -= lhS;
                }
        const int spare = H - total, gapY = n > 1 ? std::clamp(spare / (n - 1), 6 * u, 24 * u) : 0;
        int y = a.y1 + std::max(0, (H - total - gapY * (n - 1)) / 2);
        for (int i = 0; i < n; y += hgt[i] + gapY, i++) {
            const Gauge &g = data.gauges[(size_t)i];
            if (y + hgt[i] - 1 > a.y2)
                break; // no room for it whole
            if (!meets({x1, y, x2, y + hgt[i] - 1}, layer->_clip_area))
                continue;
            if (!g.have) {
                const std::string label = fit(g.label, fB, w - 2);
                text(layer, {x1, y, x2, y + lhB - 1}, label.c_str(), fB, st.muted, LV_TEXT_ALIGN_LEFT, true);
                text(layer, {x1, y + lhB, x2, y + lhB + lhS - 1}, "not known yet", fS, st.muted, LV_TEXT_ALIGN_LEFT, false);
                text(layer, {x1, y + lhB + lhS, x2, y + lhB + 2 * lhS - 1}, n1[i].c_str(), fS, st.muted,
                     LV_TEXT_ALIGN_LEFT, true);
                const int y2 = y + lhB + (n1[i].empty() ? 1 : 2) * lhS; // a lone second line takes the first's place
                text(layer, {x1, y2, x2, y2 + lhS - 1}, n2[i].c_str(), fS, st.muted,
                     LV_TEXT_ALIGN_LEFT, true);
                continue;
            }
            // the value on the right, the label in what's left of the line
            fmtTenths(b, sizeof b, g.value10, g.unit);
            const int vw = std::min(w, textW(fH, b));
            text(layer, {x2 - vw - 2, y, x2, y + rowH - 1}, b, fH, st.text, LV_TEXT_ALIGN_RIGHT, true);
            const std::string label = fit(g.label, fB, x2 - vw - 12 * u - x1);
            text(layer, {x1, y, x2 - vw - 8 * u, y + rowH - 1}, label.c_str(), fB, st.text, LV_TEXT_ALIGN_LEFT, true);
            int ny;
            {
                // the bar: lo..hi, in three faint bands; the value from lo; the mark across it (when there is one)
                const int by1 = y + rowH + 4 * u, by2 = by1 + barH - 1;
                const int64_t lo = std::min(g.lo10, g.hi10), hi = std::max(g.lo10, g.hi10);
                if (hi > lo) {
                    // the bar sits in from both ends by the mark's half width, so a mark at either end stays whole
                    const int bx1 = x1 + u, bx2 = x2 - u, bw = bx2 - bx1 + 1;
                    auto xOf = [&](int64_t v) { // v clamped onto the bar, then 0..bw in 64 bits (no overflow)
                        v = v < lo ? lo : v > hi ? hi : v;
                        return bx1 + (int)((v - lo) * (bw - 1) / (hi - lo));
                    };
                    for (int k = 0; k < 3; k++)
                        fill(layer, bx1 + bw * k / 3, by1, bx1 + bw * (k + 1) / 3 - 1, by2, st.muted,
                             (lv_opa_t)(26 + 18 * k));
                    const int vx = xOf(g.value10);
                    fill(layer, bx1, by1 + barH / 4, vx, by2 - barH / 4, st.cyan, LV_OPA_COVER, u);
                    // the mark's label: under the mark, kept whole inside the half; with no mark yet (haveMark false)
                    // no line is drawn and the label, saying why, sits at the bar's start
                    int mx = x1;
                    if (g.haveMark) {
                        mx = xOf(g.mark10);
                        fill(layer, mx - u, by1 - 3 * u, mx + u, by2 + 3 * u, st.text, LV_OPA_COVER);
                    }
                    const std::string ml = fit(g.markLabel, fS, w - 2);
                    const int mw = textW(fS, ml.c_str());
                    const int mlx = g.haveMark ? clampi(mx - mw / 2, x1, std::max(x1, x2 - mw - 2)) : x1;
                    text(layer, {mlx, by2 + 4 * u, std::min(x2, mlx + mw + 2), by2 + 4 * u + lhS - 1}, ml.c_str(), fS,
                         st.muted, LV_TEXT_ALIGN_LEFT, true);
                } else {
                    text(layer, {x1, by1, x2, by2 + 4 * u + lhS - 1}, "no range to show it against", fS, st.muted,
                         LV_TEXT_ALIGN_LEFT, false);
                }
                ny = by2 + 4 * u + lhS + 2 * u;
            }
            text(layer, {x1, ny, x2, ny + lhS - 1}, n1[i].c_str(), fS, st.muted, LV_TEXT_ALIGN_LEFT, true);
            if (!n1[i].empty())
                ny += lhS; // (a lone second line, on a chart too narrow for a first, takes the first's place)
            text(layer, {x1, ny, x2, ny + lhS - 1}, n2[i].c_str(), fS, st.muted, LV_TEXT_ALIGN_LEFT, true);
        }
    }
}

Pick MixChart::pick(int x, int y) const
{
    Pick p;
    if (!o)
        return p;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int rx = x - a.x1, ry = y - a.y1;
    int i = -1;
    if (const auto *h = rows.at(rx, ry))
        i = h->index;
    if (i < 0 && dR > 0 && dN > 0) { // on the ring: the slice whose arc holds the point's angle
        const int64_t dx = rx - dCx, dy = ry - dCy, d2 = dx * dx + dy * dy;
        const int64_t rIn = std::max(0, dR - dRing);
        if (d2 <= (int64_t)dR * dR && d2 >= rIn * rIn) {
            // degrees clockwise from 3 o'clock (y runs down the screen), as LVGL draws the arcs
            int deg = (int)std::lround(std::atan2((double)dy, (double)dx) * 180.0 / 3.14159265358979);
            deg = (deg % 360 + 360) % 360;
            for (int k = 0; k < dN && i < 0; k++)
                if ((deg - dStart[(size_t)k] + 360) % 360 <= dSweep[(size_t)k])
                    i = k;
        }
    }
    if (i >= 0 && (size_t)i < data.slices.size()) {
        p.kind = Pick::SLICE;
        p.index = i;
        p.key = data.slices[(size_t)i].name;
    }
    return p;
}

} // namespace ins
} // namespace hz
