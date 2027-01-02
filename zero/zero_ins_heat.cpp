// Hoptics Zero: the Insights heat map (see zero_insights.h). One row per node, the busiest first; one column per hour
// for the last 24 hours, the newest on the right; each cell lighter the more packets that node sent that hour, and the
// day's total on the right. MIT licence, see LICENSE.
//
// Everything in Heat is outside input: names come over the air (any bytes, any length), counts from the radio (up to
// UINT32_MAX), nowHour from the clock (any int). The drawing below never trusts any of it: rows are capped at
// kHeatRows, names are cleaned and cut to fit their column, sums are 64-bit, every division has a non-zero divisor.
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
// the ramp, dark to light: lightness alone carries the count, so it reads the same to colour-blind eyes and in grey.
// The first step (nothing heard) is a faint tile a little lighter than the card (#131B24): a silent hour still reads as
// a dark gap in the row, but the row's shape and the key's "0" swatch stay visible
const uint32_t kRamp[8] = {0x1A2734, 0x123445, 0x11505F, 0x167079, 0x2A9298, 0x3FB6BB, 0x6FD3D6, 0xB4EEF0};

constexpr size_t kNameBytes = 96; // a name longer than this is cut before it is measured (no 10 KB string measured)

// the ramp step for a count. Square root, not linear: packet counts are lopsided (a busy repeater can send fifty
// times what a mobile does), and on a straight line everything but the busiest node would sit on the first step or
// two. A log scale goes too far the other way (1 and 30 an hour would look alike). The square root keeps the order
// and the busiest cell at the top, and still tells a quiet hour from a busy one. Zero is always step 0, anything
// heard at least step 1, so one packet never vanishes.
int stepOf(uint32_t v, uint32_t max)
{
    if (v == 0 || max == 0)
        return 0;
    const double t = std::sqrt((double)v / (double)max); // 0 < t <= 1 (v <= max)
    const int s = (int)std::ceil(t * 7.0);
    return s < 1 ? 1 : s > 7 ? 7 : s;
}

// a count in at most five characters or so: 999, 1.2k, 34k, 5.6M, 103G (24 hours of UINT32_MAX is about 103G)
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
    if (d < 9.95)
        snprintf(out, cap, "%.1f%s", d, unit[u]);
    else
        snprintf(out, cap, "%.0f%s", d, unit[u]);
}

int textWidth(const char *t, const lv_font_t *f)
{
    lv_point_t p;
    lv_text_get_size(&p, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

// cut buf (clean UTF-8) on whole characters until it fits maxW px, with "..." to show it was cut
void fitWidth(char *buf, size_t cap, const lv_font_t *f, int maxW)
{
    if (textWidth(buf, f) <= maxW)
        return;
    size_t n = strlen(buf);
    while (n > 0) {
        n--;
        while (n > 0 && ((unsigned char)buf[n] & 0xC0) == 0x80)
            n--; // back to the start of a character
        if (n + 4 > cap)
            continue;
        memcpy(buf + n, "...", 4);
        if (textWidth(buf, f) <= maxW)
            return;
    }
    buf[0] = '\0'; // not even "..." fits
}

// a draw clipped to box as well as to what the layer already clips to (a label never spills out of its column)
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
// by LVGL (text_local), because the draw task may run after this function's buffer is gone
void text(lv_layer_t *layer, const lv_area_t &box, const char *t, const lv_font_t *f, lv_color_t c,
          lv_text_align_t align)
{
    if (!t[0] || box.x1 > box.x2 || box.y1 > box.y2)
        return;
    Clip clip(layer, box);
    if (clip.empty)
        return;
    const int lh = lv_font_get_line_height(f);
    lv_area_t a = box;
    a.y1 = box.y1 + ((box.y2 - box.y1 + 1) - lh) / 2;
    a.y2 = a.y1 + lh - 1;
    // a glyph can reach a pixel or two past its advance width: right-aligned text stops 2 px short of the clip, so
    // its last letter is never shaved
    if (align == LV_TEXT_ALIGN_RIGHT && a.x2 - 2 >= a.x1)
        a.x2 -= 2;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.text = t;
    d.text_length = (uint32_t)strlen(t);
    d.text_local = 1;
    d.font = f;
    d.color = c;
    d.align = align;
    d.flag = LV_TEXT_FLAG_EXPAND; // one line: never wrapped onto a second (the clip trims anything over)
    lv_draw_label(layer, &d, &a);
}

void box(lv_layer_t *layer, int x1, int y1, int x2, int y2, lv_color_t c, int radius)
{
    if (x1 > x2 || y1 > y2)
        return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = c;
    d.bg_opa = LV_OPA_COVER;
    d.radius = radius;
    const lv_area_t a = {x1, y1, x2, y2};
    lv_draw_rect(layer, &d, &a);
}
} // namespace

lv_obj_t *HeatChart::create(lv_obj_t *parent, int w, int h, const Style &s)
{
    if (o) // made again (a new layout): the old object, while it lasts, no longer draws or reports to this chart
        lv_obj_remove_event_cb_with_user_data(o, onDraw, this);
    st = s;
    st.scale = std::clamp(st.scale, 1, 8);
    // data handed in before the fonts were known: its names checked against the font now
    for (HeatRow &r : data.rows) {
        r.name = fontSafe(r.name, st.small ? st.small : st.body);
        if (r.name.empty())
            r.name = "(unnamed)";
    }
    o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, std::max(1, w), std::max(1, h));
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_add_event_cb(o, onDraw, LV_EVENT_ALL, this);
    return o;
}

