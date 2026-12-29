// Hoptics Zero: the Insights page's traffic chart (see zero_insights.h). The last 24 hours, an hour a column, the
// newest on the right: packets an hour stacked by how they reached us (heard direct at the bottom, then through one
// repeater, then through two or more), with the noise floor as a line on its own axis on the right. MIT licence, see
// LICENSE.
//
// Everything in Traffic is outside input: counts from the radio (up to UINT32_MAX each, so the stacks are summed in
// 64 bits), noise readings (any int16; 0 means none), nowHour from the clock (any int). Nothing divides by zero,
// nothing indexes past an array, and nothing is drawn outside the chart's own box.
//
// The areas are steps, an hour wide: a count is the whole hour's, so a flat top across its column says just that (a
// sloped line between hour centres would draw readings that were never taken). It is also the cheap way to fill:
// one rectangle per hour per layer (72 at most), side by side and never overlapping, so a see-through layer has an
// even tint with no seams, where triangles or per-pixel slices cost more and seam where they meet.
#include "zero_insights.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace hz
{
namespace ins
{
namespace
{
constexpr int kNoiseMin = -140, kNoiseMax = -40; // a reading outside is pulled in to the edge
constexpr lv_opa_t kAreaOpa = 128;               // about half: the grid shows through, the layers stay apart

// a count in at most five characters or so: 999, 1.2k, 34k, 5.6M, 13G (a stack of three UINT32_MAX is about 13G)
void compact(uint64_t v, char *out, size_t cap)
{
    static const char *unit[] = {"", "k", "M", "G", "T"};
    if (v < 1000) {
        snprintf(out, cap, "%u", (unsigned)v);
        return;
    }
    int u = 0;
    double d = (double)v;
    while (d >= 999.5 && u < 4) { // 999.5k and up would print as "1000k": it moves up a unit
        d /= 1000.0;
        u++;
    }
    snprintf(out, cap, d < 9.95 ? "%.1f%s" : "%.0f%s", d, unit[u]);
}

int textWidth(const char *t, const lv_font_t *f)
{
    lv_point_t p;
    lv_text_get_size(&p, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

bool meets(const lv_area_t &a, const lv_area_t &b)
{
    return a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2;
}

// the layer's clip narrowed to box for as long as this lives (a label never spills out of its place)
struct Clip {
    lv_layer_t *layer;
    lv_area_t saved;
    bool empty = false;
    Clip(lv_layer_t *l, const lv_area_t &box) : layer(l), saved(l->_clip_area)
    {
        lv_area_t c = saved;
        c.x1 = std::max(c.x1, box.x1);
        c.y1 = std::max(c.y1, box.y1);
        c.x2 = std::min(c.x2, box.x2);
        c.y2 = std::min(c.y2, box.y2);
        empty = c.x1 > c.x2 || c.y1 > c.y2;
        if (!empty)
            layer->_clip_area = c;
    }
    ~Clip() { layer->_clip_area = saved; }
};

// one line of text in box (aligned left, right or centre, centred top to bottom), clipped to box. The text is copied
// by LVGL (text_local): t is a buffer on the caller's stack, gone before the draw task runs
void text(lv_layer_t *layer, const lv_area_t &box, const char *t, const lv_font_t *f, lv_color_t c,
          lv_text_align_t align)
{
    if (!t[0] || box.x1 > box.x2 || box.y1 > box.y2)
        return;
    Clip clip(layer, box);
    if (clip.empty)
        return; // nothing of it in this strip
    const int lh = lv_font_get_line_height(f);
    lv_area_t a = box;
    a.y1 = box.y1 + ((box.y2 - box.y1 + 1) - lh) / 2;
    a.y2 = a.y1 + lh - 1;
    if (align == LV_TEXT_ALIGN_RIGHT && a.x2 - 2 >= a.x1)
        a.x2 -= 2; // a glyph can reach a pixel or two past its advance: the last letter is never shaved
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.text = t;
    d.text_length = (uint32_t)strlen(t);
    d.text_local = 1;
    d.font = f;
    d.color = c;
    d.align = align;
    d.flag = LV_TEXT_FLAG_EXPAND; // one line, never wrapped (the clip trims anything over)
    lv_draw_label(layer, &d, &a);
}

void fill(lv_layer_t *layer, int x1, int y1, int x2, int y2, lv_color_t c, lv_opa_t opa)
{
    const lv_area_t r = {x1, y1, x2, y2};
    if (x1 > x2 || y1 > y2 || !meets(r, layer->_clip_area))
        return; // empty, or not in this strip
    lv_draw_fill_dsc_t d;
    lv_draw_fill_dsc_init(&d);
    d.color = c;
    d.opa = opa;
    lv_draw_fill(layer, &d, &r);
}

void line(lv_layer_t *layer, int x1, int y1, int x2, int y2, lv_color_t c, int w)
{
    const lv_area_t box = {std::min(x1, x2) - w, std::min(y1, y2) - w, std::max(x1, x2) + w, std::max(y1, y2) + w};
    if (!meets(box, layer->_clip_area))
        return;
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1.x = x1, d.p1.y = y1, d.p2.x = x2, d.p2.y = y2;
    d.color = c;
    d.width = w;
    d.round_start = d.round_end = 1;
    lv_draw_line(layer, &d);
}

// a round step for an axis: 1, 2 or 5 times a power of ten, the smallest with at most `ticks` steps up to max
uint64_t niceStep(uint64_t max, int ticks)
{
    uint64_t step = 1;
    for (;;) {
        for (uint64_t m : {1, 2, 5}) {
            const uint64_t s = step * m;
            if (max / s < (uint64_t)ticks || (max / s == (uint64_t)ticks && max % s == 0))
                return s;
        }
        if (step > UINT64_MAX / 10)
            return step; // can't happen for these counts (at most 3 x UINT32_MAX)
        step *= 10;
    }
}
} // namespace

lv_obj_t *TrafficChart::create(lv_obj_t *parent, int w, int h, const Style &s)
{
    if (o) // made again (a new layout): the old object, while it lasts, no longer draws or reports to this chart
        lv_obj_remove_event_cb_with_user_data(o, onDraw, this);
    st = s;
    st.scale = std::clamp(st.scale, 1, 8);
    o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, std::max(1, w), std::max(1, h));
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_add_event_cb(o, onDraw, LV_EVENT_ALL, this);
    return o;
}

void TrafficChart::set(const Traffic &t)
{
    if (same(t, data))
        return;
    data = t; // kept with no object too (not made yet, or deleted while the layout is rebuilt): the next one shows it
    if (o)
        lv_obj_invalidate(o);
}

void TrafficChart::onDraw(lv_event_t *e)
{
    TrafficChart *self = (TrafficChart *)lv_event_get_user_data(e);
    if (!self || !self->o || lv_event_get_current_target_obj(e) != self->o)
        return; // an object this chart no longer draws (create() was called again)
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_DELETE) {
        self->o = nullptr; // the object is gone: set() and the destructor must not touch it again
        return;
    }
    if (code != LV_EVENT_DRAW_MAIN)
        return;
    lv_layer_t *layer = lv_event_get_layer(e);
    if (!layer)
        return;
    lv_area_t a;
    lv_obj_get_coords(self->o, &a);
    // nothing drawn outside the chart's own box, whatever the numbers say (the clip goes back when this returns)
    Clip clip(layer, a);
    if (!clip.empty)
        self->draw(layer, a);
}

void TrafficChart::draw(lv_layer_t *layer, const lv_area_t &a)
{
    gW = 0; // the plot pick() reads, noted below once laid out
    const lv_font_t *f = st.small ? st.small : st.body ? st.body : LV_FONT_DEFAULT;
    const int u = st.scale, lh = lv_font_get_line_height(f);
    char t[32];

    // the stacks, in 64 bits; the noise readings kept (0: none), pulled into range
    uint64_t stack[24], top = 0;
    int nNoise = 0, nMin = 0, nMax = 0;
    int16_t noise[24];
    for (int i = 0; i < 24; i++) {
        stack[i] = (uint64_t)data.direct[(size_t)i] + data.one[(size_t)i] + data.more[(size_t)i];
        top = std::max(top, stack[i]);
        const int v = data.noise[(size_t)i];
        noise[i] = v == 0 ? 0 : (int16_t)std::clamp(v, kNoiseMin, kNoiseMax);
        if (noise[i]) {
            nMin = nNoise ? std::min(nMin, (int)noise[i]) : noise[i];
            nMax = nNoise ? std::max(nMax, (int)noise[i]) : noise[i];
            nNoise++;
        }
    }
    if (!top && !nNoise) {
        const lv_font_t *fb = st.body ? st.body : f;
        text(layer, a, "Nothing heard in the last 24 hours.", fb, st.muted, LV_TEXT_ALIGN_CENTER);
        return;
    }

    // the packets axis: round steps up to the busiest hour (a flat 0..4 when nothing was heard, beside the noise)
    const uint64_t yStep = niceStep(top ? top : 4, 4);
    const uint64_t yTop = top ? (top + yStep - 1) / yStep * yStep : 4; // a whole number of steps, never 0
    // the noise axis: round 5 dB steps round the readings (3 dB of room each side), at least 15 dB tall, so inside
    // -150..-30 (the readings are pulled into -140..-40 above)
    int nLo = 0, nHi = 0;
    if (nNoise) {
        nLo = (int)std::floor((nMin - 3) / 5.0) * 5, nHi = (int)std::ceil((nMax + 3) / 5.0) * 5;
        for (bool down = true; nHi - nLo < 15; down = !down)
            (down ? nLo : nHi) += down ? -5 : 5;
    }

    // the frame: the legend on top, the packet numbers on the left, the noise numbers on the right, the hours below
    int numW = 0; // the widest packet number ("5.0G" is wider than "15G")
    for (uint64_t v = 0;; v += yStep) {
        compact(v, t, sizeof t);
        numW = std::max(numW, textWidth(t, f));
        if (yTop - v < yStep)
            break;
    }
    const int leftW = numW + 6 * u;
    const int rightW = nNoise ? textWidth("-140", f) + 6 * u : 4 * u;
    // the top numbers sit centred on the plot's top row: the legend's height leaves them clear of "packets / hour"
    // and "dBm" above them (with lh + 6u, half a line of each overlapped)
    const int legendH = lh + (lh + 1) / 2 + 4 * u, hoursH = lh + 4 * u;
    const int px1 = a.x1 + leftW, px2 = a.x2 - rightW, py1 = a.y1 + legendH, py2 = a.y2 - hoursH;
    const int pw = px2 - px1 + 1, ph = py2 - py1 + 1;
    if (pw < 24 || ph < 4 * u)
        return; // too small to say anything honest
    auto colX1 = [&](int i) { return px1 + (int)((int64_t)pw * i / 24); }; // an hour's column: [colX1(i), colX1(i+1))
    auto yOf = [&](uint64_t v) { // a count's height: yOf(0) is just under the plot, yOf(yTop) its top row
        return py2 + 1 - (int)std::lround((double)std::min(v, yTop) * ph / (double)yTop);
    };
    auto yNoise = [&](int dbm) { return py1 + (int)((int64_t)(nHi - dbm) * (ph - 1) / (nHi - nLo)); };

    // the grid and the packet numbers
    for (uint64_t v = 0; v <= yTop; v += yStep) {
        const int y = std::min(py2, yOf(v));
        fill(layer, px1, y, px2, y, st.line, LV_OPA_COVER);
        compact(v, t, sizeof t);
        text(layer, {a.x1, y - lh / 2, px1 - 4 * u, y - lh / 2 + lh - 1}, t, f, st.muted, LV_TEXT_ALIGN_RIGHT);
        if (yTop - v < yStep)
            break; // the last step (and no wrap past the top)
    }
    // the noise numbers, on the right
    if (nNoise) {
        // the finest of 5, 10, 20 or 50 dB whose numbers keep clear of each other (a short chart with readings from
        // -140 to -40 would otherwise stack them on top of each other)
        int step = 5;
        for (int next : {10, 20, 50})
            if ((int64_t)ph * step / (nHi - nLo) < lh + 2 * u)
                step = next;
        // the first multiple of step at or above nLo (nLo >= -150, so the +200 keeps the division on positives, and
        // 200 is a multiple of every step)
        for (int v = (nLo + step - 1 + 200) / step * step - 200; v <= nHi; v += step) {
            const int y = yNoise(v);
            snprintf(t, sizeof t, "%d", v);
            text(layer, {px2 + 4 * u, y - lh / 2, a.x2, y - lh / 2 + lh - 1}, t, f, st.amber, LV_TEXT_ALIGN_LEFT);
        }
    }

    // the areas: per hour, each layer one rectangle from the top of the one under it to its own top, see-through
    const lv_color_t col[3] = {st.green, st.cyan, st.violet};
    const std::array<uint32_t, 24> *layers[3] = {&data.direct, &data.one, &data.more};
    int yTopOf[3][24]; // each layer's top edge per hour (px), for the edges below
    for (int i = 0; i < 24; i++) {
        uint64_t below = 0;
        const int x1 = colX1(i), x2 = colX1(i + 1) - 1;
        for (int k = 0; k < 3; k++) {
            const uint64_t above = below + (*layers[k])[(size_t)i];
            const int yb = yOf(below), yt = yOf(above);
            yTopOf[k][i] = yt;
            gTop[(size_t)k][(size_t)i] = yt - a.y1;
            fill(layer, x1, yt, x2, yb - 1, col[k], kAreaOpa);
            below = above;
        }
    }
    gX1 = px1 - a.x1, gW = pw, gY1 = py1 - a.y1, gY2 = py2 - a.y1;
    // their top edges, solid: along each hour where the layer has packets, and down or up to the next hour's
    const int ew = std::max(1, u);
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < 24; i++) {
            const bool here = (*layers[k])[(size_t)i] != 0, next = i < 23 && (*layers[k])[(size_t)i + 1] != 0;
            const int x1 = colX1(i), x2 = colX1(i + 1) - 1, y = yTopOf[k][i];
            if (here)
                fill(layer, x1, y, x2, std::min(py2, y + ew - 1), col[k], LV_OPA_COVER);
            if (here || next) { // the step to the next hour's top
                const int yn = yTopOf[k][i + 1 < 24 ? i + 1 : i];
                if (i < 23 && yn != y)
                    fill(layer, x2 - ew + 1, std::min(y, yn), x2, std::min(py2, std::max(y, yn) + ew - 1), col[k],
                         LV_OPA_COVER);
            }
        }

    // the noise floor over the areas: a line through each hour's middle, broken where an hour has no reading. An hour
    // that stands alone (no reading either side: right after a start, or between gaps) gets a bar across its whole
    // column, the hour its average stands for, so a single reading reads as a level, not a speck
    if (nNoise) {
        const int nw = std::max(2, 2 * u);
        for (int i = 0; i < 24; i++) {
            if (!noise[i])
                continue;
            const int x = (colX1(i) + colX1(i + 1) - 1) / 2, y = yNoise(noise[i]);
            if (i < 23 && noise[i + 1])
                line(layer, x, y, (colX1(i + 1) + colX1(i + 2) - 1) / 2, yNoise(noise[i + 1]), st.amber, nw);
            else if (!i || !noise[i - 1])
                fill(layer, colX1(i) + u, y - nw / 2, std::max(colX1(i) + u, colX1(i + 1) - 1 - u), y - nw / 2 + nw - 1,
                     st.amber, LV_OPA_COVER);
        }
    }

    // the hours: every 3 back from "now" (every 6 or 12 when they would touch), under their columns
    const int now = ((data.nowHour % 24) + 24) % 24; // any int to 0..23 with no overflow
    const int labelW = textWidth("00:00", f) + 4 * u, colW = pw / 24;
    int every = 3;
    while (every < 12 && labelW > every * colW)
        every *= 2;
    for (int i = 23; i >= 0; i -= every) {
        if (i == 23)
            snprintf(t, sizeof t, "now");
        else
            snprintf(t, sizeof t, "%02d:00", ((now - (23 - i)) % 24 + 24) % 24);
        const int cx = (colX1(i) + colX1(i + 1) - 1) / 2;
        lv_area_t b = {cx - labelW / 2, py2 + 2 * u, cx + labelW / 2, a.y2};
        if (b.x2 > a.x2) // whole inside the chart: "now" slides left, the oldest right
            lv_area_move(&b, a.x2 - b.x2, 0);
        if (b.x1 < a.x1)
            lv_area_move(&b, a.x1 - b.x1, 0);
        text(layer, b, t, f, i == 23 ? st.cyan : st.muted, LV_TEXT_ALIGN_CENTER);
    }

    // the legend, on top: what each colour is, then the noise line when there is one; the axis names at the ends
    {
        struct Item {
            const char *t;
            lv_color_t c;
            bool line;
        };
        const Item items[4] = {{"direct", st.green, false}, {"1 repeater", st.cyan, false},
                               {"2+ repeaters", st.violet, false}, {"noise floor", st.amber, true}};
        const int nItems = nNoise ? 4 : 3, sw = 12 * u, gap = 14 * u, pad = 5 * u;
        int total = -gap;
        for (int k = 0; k < nItems; k++)
            total += sw + pad + textWidth(items[k].t, f) + gap;
        const int yc = a.y1 + lh / 2 + u;
        text(layer, {a.x1, a.y1 + u, a.x1 + textWidth("packets / hour", f) + 2 * u, a.y1 + u + lh - 1}, "packets / hour",
             f, st.muted, LV_TEXT_ALIGN_LEFT);
        // centred over the plot, or just clear of "packets / hour" when that would cover it; left out if it can't fit
        int x = std::max(px1 + (pw - total) / 2, a.x1 + textWidth("packets / hour", f) + gap);
        if (x + total <= a.x2 - (nNoise ? textWidth("dBm", f) + gap : 0)) {
            for (int k = 0; k < nItems; k++) {
                if (items[k].line)
                    fill(layer, x, yc - u, x + sw - 1, yc + u - 1, items[k].c, LV_OPA_COVER);
                else {
                    fill(layer, x, yc - 4 * u, x + sw - 1, yc + 4 * u - 1, items[k].c, kAreaOpa);
                    fill(layer, x, yc - 4 * u, x + sw - 1, yc - 4 * u + ew - 1, items[k].c, LV_OPA_COVER);
                }
                const int tw = textWidth(items[k].t, f);
                text(layer, {x + sw + pad, a.y1 + u, x + sw + pad + tw + 2 * u, a.y1 + u + lh - 1}, items[k].t, f, st.text,
                     LV_TEXT_ALIGN_LEFT);
                x += sw + pad + tw + gap;
            }
        }
        if (nNoise)
            text(layer, {a.x2 - textWidth("dBm", f) - 2 * u, a.y1 + u, a.x2, a.y1 + u + lh - 1}, "dBm", f, st.amber,
                 LV_TEXT_ALIGN_RIGHT);
    }
}

Pick TrafficChart::pick(int x, int y) const
{
    Pick p;
    if (!o || gW < 24)
        return p;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int rx = x - a.x1 - gX1, ry = y - a.y1;
    if (rx < 0 || rx >= gW || ry < gY1 || ry > gY2)
        return p;
    p.kind = Pick::HOUR;
    p.hour = std::min(23, (int)((int64_t)rx * 24 / gW));
    // the layer under the point: each one runs from its top edge down to the one beneath it (direct at the bottom).
    // Above them all, the whole hour
    for (int k = 0; k < 3; k++)
        if (ry >= gTop[(size_t)k][(size_t)p.hour]) {
            p.layer = k;
            break;
        }
    return p;
}

} // namespace ins
} // namespace hz
