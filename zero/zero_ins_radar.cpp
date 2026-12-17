// Hoptics Zero: the Insights page's radar (see zero_insights.h). A scope centred on us, north up: every node with a
// position placed by its bearing and distance from ours, a diamond for a repeater, its colour how its latest packet
// came (direct, or 1, 2, 3+ hops), its size its SNR. Distance runs on a square-root scale, so the near nodes spread
// out instead of piling into the middle; the rings say what each distance is. MIT licence, see LICENSE.
#include "zero_insights.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace hz
{
namespace ins
{
// for the test only (ins_radar_test.cpp sets it; null otherwise): each frame's marks (kind 0), fixed text (1: the
// compass letters, ring labels, YOU, the caption and the note), name labels beside their mark (2) or out on a leader
// (3), the leaders themselves (4: x1,y1 is the end at the mark, x2,y2 the end at the label), the count of nodes
// not shown (5: in x1), and each distance ring drawn (6: its bounding box; index = its place in kRing). Called once
// per strip
void (*radarPlacedForTest)(int kind, int index, const lv_area_t &box) = nullptr;
namespace
{
constexpr size_t kNameBytes = 24; // a label's longest name; past that it reads as "..."
constexpr double kPi = 3.14159265358979323846;
constexpr double kKmPerDeg = 111.195; // a degree of latitude (and of longitude at the equator), mean earth radius

int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

// the distance (km) and bearing (degrees from north, clockwise) from (lat0, lon0) to (lat, lon), all in degrees * 1e6
// and already clamped to the globe. Flat-earth (equirectangular) at the mean latitude: within the 300 km drawn it is
// off by well under 1 %, far finer than a pixel of the scope
void polar(int32_t lat0, int32_t lon0, int32_t lat, int32_t lon, double &km, double &bearing)
{
    int64_t dl = (int64_t)lon - lon0; // the short way round the date line
    if (dl > 180000000)
        dl -= 360000000;
    else if (dl < -180000000)
        dl += 360000000;
    const double midLat = ((double)lat0 + (double)lat) / 2e6 * kPi / 180.0;
    const double dx = (double)dl / 1e6 * kKmPerDeg * std::cos(midLat), dy = ((double)lat - lat0) / 1e6 * kKmPerDeg;
    km = std::sqrt(dx * dx + dy * dy);
    bearing = std::atan2(dx, dy) * 180.0 / kPi;
    if (bearing < 0)
        bearing += 360.0;
}

int32_t clampLat(int32_t v) { return std::max<int32_t>(-90000000, std::min<int32_t>(90000000, v)); }
int32_t clampLon(int32_t v) { return std::max<int32_t>(-180000000, std::min<int32_t>(180000000, v)); }

// a node this chart can place: a position (0,0 is "none"), no farther than kRadarMaxKm
bool placeable(const Radar &r, const RadarNode &n)
{
    if (!r.haveSelf || (n.lat == 0 && n.lon == 0))
        return false;
    double km, b;
    polar(r.lat, r.lon, n.lat, n.lon, km, b);
    return km <= kRadarMaxKm;
}

// the rings' distances, and their labels as static strings (the label draw keeps a pointer to its text)
const double kRing[] = {0.5, 1, 2, 5, 10, 20, 50, 100, 200, 300};
const char *const kRingText[] = {"500 m", "1 km", "2 km", "5 km", "10 km", "20 km", "50 km", "100 km", "200 km", "300 km"};
constexpr int kRings = sizeof kRing / sizeof kRing[0];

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

lv_area_t grow(const lv_area_t &r, int g)
{
    return lv_area_t{r.x1 - g, r.y1 - g, r.x2 + g, r.y2 + g};
}

lv_point_t textSize(const lv_font_t *f, const char *t)
{
    lv_point_t p{0, 0};
    lv_text_get_size(&p, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p;
}

// one line of text at (x, y). local: the text is on the caller's stack, so LVGL copies it (text_local); otherwise it
// is a static string or a name kept in the chart's data, which set() only changes between frames
void text(lv_layer_t *layer, const lv_font_t *f, lv_color_t c, const char *t, int x, int y, bool local = false)
{
    if (!t[0])
        return;
    const lv_point_t sz = textSize(f, t);
    const lv_area_t a{x, y, x + sz.x - 1, y + sz.y - 1};
    if (!overlaps(a, layer->_clip_area))
        return; // the screen is drawn in strips and draw() runs for each: no task for what this strip can't show
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = f;
    d.color = c;
    d.text = t;
    d.text_local = local;
    lv_draw_label(layer, &d, &a);
}

void fillRect(lv_layer_t *layer, const lv_area_t &a, lv_color_t c, lv_opa_t opa, int radius = 0)
{
    if (a.x2 < a.x1 || a.y2 < a.y1 || !overlaps(a, layer->_clip_area))
        return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = c;
    d.bg_opa = opa;
    d.radius = radius;
    lv_draw_rect(layer, &d, &a);
}

void line(lv_layer_t *layer, int x1, int y1, int x2, int y2, lv_color_t c, int w, lv_opa_t opa = LV_OPA_COVER,
          bool round = false)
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
    d.round_start = d.round_end = round;
    lv_draw_line(layer, &d);
}

// a ring (width w px) or, with w == r, a filled sector, from start to end degrees (LVGL's: 0 = east, clockwise)
void arc(lv_layer_t *layer, int cx, int cy, int r, int w, int start, int end, lv_color_t c, lv_opa_t opa)
{
    if (r <= 0 || r > 0xFFFF || !overlaps({cx - r, cy - r, cx + r, cy + r}, layer->_clip_area))
        return;
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center.x = cx;
    d.center.y = cy;
    d.radius = (uint16_t)r;
    d.width = std::max(1, std::min(w, r));
    d.start_angle = start;
    d.end_angle = end;
    d.color = c;
    d.opa = opa;
    lv_draw_arc(layer, &d);
}

// a repeater's mark: a diamond, filled see-through, with a solid rim
// the smallest mark's radius (a node whose signal isn't known), for the marks and the key alike
int rMinOf(int s) { return 3 * s; }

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
    line(layer, cx - d, cy, cx, cy - d, c, rim, LV_OPA_COVER, true);
    line(layer, cx, cy - d, cx + d, cy, c, rim, LV_OPA_COVER, true);
    line(layer, cx + d, cy, cx, cy + d, c, rim, LV_OPA_COVER, true);
    line(layer, cx, cy + d, cx - d, cy, c, rim, LV_OPA_COVER, true);
}

// a companion's mark: a circle, filled see-through, with a solid rim
void circle(lv_layer_t *layer, int cx, int cy, int r, lv_color_t c, lv_opa_t fill, int rim)
{
    const lv_area_t a{cx - r, cy - r, cx + r, cy + r};
    if (!overlaps(a, layer->_clip_area))
        return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_color = c;
    d.bg_opa = fill;
    d.border_color = c;
    d.border_width = rim;
    d.border_opa = LV_OPA_COVER;
    lv_draw_rect(layer, &d, &a);
}

// does segment (x1,y1)-(x2,y2) meet box r? (Liang-Barsky)
bool segHits(int x1, int y1, int x2, int y2, const lv_area_t &r)
{
    const double dx = x2 - x1, dy = y2 - y1;
    const double pp[4] = {-dx, dx, -dy, dy},
                 qq[4] = {(double)x1 - r.x1, (double)r.x2 - x1, (double)y1 - r.y1, (double)r.y2 - y1};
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
}

// two leaders too close to tell apart: crossing, or one's end within g px of the other (hairlines that pass within a
// pixel read as one joined line)
bool segNear(int ax, int ay, int bx, int by, int cx, int cy, int dx, int dy, int g)
{
    auto side = [](int64_t px, int64_t py, int64_t qx, int64_t qy, int64_t rx, int64_t ry) {
        const int64_t v = (qx - px) * (ry - py) - (qy - py) * (rx - px);
        return (v > 0) - (v < 0);
    };
    const int d1 = side(cx, cy, dx, dy, ax, ay), d2 = side(cx, cy, dx, dy, bx, by);
    const int d3 = side(ax, ay, bx, by, cx, cy), d4 = side(ax, ay, bx, by, dx, dy);
    if (d1 * d2 < 0 && d3 * d4 < 0)
        return true;
    auto dist2 = [](double px, double py, double x1, double y1, double x2, double y2) { // point to segment, squared
        const double vx = x2 - x1, vy = y2 - y1, l2 = vx * vx + vy * vy;
        const double t = l2 > 0 ? std::max(0.0, std::min(1.0, ((px - x1) * vx + (py - y1) * vy) / l2)) : 0.0;
        const double qx = x1 + t * vx - px, qy = y1 + t * vy - py;
        return qx * qx + qy * qy;
    };
    const double g2 = (double)g * g;
    return dist2(ax, ay, cx, cy, dx, dy) <= g2 || dist2(bx, by, cx, cy, dx, dy) <= g2 ||
           dist2(cx, cy, ax, ay, bx, by) <= g2 || dist2(dx, dy, ax, ay, bx, by) <= g2;
}

// a name fit for a label: cut (screenName reads no further than its cap, so 10 KB costs no more than a short name),
// then what the label font can't draw left out (no hollow boxes), then cut to the label's length. Without a font yet
// (before create()) the font check waits, so an emoji isn't dropped for good
std::string labelName(const std::string &n, const lv_font_t *f)
{
    std::string s = screenName(n, kNameBytes * 4);
    if (f)
        s = fontSafe(s, f);
    s = screenName(s, kNameBytes);
    return s.empty() ? std::string("(unnamed)") : s;
}
} // namespace

lv_obj_t *RadarChart::create(lv_obj_t *parent, int w, int h, const Style &s)
{
    st = s;
    st.scale = clampi(st.scale, 1, 8);
    // names handed in before the fonts were known: checked against the label font now (a no-op on names set() has
    // already checked against it)
    if (st.small)
        for (RadarNode &n : data.nodes)
            n.name = labelName(n.name, st.small);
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

void RadarChart::set(const Radar &r)
{
    // what will be drawn, worked out here (every few seconds) rather than in every frame: positions clamped to the
    // globe, the nodes that can be placed (a position, within kRadarMaxKm) kept, the busiest kRadarNodes of them,
    // busiest first (they get their labels first), names made safe and short. The rest are only counted (notShown),
    // so the note can say how many aren't shown
    Radar next;
    next.haveSelf = r.haveSelf;
    next.extraNotShown = r.extraNotShown;
    next.lat = clampLat(r.lat), next.lon = clampLon(r.lon);
    uint32_t unplaced = 0;
    next.nodes.reserve(std::min(r.nodes.size(), (size_t)kRadarNodes * 4));
    for (const RadarNode &n : r.nodes) {
        RadarNode c = n;
        c.lat = clampLat(n.lat), c.lon = clampLon(n.lon);
        if (!placeable(next, c)) {
            if (unplaced < UINT32_MAX)
                unplaced++;
            continue;
        }
        if (next.nodes.size() >= (size_t)kRadarNodes * 4) { // a flood: keep a bounded pool, still the busiest of it
            std::stable_sort(next.nodes.begin(), next.nodes.end(),
                             [](const RadarNode &a, const RadarNode &b) { return a.packets > b.packets; });
            unplaced = (uint32_t)std::min<uint64_t>(UINT32_MAX, (uint64_t)unplaced + next.nodes.size() - kRadarNodes);
            next.nodes.resize(kRadarNodes);
        }
        next.nodes.push_back(std::move(c));
    }
    std::stable_sort(next.nodes.begin(), next.nodes.end(),
                     [](const RadarNode &a, const RadarNode &b) { return a.packets > b.packets; });
    if (next.nodes.size() > (size_t)kRadarNodes) {
        unplaced = (uint32_t)std::min<uint64_t>(UINT32_MAX, (uint64_t)unplaced + next.nodes.size() - kRadarNodes);
        next.nodes.resize(kRadarNodes);
    }
    for (RadarNode &n : next.nodes) {
        n.name = labelName(n.name, st.small);
        n.snr4 = clampi(n.snr4, -160, 160); // +-40 dB, before any arithmetic
        n.hops = clampi(n.hops, -1, 3);
    }
    // and what the builder left out before handing these over
    unplaced = (uint32_t)std::min<uint64_t>(UINT32_MAX, (uint64_t)unplaced + next.extraNotShown);
    if (same(next, data) && unplaced == notShown)
        return;
    // kept even without an object (not made yet, or deleted while the layout is rebuilt), so the next one shows it.
    // Names are drawn straight from data (text_local 0): safe, as data only changes here, outside a refresh
    data = std::move(next);
    notShown = unplaced;
    if (o)
        lv_obj_invalidate(o);
}

void RadarChart::onDraw(lv_event_t *e)
{
    RadarChart *c = (RadarChart *)lv_event_get_user_data(e);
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
    // nothing drawn outside the chart's own box, whatever the numbers say
    const lv_area_t keep = layer->_clip_area;
    if (!overlaps(keep, a))
        return;
    layer->_clip_area = {std::max(keep.x1, a.x1), std::max(keep.y1, a.y1), std::min(keep.x2, a.x2),
                         std::min(keep.y2, a.y2)};
    c->draw(layer, a);
    layer->_clip_area = keep;
}

void RadarChart::draw(lv_layer_t *layer, const lv_area_t &a)
{
    hits.clear(); // noted again at the end, once everything is placed (every strip places it the same)
    if (!st.small || !st.body)
        return;
    const int s = st.scale;
    const lv_font_t *fs = st.small, *fb = st.body;
    const int lh = lv_font_get_line_height(fs);
    const int thin = std::max(1, s / 2), rim = std::max(1, s);
    const int W = a.x2 - a.x1 + 1, H = a.y2 - a.y1 + 1;

    // the placed nodes (set() keeps at most kRadarNodes), and the count of the rest
    const size_t n = std::min(data.nodes.size(), (size_t)kRadarNodes);
    const uint32_t unplaced = notShown;

    auto centred = [&](const char *t) {
        const lv_point_t sz = textSize(fb, t);
        text(layer, fb, st.muted, t, a.x1 + (W - sz.x) / 2, a.y1 + (H - sz.y) / 2);
    };
    if (!data.haveSelf) {
        // our position comes from the MeshCore radio's own (what its adverts carry) or a GPS fix (the dashboard's
        // builder): say both, as either one fills the radar
        centred("No position of yours: set it on your radio, or get a GPS fix."); // 680 px: fits the page's 808
        return;
    }

    // the fixed text the name labels keep clear of (kind 1 for the test)
    lv_area_t fixed[kRings + 12];
    int nFixed = 0;
    auto hold = [&](const lv_area_t &b) {
        if (nFixed < (int)(sizeof fixed / sizeof fixed[0]))
            fixed[nFixed++] = b;
    };

    // the note: what isn't shown, bottom right (said in full where it fits). On a stack buffer, so LVGL copies it
    char note[96] = "";
    if (unplaced) {
        snprintf(note, sizeof note, "%lu not shown: no position, over %d km, or past the busiest %d",
                 (unsigned long)unplaced, kRadarMaxKm, kRadarNodes);
        if (textSize(fs, note).x > W * 6 / 10)
            snprintf(note, sizeof note, "%lu not shown", (unsigned long)unplaced);
    }
    if (note[0]) {
        const lv_point_t sz = textSize(fs, note);
        const int x = a.x2 - sz.x, y = a.y2 - sz.y + 1;
        text(layer, fs, st.muted, note, x, y, true);
        hold({x, y, a.x2, a.y2});
    }
    if (!n) {
        centred("No nodes with a position yet.");
        return;
    }

    // the key, bottom left: what a mark's shape, colour and size say. Two lines when they fit beside the note, else
    // none (the chart says less rather than draw text over text). Its lines are kept off the scope: the scope is
    // made smaller when the box is too short to hold both
    const int sw = 2 * rMinOf(s) + 2 * s, gapK = 3 * s, gapItem = 10 * s; // a swatch, the gap after it, between items
    struct KeyItem {
        int shape; // 0 diamond, 1 dot, 2 text only
        lv_color_t c;
        const char *t;
    };
    const KeyItem key1[] = {{0, st.text, "repeater"}, {1, st.text, "other node"}, {2, st.muted, "bigger = stronger signal"}};
    const KeyItem key2[] = {{1, st.green, "direct"}, {1, st.cyan, "1 hop"}, {1, st.blue, "2"}, {1, st.violet, "3+"},
                            {1, st.muted, "path unknown"}};
    auto keyWidth = [&](const KeyItem *k, int nk) {
        int w = -gapItem;
        for (int i = 0; i < nk; i++)
            w += (k[i].shape < 2 ? sw + gapK : 0) + textSize(fs, k[i].t).x + gapItem;
        return w;
    };
    const int noteW = note[0] ? textSize(fs, note).x + gapItem : 0;
    const int keyW = std::max(keyWidth(key1, 3), keyWidth(key2, 5));
    const bool haveKey = keyW + noteW <= W;
    const int keyH = haveKey ? 2 * lh + 2 * s : 0;
    if (haveKey) {
        auto drawKey = [&](const KeyItem *k, int nk, int y) {
            int x = a.x1;
            const int my = y + lh / 2;
            for (int i = 0; i < nk; i++) {
                if (k[i].shape == 0)
                    diamond(layer, x + sw / 2, my, rMinOf(s) * 13 / 10, k[i].c, 120, rim);
                else if (k[i].shape == 1)
                    circle(layer, x + sw / 2, my, rMinOf(s), k[i].c, 120, rim);
                if (k[i].shape < 2)
                    x += sw + gapK;
                text(layer, fs, k[i].shape == 2 ? st.muted : st.text, k[i].t, x, y);
                x += textSize(fs, k[i].t).x + gapItem;
            }
            hold({a.x1, y, std::min(a.x2, x - gapItem), y + lh - 1});
        };
        drawKey(key1, 3, a.y2 - 2 * lh - s + 1);
        drawKey(key2, 5, a.y2 - lh + 1);
    }

    // the scope: as big as the box allows, leaving a line round it for the compass letters (and room for the key)
    const int margin = lh + 4 * s;
    const int R = std::min(W, H - keyH) / 2 - margin;
    if (R < 24 * s)
        return; // too small to place anything honestly
    const int cx = a.x1 + W / 2, cy = a.y1 + (H - keyH) / 2;

    // where each node goes: its distance and bearing, then the outer ring a whole step past the farthest
    double km[kRadarNodes], brg[kRadarNodes], far = 0;
    for (size_t i = 0; i < n; i++) {
        polar(data.lat, data.lon, data.nodes[i].lat, data.nodes[i].lon, km[i], brg[i]);
        km[i] = std::min(km[i], (double)kRadarMaxKm);
        far = std::max(far, km[i]);
    }
    int outer = 0;
    while (outer < kRings - 1 && kRing[outer] < far * 1.05)
        outer++;
    const double outerKm = kRing[outer];
    auto radius = [&](double d) { return R * std::sqrt(std::max(0.0, std::min(1.0, d / outerKm))); };

    // the face: a faint disc, a sweep wedge trailing north for the look of a scope, the cross hairs, the rings
    circle(layer, cx, cy, R, st.bg, LV_OPA_40, 0);
    arc(layer, cx, cy, R, R, 210, 270, st.cyan, 14);
    arc(layer, cx, cy, R, R, 240, 270, st.cyan, 14);
    line(layer, cx, cy - R, cx, cy + R, st.line, thin, LV_OPA_60);
    line(layer, cx - R, cy, cx + R, cy, st.line, thin, LV_OPA_60);
    // us, at the centre: the YOU label's place held first, so no ring label sits on it
    const lv_point_t youSz = textSize(fs, "YOU");
    const lv_area_t youBox{cx - youSz.x / 2, cy + 4 * s, cx - youSz.x / 2 + youSz.x - 1, cy + 4 * s + youSz.y - 1};
    hold(youBox);
    hold({cx - 3 * s, cy - 3 * s, cx + 3 * s, cy + 3 * s});
    // the rings: the outer one and at most three inside it, so a TV across the room shows a few clear distances, not
    // a stack of them. Each inner one is the step of the list whose ring falls nearest three quarters, a half and a
    // quarter of the scope's radius (on the square-root scale that spaces them evenly on the screen: 50 km outside
    // gives 20, 10 and 2 km), kept only where it sits clear of the ring outside it and of the centre. Labelled along
    // the diagonal (NE, SE, SW or NW: clear of the compass letters) with the fewest nodes near it, so the ring labels
    // take as few of the names' places as they can
    int ringK[4], nRing = 0;
    {
        const int minGap = lh + 4 * s;
        ringK[nRing++] = outer;
        int last = R;
        for (double frac : {0.75, 0.5, 0.25}) {
            int best = -1;
            double bestD = 1e9;
            for (int k = 0; k < ringK[nRing - 1]; k++) {
                const double dd = std::fabs(std::sqrt(kRing[k] / outerKm) - frac);
                if (dd < bestD)
                    best = k, bestD = dd;
            }
            if (best < 0)
                break;
            const int r = (int)std::lround(radius(kRing[best]));
            if (last - r < minGap || r < minGap)
                continue;
            ringK[nRing++] = best, last = r;
        }
    }
    {
        int diag = 1; // 0 NE, 1 SE, 2 SW, 3 NW; south-east when it's a tie
        {
            int best = INT32_MAX;
            for (int d : {1, 0, 2, 3}) {
                int c = 0;
                for (size_t i = 0; i < n; i++) {
                    const double off = std::fabs(std::fmod(brg[i] - (45.0 + 90.0 * d) + 540.0, 360.0) - 180.0);
                    c += off < 30.0;
                }
                if (c < best)
                    best = c, diag = d;
            }
        }
        const double ux = diag == 0 || diag == 1 ? 0.7071 : -0.7071, uy = diag == 1 || diag == 2 ? 0.7071 : -0.7071;
        for (int q = 0; q < nRing; q++) {
            const int k = ringK[q], r = (int)std::lround(radius(kRing[k]));
            arc(layer, cx, cy, r, q == 0 ? rim : thin, 0, 360, st.line, q == 0 ? LV_OPA_COVER : LV_OPA_80);
            if (radarPlacedForTest)
                radarPlacedForTest(6, k, lv_area_t{cx - r, cy - r, cx + r, cy + r});
            const lv_point_t sz = textSize(fs, kRingText[k]);
            const int px = cx + (int)std::lround(r * ux), py = cy + (int)std::lround(r * uy);
            const lv_area_t b{px - sz.x / 2 - 2 * s, py - sz.y / 2, px + sz.x / 2 + 2 * s, py + sz.y / 2};
            bool clash = false;
            for (int f = 0; f < nFixed && !clash; f++)
                clash = overlaps(b, fixed[f]);
            if (clash || !inside(b, a))
                continue;
            fillRect(layer, b, st.bg, LV_OPA_70, 3 * s);
            text(layer, fs, st.muted, kRingText[k], px - sz.x / 2, py - sz.y / 2);
            hold(b);
        }
    }
    // the compass letters, just outside the outer ring
    {
        const char *const L[4] = {"N", "E", "S", "W"};
        for (int k = 0; k < 4; k++) {
            const lv_point_t sz = textSize(fs, L[k]);
            const int gap = 3 * s;
            const int x = k == 1 ? cx + R + gap : k == 3 ? cx - R - gap - sz.x : cx - sz.x / 2;
            const int y = k == 0 ? cy - R - gap - sz.y : k == 2 ? cy + R + gap : cy - sz.y / 2;
            text(layer, fs, k == 0 ? st.text : st.muted, L[k], x, y);
            hold({x, y, x + sz.x - 1, y + sz.y - 1});
        }
    }
    // the caption, bottom left: the scale isn't linear, so say so
    {
        static const char *cap = "Distance on a square-root scale";
        const lv_point_t sz = textSize(fs, cap);
        const lv_area_t b{a.x1, a.y2 - sz.y + 1, a.x1 + sz.x - 1, a.y2};
        bool clash = false;
        for (int f = 0; f < nFixed && !clash; f++)
            clash = overlaps(b, fixed[f]);
        if (!clash && sz.x < cx - R - a.x1 - 4 * s) { // only where it clears the scope
            text(layer, fs, st.muted, cap, b.x1, b.y1);
            hold(b);
        }
    }

    // the marks: size by SNR (-15 dB small ... +12 dB large) when it is known, else small; the busiest last, on top
    lv_area_t mark[kRadarNodes];
    int mx[kRadarNodes], my[kRadarNodes], ext[kRadarNodes];
    const int rMin = rMinOf(s), rMax = 7 * s;
    for (size_t i = 0; i < n; i++) {
        const RadarNode &p = data.nodes[i];
        const bool snrKnown = p.hops == 0 || p.snr4 != 0;
        const int r = snrKnown ? rMin + (clampi(p.snr4, -60, 48) + 60) * (rMax - rMin) / 108 : rMin;
        const int e = p.repeater ? r * 13 / 10 : r; // a diamond's tips reach a bit further for the same area
        const double rr = radius(km[i]), b = brg[i] * kPi / 180.0;
        mx[i] = cx + (int)std::lround(rr * std::sin(b)), my[i] = cy - (int)std::lround(rr * std::cos(b));
        ext[i] = e;
        mark[i] = lv_area_t{mx[i] - e, my[i] - e, mx[i] + e, my[i] + e};
    }
    for (size_t j = n; j-- > 0;) {
        const RadarNode &p = data.nodes[j];
        const lv_color_t col = hopColour(st, p.hops);
        if (p.repeater)
            diamond(layer, mx[j], my[j], ext[j], col, 120, rim);
        else
            circle(layer, mx[j], my[j], ext[j], col, 120, rim);
    }
    // us, at the centre, over everything that shares the spot
    circle(layer, cx, cy, 3 * s, st.amber, LV_OPA_COVER, 0);
    fillRect(layer, grow(youBox, s), st.bg, LV_OPA_60, 2 * s);
    text(layer, fs, st.amber, "YOU", youBox.x1, youBox.y1);

    // the names, busiest first: beside the mark where there's room (right, left, nudged up or down, above, below, on a
    // diagonal), else farther out on a thin leader. Never over a mark, another label, a leader or the fixed text; a
    // leader runs through no other mark, label or leader. A name is left out only when no spot is free. The same in
    // every strip of a redraw (it never looks at the strip's clip); all of it in fixed arrays
    const int padX = 4 * s, padY = 1 * s, off = 3 * s, gapL = s, gapF = 2 * s;
    lv_area_t box[kRadarNodes];
    bool has[kRadarNodes] = {}, lead[kRadarNodes] = {};
    int lx1[kRadarNodes], ly1[kRadarNodes], lx2[kRadarNodes], ly2[kRadarNodes];
    static const double kDir[12][2] = {{1, 0},       {-1, 0},     {0.87, -0.5}, {0.87, 0.5}, {-0.87, -0.5}, {-0.87, 0.5},
                                       {0.5, -0.87}, {0.5, 0.87}, {-0.5, -0.87}, {-0.5, 0.87}, {0, -1},      {0, 1}};
    for (size_t i = 0; i < n; i++) {
        const char *t = data.nodes[i].name.c_str();
        const lv_point_t sz = textSize(fs, t);
        const int w = sz.x + 2 * padX, h = sz.y + 2 * padY;
        if (!*t || w > W / 2)
            continue;
        const int x0 = mx[i], y0 = my[i], e = ext[i];
        bool repeat = false; // the same name on the same spot already has its label: once is enough
        for (size_t k = 0; k < i && !repeat; k++)
            repeat = mx[k] == x0 && my[k] == y0 && data.nodes[k].name == data.nodes[i].name;
        if (repeat)
            continue;
        auto freeAt = [&](const lv_area_t &bx, bool onLeader, bool overMarks, int &sx, int &sy, int &ex, int &ey) {
            if (!inside(bx, a))
                return false;
            for (int k = 0; k < nFixed; k++)
                if (overlaps(bx, grow(fixed[k], gapF)))
                    return false;
            for (size_t k = 0; k < n; k++)
                if (overlaps(bx, mark[k]) || (k < i && has[k] && overlaps(grow(bx, gapL), box[k])) ||
                    (k < i && lead[k] && segHits(lx1[k], ly1[k], lx2[k], ly2[k], bx)))
                    return false;
            if (!onLeader)
                return true;
            ex = clampi(x0, bx.x1, bx.x2), ey = clampi(y0, bx.y1, bx.y2);
            const double dx = ex - x0, dy = ey - y0, len = std::sqrt(dx * dx + dy * dy);
            if (len < e + 2 * s)
                return false;
            sx = x0 + (int)std::lround(dx / len * (e + rim)), sy = y0 + (int)std::lround(dy / len * (e + rim));
            for (int k = 0; k < nFixed; k++)
                if (segHits(sx, sy, ex, ey, fixed[k]))
                    return false;
            for (size_t k = 0; k < n; k++)
                if ((!overMarks && k != i && segHits(sx, sy, ex, ey, mark[k])) ||
                    (k < i && has[k] && segHits(sx, sy, ex, ey, box[k])) ||
                    (k < i && lead[k] && segNear(sx, sy, ex, ey, lx1[k], ly1[k], lx2[k], ly2[k], 2)))
                    return false;
            return true;
        };
        int sx = 0, sy = 0, ex = 0, ey = 0;
        const int rx = x0 + e + off, lxx = x0 - e - off - w, mid = y0 - h / 2, dg = e * 7 / 10 + off;
        const int nearBy[12][2] = {{rx, mid},          {lxx, mid},          {rx, mid - h + 2 * s}, {rx, mid + h - 2 * s},
                                   {lxx, mid - h + 2 * s}, {lxx, mid + h - 2 * s}, {x0 - w / 2, y0 - e - off - h},
                                   {x0 - w / 2, y0 + e + off}, {x0 + dg, y0 - dg - h}, {x0 + dg, y0 + dg},
                                   {x0 - dg - w, y0 - dg - h}, {x0 - dg - w, y0 + dg}};
        for (const auto &cd : nearBy) {
            const lv_area_t bx{cd[0], cd[1], cd[0] + w - 1, cd[1] + h - 1};
            if (freeAt(bx, false, false, sx, sy, ex, ey)) {
                box[i] = bx, has[i] = true;
                break;
            }
        }
        for (int pass = 0; pass < 2 && !has[i]; pass++)
            for (int ring = 1; ring <= 10 && !has[i]; ring++) {
                const int d = e + off + ring * h; // each ring a label's height farther out
                for (const auto &dir : kDir) {
                    const int ax = x0 + (int)std::lround(dir[0] * d), ay = y0 + (int)std::lround(dir[1] * d);
                    int bx1 = dir[0] > 0.3 ? ax : dir[0] < -0.3 ? ax - w + 1 : ax - w / 2;
                    int by1 = dir[1] > 0.3 ? ay : dir[1] < -0.3 ? ay - h + 1 : ay - h / 2;
                    bx1 = clampi(bx1, a.x1, std::max(a.x1, a.x2 - w + 1)), by1 = clampi(by1, a.y1, std::max(a.y1, a.y2 - h + 1));
                    const lv_area_t bx{bx1, by1, bx1 + w - 1, by1 + h - 1};
                    if (freeAt(bx, true, pass == 1, sx, sy, ex, ey)) {
                        box[i] = bx, has[i] = lead[i] = true;
                        lx1[i] = sx, ly1[i] = sy, lx2[i] = ex, ly2[i] = ey;
                        break;
                    }
                }
            }
    }
    for (size_t i = 0; i < n; i++)
        if (lead[i])
            line(layer, lx1[i], ly1[i], lx2[i], ly2[i], st.muted, thin, LV_OPA_80);
    for (size_t i = 0; i < n; i++)
        if (has[i]) {
            fillRect(layer, box[i], st.bg, LV_OPA_80, 3 * s);
            text(layer, fs, st.text, data.nodes[i].name.c_str(), box[i].x1 + padX, box[i].y1 + padY);
        }
    // what a click picks: the marks, then the labels over them (a label wins where it covers a mark)
    for (size_t i = 0; i < n; i++)
        hits.add(a, mark[i], (int)i, 0);
    for (size_t i = 0; i < n; i++)
        if (has[i])
            hits.add(a, box[i], (int)i, 1);
    if (radarPlacedForTest) {
        radarPlacedForTest(5, 0, lv_area_t{(int32_t)std::min<uint32_t>(unplaced, INT32_MAX), 0, 0, 0});
        for (size_t i = 0; i < n; i++) {
            radarPlacedForTest(0, (int)i, mark[i]);
            if (has[i])
                radarPlacedForTest(lead[i] ? 3 : 2, (int)i, box[i]);
            if (lead[i])
                radarPlacedForTest(4, (int)i, lv_area_t{lx1[i], ly1[i], lx2[i], ly2[i]});
        }
        for (int k = 0; k < nFixed; k++)
            radarPlacedForTest(1, k, fixed[k]);
    }
}

Pick RadarChart::pick(int x, int y) const
{
    Pick p;
    if (!o)
        return p;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    if (const auto *h = hits.at(x - a.x1, y - a.y1))
        if (h->index >= 0 && (size_t)h->index < data.nodes.size()) {
            p.kind = Pick::NODE;
            p.index = h->index;
            p.key = data.nodes[(size_t)h->index].key;
        }
    return p;
}

} // namespace ins
} // namespace hz
