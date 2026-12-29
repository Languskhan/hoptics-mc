// Hoptics Zero: the Insights page's relay flow (see zero_insights.h). A Sankey: who you hear on the left, the
// repeater that carried them last in the middle ("Direct" when heard straight), you on the right. Bar heights and
// band widths follow packet counts. MIT licence, see LICENSE.
#include "zero_insights.h"
#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>

namespace hz
{
namespace ins
{
namespace
{
// at most one column of each per chart, so the sums fit fixed arrays (no allocation while drawing)
constexpr int NS = kFlowSenders, NC = kFlowCarriers;

// a packet count for a label: "987", "12,345", then "123k", "4.29M", "21.5G" so a huge count stays short
void fmtCount(char *b, size_t n, uint64_t v)
{
    if (v < 100000) {
        if (v < 1000)
            snprintf(b, n, "%" PRIu64, v);
        else
            snprintf(b, n, "%" PRIu64 ",%03" PRIu64, v / 1000, v % 1000);
        return;
    }
    static const char unit[] = "kMGTPE";
    double d = (double)v;
    int u = -1;
    while (d >= 999.5 && u < 5) { // 999.5k prints as "1.00M", not "1000k"
        d /= 1000.0;
        u++;
    }
    snprintf(b, n, d < 9.995 ? "%.2f%c" : d < 99.95 ? "%.1f%c" : "%.0f%c", d, unit[u]); // 9.996 -> "10.0", not "10.00"
}

int textWidth(const char *t, const lv_font_t *f)
{
    lv_point_t sz;
    lv_text_get_size(&sz, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x;
}

// a name (already made safe by set()) cut on whole characters to fit maxW px
std::string fitName(const std::string &s, const lv_font_t *f, int maxW)
{
    if (maxW <= 0)
        return std::string();
    if (textWidth(s.c_str(), f) <= maxW)
        return s;
    size_t lo = 0, hi = s.size(); // the longest cut that fits lies in [lo, hi)
    while (hi - lo > 1) {
        const size_t mid = (lo + hi) / 2;
        if (textWidth(screenName(s, mid).c_str(), f) <= maxW)
            lo = mid;
        else
            hi = mid;
    }
    std::string r = screenName(s, lo);
    return textWidth(r.c_str(), f) <= maxW ? r : std::string();
}

// pushes label centres apart to at least gap px, keeping them inside [lo, hi] when they fit: down from the top,
// then back up from the bottom (a column that would run off the bottom moves up as a block). When they can't all
// fit, the top ones win and the caller leaves out the ones past hi
void spread(int *y, int n, int gap, int lo, int hi)
{
    for (int i = 0; i < n; i++)
        y[i] = std::max(y[i], i ? y[i - 1] + gap : lo);
    for (int i = n - 1; i >= 0; i--)
        y[i] = std::min(y[i], i < n - 1 ? y[i + 1] - gap : hi);
    for (int i = 0; i < n; i++)
        y[i] = std::max(y[i], i ? y[i - 1] + gap : lo);
}

bool meets(const lv_area_t &a, const lv_area_t &b)
{
    return a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2;
}

// the overlap of a and b in r; false when they don't meet
bool overlap(lv_area_t &r, const lv_area_t &a, const lv_area_t &b)
{
    if (!meets(a, b))
        return false;
    r = {std::max(a.x1, b.x1), std::max(a.y1, b.y1), std::min(a.x2, b.x2), std::min(a.y2, b.y2)};
    return true;
}

// one line of text inside box (x, y, w, h): the layer's clip is narrowed to the box so nothing spills past it
void text(lv_layer_t *layer, const char *t, const lv_font_t *f, lv_color_t c, int x, int y, int w, int h,
          lv_text_align_t align, int letterSpace = 0)
{
    if (!t[0] || w <= 0 || h <= 0)
        return;
    const lv_area_t box = {x, y, x + w - 1, y + h - 1};
    const lv_area_t keep = layer->_clip_area;
    lv_area_t clip;
    if (!overlap(clip, keep, box))
        return;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.text = t;
    d.text_local = 1; // t lives on our stack; LVGL keeps its own copy until the task runs
    d.font = f;
    d.color = c;
    d.align = align;
    d.letter_space = letterSpace;
    d.flag = LV_TEXT_FLAG_NONE;
    layer->_clip_area = clip;
    lv_draw_label(layer, &d, &box);
    layer->_clip_area = keep;
}

void fill(lv_layer_t *layer, const lv_area_t &clip, int x1, int y1, int x2, int y2, lv_color_t c, lv_opa_t opa,
          int radius = 0)
{
    const lv_area_t r = {x1, y1, x2, y2};
    if (x2 < x1 || y2 < y1 || !meets(r, clip))
        return;
    lv_draw_fill_dsc_t d;
    lv_draw_fill_dsc_init(&d);
    d.color = c;
    d.opa = opa;
    d.radius = radius;
    lv_draw_fill(layer, &d, &r);
}

// a band from the right edge of one bar to the left edge of the next: top and bottom edges follow an S curve
// (flat at both ends), drawn as one-pixel-wide upright slices. Slices never overlap, so a see-through band has an
// even tint; runs of slices with the same top and bottom (inside the area being redrawn) are merged into one fill.
// Measured against the alternatives: triangles from 32 curve steps cost 2.5x as much (LVGL masks every row of each
// triangle's box) and leave a visible darker seam where two see-through triangles share an edge.
void band(lv_layer_t *layer, const lv_area_t &clip, int x0, int x1, double t0, double b0, double t1, double b1,
          lv_color_t c, lv_opa_t opa)
{
    if (x1 < x0)
        return;
    const lv_area_t box = {x0, (int)std::min(t0, t1), x1, (int)std::max(b0, b1) + 1};
    if (!meets(box, clip))
        return;
    const int xa = std::max(x0, (int)clip.x1), xb = std::min(x1, (int)clip.x2);
    const double span = (double)(x1 - x0 + 1);
    int runX = 0, runT = 0, runB = -1;
    for (int x = xa; x <= xb + 1; x++) {
        int yt = 0, yb = -1;
        if (x <= xb) {
            const double t = (x - x0 + 0.5) / span, e = t * t * (3 - 2 * t);
            yt = (int)(t0 + (t1 - t0) * e + 0.5);
            yb = (int)(b0 + (b1 - b0) * e + 0.5) - 1;
            if (yb < yt)
                yb = yt; // a thin link still shows as a hairline
            // only the part inside the area being redrawn: where a steep band crosses it top to bottom, its slices
            // then all match and merge into one fill
            yt = std::max(yt, (int)clip.y1);
            yb = std::min(yb, (int)clip.y2);
            if (yb < yt)
                yt = 0, yb = -1; // nothing here
            if (yt == runT && yb == runB)
                continue;
        }
        if (runB >= runT)
            fill(layer, clip, runX, runT, x - 1, runB, c, opa);
        runX = x;
        runT = yt;
        runB = yb;
    }
}
} // namespace

lv_obj_t *FlowChart::create(lv_obj_t *parent, int w, int h, const Style &s)
{
    st = s;
    // names handed in before the fonts were known: checked against the body font now (a no-op on names set() has
    // already checked against it)
    if (st.body)
        for (auto *v : {&data.senders, &data.carriers})
            for (std::string &n : *v) {
                n = fontSafe(n, st.body);
                if (n.empty())
                    n = "(unnamed)";
            }
    // made again (a rebuilt screen): the old object stops calling into this chart, so it can't reach it later, even
    // if the chart is gone before the old object is
    if (o)
        lv_obj_remove_event_cb_with_user_data(o, nullptr, this);
    o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, std::max(1, w), std::max(1, h));
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_add_event_cb(o, onDraw, LV_EVENT_DRAW_MAIN, this);
    lv_obj_add_event_cb(o, onDraw, LV_EVENT_DELETE, this); // forget the object when LVGL deletes it
    return o;
}

void FlowChart::set(const Flow &f)
{
    // the names made safe once here (every few seconds at most), not in every frame: control characters out, cut to a
    // sane length on whole characters, characters the font can't draw left out (no hollow boxes); a name with
    // nothing left still says someone is there. Only the senders and carriers the chart can draw are kept
    // before create() the fonts aren't known: fontSafe waits for create() (checking against LVGL's default font
    // would drop every emoji for good)
    const lv_font_t *font = st.body;
    auto clean = [font](const std::string &n) {
        std::string s = screenName(n, 64);
        if (font)
            s = fontSafe(s, font);
        return s.empty() ? std::string("(unnamed)") : s;
    };
    Flow next;
    for (size_t i = 0; i < f.senders.size() && i < (size_t)NS; i++)
        next.senders.push_back(clean(f.senders[i]));
    for (size_t j = 0; j < f.carriers.size() && j < (size_t)NC; j++)
        next.carriers.push_back(clean(f.carriers[j]));
    next.links = f.links; // checked where they're summed (draw)
    if (same(next, data))
        return;
    data = std::move(next);
    if (o) // none: never made, or deleted (the data is kept for the next create())
        lv_obj_invalidate(o);
}

void FlowChart::onDraw(lv_event_t *e)
{
    FlowChart *self = (FlowChart *)lv_event_get_user_data(e);
    if (!self)
        return;
    // only the chart's current object: after create() again (a rebuilt screen) the old object still calls in until it
    // is deleted, and neither its deletion nor its drawing may touch the new one
    lv_obj_t *obj = lv_event_get_current_target_obj(e);
    if (!obj || obj != self->o)
        return;
    if (lv_event_get_code(e) == LV_EVENT_DELETE) {
        self->o = nullptr; // the object is gone: set() and the destructor must not touch it again
        return;
    }
    if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN)
        return;
    lv_layer_t *layer = lv_event_get_layer(e);
    if (!layer)
        return;
    lv_area_t a;
    lv_obj_get_coords(self->o, &a);
    // nothing drawn outside the chart's own box, whatever the numbers say
    const lv_area_t keep = layer->_clip_area;
    lv_area_t clip;
    if (!overlap(clip, keep, a))
        return;
    layer->_clip_area = clip;
    self->draw(layer, a);
    layer->_clip_area = keep;
}

void FlowChart::draw(lv_layer_t *layer, const lv_area_t &a)
{
    hits.clear(); // noted again below (every strip of a redraw lays the chart out the same)
    const lv_area_t clip = layer->_clip_area;
    const int sc = std::min(8, std::max(1, st.scale));
    auto u = [sc](int v) { return v * sc; };
    const lv_font_t *fS = st.small ? st.small : LV_FONT_DEFAULT, *fB = st.body ? st.body : LV_FONT_DEFAULT,
                    *fH = st.head ? st.head : LV_FONT_DEFAULT;
    const int W = (int)lv_area_get_width(&a), H = (int)lv_area_get_height(&a);
    const int lhS = (int)lv_font_get_line_height(fS), lhB = (int)lv_font_get_line_height(fB),
              lhH = (int)lv_font_get_line_height(fH);

    // the counts: links summed into a sender x carrier grid (repeats add up, bad indexes are skipped)
    const int nS = (int)std::min<size_t>(data.senders.size(), NS), nC = (int)std::min<size_t>(data.carriers.size(), NC);
    uint64_t m[NS][NC] = {}, sTot[NS] = {}, cTot[NC] = {}, total = 0;
    for (const FlowLink &l : data.links)
        if (l.from >= 0 && l.from < nS && l.to >= 0 && l.to < nC && l.packets) {
            m[l.from][l.to] += l.packets;
            sTot[l.from] += l.packets;
            cTot[l.to] += l.packets;
            total += l.packets;
        }
    if (!total) {
        text(layer, "No relays heard yet.", fB, st.muted, a.x1, a.y1 + (H - lhB) / 2, W, lhB, LV_TEXT_ALIGN_CENTER);
        return;
    }
    // only the senders and carriers with packets get a bar
    int si[NS], ci[NC], ns = 0, nc = 0;
    for (int i = 0; i < nS; i++)
        if (sTot[i])
            si[ns++] = i;
    for (int j = 0; j < nC; j++)
        if (cTot[j])
            ci[nc++] = j;

    // columns: sender names | sender bars ~ carrier bars + their labels ~ the YOU bar | its label
    const int barW = u(6), headH = lhS + u(8), rightW = std::max(u(64), textWidth("YOU", fH) + u(8));
    const int sx = a.x1 + std::max(u(40), W * 22 / 100);    // sender bars' left edge
    const int yx = a.x2 - rightW - barW + 1;                // the YOU bar's left edge
    const int cx = sx + barW + (yx - sx - barW) * 46 / 100; // carrier bars' left edge
    const int top = a.y1 + headH, bottom = a.y2 - u(4), avail = std::max(1, bottom - top + 1);

    // heights: one px-per-packet scale for every column so a band is as wide at both ends; each bar gets a
    // minimum so a single packet still shows
    const int gapS = ns > 1 ? std::min(u(8), avail / (4 * ns)) : 0, gapC = nc > 1 ? std::min(u(10), avail / (4 * nc)) : 0;
    const double minH = std::min<double>(u(3), avail / (4.0 * std::max(ns, nc)));
    const double roomS = avail - gapS * (ns - 1) - minH * ns, roomC = avail - gapC * (nc - 1) - minH * nc;
    const double k = std::max(0.0, std::min(roomS, roomC)) / (double)total;
    double sY[NS], sH[NS], cY[NC], cH[NC];
    {
        double colH = gapS * (ns - 1);
        for (int q = 0; q < ns; q++)
            colH += (sH[q] = minH + k * (double)sTot[si[q]]);
        double y = top + (avail - colH) / 2;
        for (int q = 0; q < ns; q++) {
            sY[q] = y;
            y += sH[q] + gapS;
        }
        colH = gapC * (nc - 1);
        for (int q = 0; q < nc; q++)
            colH += (cH[q] = minH + k * (double)cTot[ci[q]]);
        y = top + (avail - colH) / 2;
        for (int q = 0; q < nc; q++) {
            cY[q] = y;
            y += cH[q] + gapC;
        }
    }
    const double youH = std::min<double>(avail, k * (double)total + minH), youY = top + (avail - youH) / 2;

    // each carrier its own colour: "Direct" always amber (and no repeater amber, so it can't pass for Direct), the
    // merged "Other repeaters" muted
    lv_color_t cCol[NC];
    {
        const lv_color_t cyc[4] = {st.cyan, st.green, st.blue, st.violet};
        int n = 0;
        for (int q = 0; q < nc; q++) {
            const std::string &c = data.carriers[ci[q]];
            cCol[q] = c == "Direct" ? st.amber : c == "Other repeaters" ? st.muted : cyc[n++ % 4];
        }
    }
    const lv_opa_t bandOpa = 120;

    // bands, sender -> carrier: within a sender's bar its links stack in carrier order, within a carrier's bar
    // in sender order, so bands cross as little as they can
    {
        double cOff[NC] = {};
        for (int p = 0; p < ns; p++) {
            const int i = si[p];
            double sOff = 0;
            for (int q = 0; q < nc; q++) {
                const int j = ci[q];
                if (!m[i][j])
                    continue;
                const double hs = sH[p] * (double)m[i][j] / (double)sTot[i], hc = cH[q] * (double)m[i][j] / (double)cTot[j];
                band(layer, clip, sx + barW, cx - 1, sY[p] + sOff, sY[p] + sOff + hs, cY[q] + cOff[q],
                     cY[q] + cOff[q] + hc, cCol[q], bandOpa);
                sOff += hs;
                cOff[q] += hc;
            }
        }
        // carrier -> you
        double yOff = 0;
        for (int q = 0; q < nc; q++) {
            const double hy = youH * (double)cTot[ci[q]] / (double)total;
            band(layer, clip, cx + barW, yx - 1, cY[q], cY[q] + cH[q], youY + yOff, youY + yOff + hy, cCol[q], bandOpa);
            yOff += hy;
        }
    }

    // bars over the bands' ends
    auto px = [](double v) { return (int)(v + 0.5); };
    // what a click picks: a sender's bar (and the room left of it, where its name is), a carrier's bar, the YOU bar
    // and its label; the labels are noted below, over these
    for (int p = 0; p < ns; p++)
        hits.add(a, {a.x1, px(sY[p]), sx + barW - 1, std::max(px(sY[p]), px(sY[p] + sH[p]) - 1)}, si[p], 0);
    for (int q = 0; q < nc; q++)
        hits.add(a, {cx, px(cY[q]), cx + barW - 1, std::max(px(cY[q]), px(cY[q] + cH[q]) - 1)}, ci[q], 1);
    hits.add(a, {yx, px(youY), a.x2, std::max(px(youY), px(youY + youH) - 1)}, -1, 2);
    for (int p = 0; p < ns; p++)
        fill(layer, clip, sx, px(sY[p]), sx + barW - 1, std::max(px(sY[p]), px(sY[p] + sH[p]) - 1), st.text, 170, u(1));
    for (int q = 0; q < nc; q++)
        fill(layer, clip, cx, px(cY[q]), cx + barW - 1, std::max(px(cY[q]), px(cY[q] + cH[q]) - 1), cCol[q], LV_OPA_COVER,
             u(1));
    fill(layer, clip, yx, px(youY), yx + barW - 1, std::max(px(youY), px(youY + youH) - 1), st.text, LV_OPA_COVER, u(1));

    // column heads
    text(layer, "HEARD FROM", fS, st.muted, a.x1, a.y1, sx + barW - a.x1, lhS, LV_TEXT_ALIGN_RIGHT, u(1));
    text(layer, "LAST HOP", fS, st.muted, cx, a.y1, yx - cx, lhS, LV_TEXT_ALIGN_LEFT, u(1));

    char num[32], line[96];
    // sender labels, left of their bars: name, then the count in muted text, right-aligned to the bar. Each gets a
    // row of its own: at least a quarter line of gap (4 units or more), and up to half a line when the column has the
    // room, since a tiny sender's bar sits right under the one before it and its label must not crowd that one's.
    // When the body font's rows don't fit, the names drop to the small font; a row that still won't fit is left out
    // rather than cut in half
    {
        auto minRow = [&](int lh) { return lh + std::max(u(4), lh / 4); };
        const lv_font_t *fN = ns * minRow(lhB) <= avail ? fB : fS;
        const int lhN = fN == fB ? lhB : lhS;
        const int rowH = std::max(minRow(lhN), std::min(avail / std::max(1, ns), lhN * 3 / 2));
        int y[NS];
        for (int p = 0; p < ns; p++)
            y[p] = px(sY[p] + sH[p] / 2);
        spread(y, ns, rowH, top + lhN / 2, bottom - lhN / 2);
        const int right = sx - u(8);
        for (int p = 0; p < ns; p++) {
            const lv_area_t row = {a.x1, y[p] - lhN / 2, right, y[p] + lhN / 2};
            if (row.y2 > a.y2)
                continue;
            hits.add(a, {a.x1, row.y1, sx + barW - 1, row.y2}, si[p], 0);
            if (!meets(row, clip))
                continue;
            fmtCount(num, sizeof num, sTot[si[p]]);
            snprintf(line, sizeof line, "%s %s", num, sTot[si[p]] == 1 ? "pkt" : "pkts");
            const int cw = textWidth(line, fS);
            text(layer, line, fS, st.muted, right - cw, y[p] - lhS / 2, cw, lhS, LV_TEXT_ALIGN_LEFT);
            const int nameRight = right - cw - u(6);
            const std::string nm = fitName(data.senders[si[p]], fN, nameRight - a.x1);
            text(layer, nm.c_str(), fN, st.text, a.x1, y[p] - lhN / 2, nameRight - a.x1, lhN, LV_TEXT_ALIGN_RIGHT);
        }
    }

    // carrier labels, right of their bars on a dark rounded backing (they sit over the bands to you)
    {
        const int padX = u(5), padY = u(2), boxH = lhB + 2 * padY;
        int y[NC];
        for (int q = 0; q < nc; q++)
            y[q] = px(cY[q] + cH[q] / 2);
        spread(y, nc, boxH + u(3), top + boxH / 2, bottom - boxH / 2);
        const int x0 = cx + barW + u(6), maxW = yx - u(10) - x0;
        for (int q = 0; q < nc; q++) {
            const lv_area_t row = {x0, y[q] - boxH / 2, x0 + std::max(0, maxW), y[q] + boxH / 2};
            if (maxW <= 2 * padX || row.y2 > a.y2)
                continue;
            hits.add(a, row, ci[q], 1); // the label's whole row (its box may be narrower): noted on every strip alike
            if (!meets(row, clip))
                continue;
            const uint64_t c = cTot[ci[q]];
            fmtCount(num, sizeof num, c);
            // rounded, in floating point: c * 100 could pass 2^64 when many links repeat huge counts
            const uint64_t pct = (uint64_t)((double)c * 100.0 / (double)total + 0.5);
            if (pct == 0)
                snprintf(line, sizeof line, "%s %s \xE2\x80\xA2 <1%%", num, c == 1 ? "pkt" : "pkts");
            else
                snprintf(line, sizeof line, "%s %s \xE2\x80\xA2 %" PRIu64 "%%", num, c == 1 ? "pkt" : "pkts", pct);
            const int cw = textWidth(line, fS), gap = u(8);
            const std::string nm = fitName(data.carriers[ci[q]], fB, maxW - 2 * padX - cw - gap);
            const int nw = nm.empty() ? 0 : textWidth(nm.c_str(), fB);
            const int boxW = std::min(maxW, 2 * padX + nw + (nw ? gap : 0) + cw);
            const int by = y[q] - boxH / 2;
            fill(layer, clip, x0, by, x0 + boxW - 1, by + boxH - 1, st.bg, 215, u(4));
            fill(layer, clip, x0, by + u(3), x0 + u(1), by + boxH - 1 - u(3), cCol[q], LV_OPA_COVER, 0); // its colour
            if (nw)
                text(layer, nm.c_str(), fB, st.text, x0 + padX, by + padY, nw, lhB, LV_TEXT_ALIGN_LEFT);
            text(layer, line, fS, st.muted, x0 + padX + nw + (nw ? gap : 0), by + padY + (lhB - lhS) / 2,
                 boxW - 2 * padX - nw - (nw ? gap : 0), lhS, LV_TEXT_ALIGN_LEFT);
        }
    }

    // you: the total
    {
        const int x0 = yx + barW + u(6), w = a.x2 - x0 + 1;
        const int yc = px(youY + youH / 2);
        text(layer, "YOU", fH, st.text, x0, yc - lhH + u(2), w, lhH, LV_TEXT_ALIGN_LEFT);
        fmtCount(num, sizeof num, total);
        snprintf(line, sizeof line, "%s %s", num, total == 1 ? "pkt" : "pkts");
        text(layer, line, fS, st.muted, x0, yc + u(2), w, lhS, LV_TEXT_ALIGN_LEFT);
    }
}

Pick FlowChart::pick(int x, int y) const
{
    Pick p;
    if (!o)
        return p;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    if (const auto *h = hits.at(x - a.x1, y - a.y1)) {
        p.kind = h->part == 0 ? Pick::SENDER : h->part == 1 ? Pick::CARRIER : Pick::YOU;
        p.index = h->index;
        if (p.kind == Pick::SENDER && (size_t)p.index < data.senders.size())
            p.key = data.senders[(size_t)p.index];
        else if (p.kind == Pick::CARRIER && (size_t)p.index < data.carriers.size())
            p.key = data.carriers[(size_t)p.index];
    }
    return p;
}

} // namespace ins
} // namespace hz