void HeatChart::set(const Heat &h)
{
    // the names made fit for the screen once here, not on every strip of every redraw: well-formed UTF-8 without
    // control characters, at most kNameBytes, and only characters the font can draw (no hollow boxes). Compared after
    // cleaning, so the same data still skips the redraw
    Heat c;
    c.nowHour = h.nowHour;
    const size_t n = std::min(h.rows.size(), (size_t)kHeatRows);
    c.rows.assign(h.rows.begin(), h.rows.begin() + (long)n);
    const lv_font_t *f = st.small ? st.small : st.body;
    for (HeatRow &r : c.rows) {
        r.name = fontSafe(screenName(r.name, kNameBytes), f);
        if (r.name.empty())
            r.name = "(unnamed)"; // someone is there, even without a name to show
    }
    if (same(c, data))
        return;
    data = std::move(c);
    if (o)
        lv_obj_invalidate(o);
}

void HeatChart::onDraw(lv_event_t *e)
{
    HeatChart *self = (HeatChart *)lv_event_get_user_data(e);
    const lv_event_code_t code = lv_event_get_code(e);
    if (!self || lv_event_get_current_target_obj(e) != self->o)
        return; // an object this chart no longer draws (create() was called again)
    if (code == LV_EVENT_DELETE) {
        self->o = nullptr; // the object is gone: set() must not touch it again
        return;
    }
    if (code != LV_EVENT_DRAW_MAIN)
        return;
    lv_layer_t *layer = lv_event_get_layer(e);
    if (!layer || !self->o)
        return;
    lv_area_t a;
    lv_obj_get_coords(self->o, &a);
    self->draw(layer, a);
}

void HeatChart::draw(lv_layer_t *layer, const lv_area_t &a)
{
    gRows = 0; // the grid pick() reads, noted below once laid out
    const lv_font_t *f = st.small ? st.small : st.body;
    if (!f)
        return;
    const int u = st.scale;
    const int W = a.x2 - a.x1 + 1, H = a.y2 - a.y1 + 1;
    const int lh = lv_font_get_line_height(f);
    const int n = (int)std::min(data.rows.size(), (size_t)kHeatRows);

    if (n == 0) {
        const lv_font_t *fb = st.body ? st.body : f;
        text(layer, a, "Nothing heard in the last 24 hours.", fb, st.muted, LV_TEXT_ALIGN_CENTER);
        return;
    }

    // columns, left to right: names, a gap, the 24 hours, a gap, the day's totals
    const int gap = 8 * u;
    int nameW = std::clamp(W * 18 / 100, 50 * u, 150 * u);
    int totW = textWidth("888.8M", f) + 2 * u;
    int gridW = W - nameW - totW - 2 * gap;
    if (gridW < 24 * 3) { // a narrow chart: the totals go first, then the names shrink
        totW = 0;
        gridW = W - nameW - gap;
        if (gridW < 24 * 3) {
            nameW = std::max(0, W - gap - 24 * 3);
            gridW = W - nameW - (nameW ? gap : 0);
        }
    }
    if (gridW < 24)
        return; // not even a pixel an hour: nothing sensible to draw
    const int gx = a.x1 + nameW + (nameW ? gap : 0);

    // rows, top to bottom: the hour labels, the rows (at most 40 units tall, so one node is not a giant bar), the key
    const int axisH = lh + 6 * u, keyH = lh + 8 * u;
    int avail = H - axisH - keyH;
    const bool key = avail >= n * 3; // the key only when the rows still get a few pixels each
    if (!key)
        avail = H - axisH;
    if (avail < 1)
        return;
    const int pitch = std::min(avail / n, 40 * u);
    const int rows = pitch >= 1 ? n : 0;
    const int gy = a.y1 + axisH;
    gX1 = 0, gX = gx - a.x1, gW = gridW, gY = gy - a.y1, gPitch = pitch, gX2 = a.x2 - a.x1;
    gRows = std::max(0, std::min(rows, (int)((a.y2 - gy + 1) / std::max(1, pitch)))); // whole rows that fit

    // cell spacing: about 2 units, never more than a fifth of a cell so small charts keep their cells
    const int cellPitch = gridW / 24;
    const int gapX = std::min(2 * u, cellPitch / 5), gapY = std::min(2 * u, pitch / 5);
    const int radius = std::min(3 * u, std::min(cellPitch, pitch) / 4);

    // the scale: the busiest single hour among the drawn rows sets the top of the ramp
    uint32_t max = 0;
    for (int r = 0; r < rows; r++)
        for (uint32_t v : data.rows[(size_t)r].hours)
            max = std::max(max, v);

    // hour labels: the clock hour of each column, every 3 hours from "now" back (every 6 or 12 if they would touch)
    const int now = ((data.nowHour % 24) + 24) % 24; // any int to 0..23, no overflow (|x % 24| < 24)
    const int labelW = textWidth("00:00", f) + 4 * u;
    int every = 3;
    while (every < 12 && labelW > every * cellPitch)
        every *= 2;
    {
        const lv_area_t axisBox = {gx, a.y1, gx + gridW - 1, a.y1 + axisH - 1}; // over the grid only, never the totals
        int leftmost = gx + gridW; // the left edge of the last label drawn (they go right to left)
        for (int i = 23; i >= 0; i -= every) {
            char t[8];
            const int hour = ((now - (23 - i)) % 24 + 24) % 24;
            if (i == 23)
                snprintf(t, sizeof t, "now");
            else
                snprintf(t, sizeof t, "%02d:00", hour);
            const int cx = gx + gridW * i / 24 + (gridW * (i + 1) / 24 - gridW * i / 24 - gapX) / 2;
            lv_area_t b = {cx - labelW / 2, a.y1, cx + labelW / 2, a.y1 + axisH - 4 * u - 1};
            // keep each label whole over the grid: "now" slides left of the totals, the oldest right of the names. One
            // slid into its neighbour (a narrow chart) is left out rather than drawn over it
            if (b.x2 > gx + gridW - 1)
                lv_area_move(&b, gx + gridW - 1 - b.x2, 0);
            if (b.x1 < gx)
                lv_area_move(&b, gx - b.x1, 0);
            if (b.x2 >= leftmost)
                continue;
            leftmost = b.x1;
            Clip c(layer, axisBox);
            if (!c.empty)
                text(layer, b, t, f, i == 23 ? st.cyan : st.muted, LV_TEXT_ALIGN_CENTER);
        }
        if (totW) {
            const lv_area_t tb = {a.x2 - totW + 1, a.y1, a.x2, a.y1 + axisH - 4 * u - 1};
            text(layer, tb, "24 h", f, st.muted, LV_TEXT_ALIGN_RIGHT);
        }
    }

    // the rows
    for (int r = 0; r < rows; r++) {
        const HeatRow &row = data.rows[(size_t)r];
        const int y1 = gy + r * pitch, y2 = y1 + pitch - 1 - gapY;
        if (y2 < y1 || y1 > a.y2)
            break;
        if (y2 < layer->_clip_area.y1 || y1 > layer->_clip_area.y2)
            continue; // the screen is redrawn in strips: this row isn't in this one
        if (nameW) {
            char name[kNameBytes + 8];
            snprintf(name, sizeof name, "%s", row.name.c_str()); // cleaned in set(): well-formed UTF-8, <= kNameBytes
            fitWidth(name, sizeof name, f, nameW - 2); // 2 px: see text()
            text(layer, {a.x1, y1, a.x1 + nameW - 1, y2}, name, f, st.text, LV_TEXT_ALIGN_RIGHT);
        }
        uint64_t sum = 0;
        for (int i = 0; i < 24; i++) {
            const uint32_t v = row.hours[(size_t)i];
            sum += v;
            const int x1 = gx + gridW * i / 24, x2 = gx + gridW * (i + 1) / 24 - 1 - gapX;
            box(layer, x1, y1, std::max(x1, x2), y2, st.ramped ? st.ramp[stepOf(v, max)] : lv_color_hex(kRamp[stepOf(v, max)]), radius);
        }
        if (totW) {
            char t[16];
            compact(sum, t, sizeof t);
            text(layer, {a.x2 - totW + 1, y1, a.x2, y2}, t, f, st.text, LV_TEXT_ALIGN_RIGHT);
        }
    }

    // the key, under the grid on the right: "0", the eight steps, and the busiest hour it stands for
    if (key && rows > 0) {
        const int ky1 = gy + rows * pitch + 4 * u, ky2 = ky1 + lh - 1;
        const int sw = std::max(4, std::min(14 * u, cellPitch)), sh = std::max(2, lh / 2);
        char top[24], cnt[16];
        compact(max, cnt, sizeof cnt);
        snprintf(top, sizeof top, "%s an hour", cnt);
        const int topW = textWidth(top, f), zeroW = textWidth("0", f);
        const int kx2 = gx + gridW - 1;
        const int sx = kx2 - topW - 6 * u - 8 * sw; // the first swatch
        if (sx - 6 * u - zeroW >= gx && ky2 <= a.y2) {
            // both labels are measured to the pixel, so they go in left-aligned with 2 px spare on the right for the
            // glyphs' overhang (right-aligned, text() would pull them 2 px into the box's left edge and shave them)
            text(layer, {sx - 6 * u - zeroW, ky1, sx - 6 * u + 1, ky2}, "0", f, st.muted, LV_TEXT_ALIGN_LEFT);
            const int sy = ky1 + (lh - sh) / 2;
            for (int k = 0; k < 8; k++)
                box(layer, sx + k * sw, sy, sx + (k + 1) * sw - 1 - (sw > 6 ? u : 0), sy + sh - 1,
                    st.ramped ? st.ramp[k] : lv_color_hex(kRamp[k]), std::min(u, sh / 2));
            text(layer, {kx2 - topW + 1, ky1, std::min((int)a.x2, kx2 + 2), ky2}, top, f, st.muted, LV_TEXT_ALIGN_LEFT);
        }
    }
}

Pick HeatChart::pick(int x, int y) const
{
    Pick p;
    if (!o || gRows <= 0 || gPitch <= 0 || gW < 24)
        return p;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int rx = x - a.x1, ry = y - a.y1;
    if (ry < gY || rx < gX1 || rx > gX2)
        return p;
    const int r = (ry - gY) / gPitch;
    if (r >= gRows || (size_t)r >= data.rows.size())
        return p;
    p.index = r;
    p.key = data.rows[(size_t)r].key;
    if (rx >= gX && rx < gX + gW) { // a cell: that hour
        p.kind = Pick::CELL;
        p.hour = std::min(23, (int)((int64_t)(rx - gX) * 24 / gW));
    } else { // the name or the day's total: the whole row
        p.kind = Pick::ROW;
    }
    return p;
}

} // namespace ins
} // namespace hz
