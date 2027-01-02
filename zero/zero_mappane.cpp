// Hoptics Zero: the map pane (zero_mappane.h). MIT licence, see LICENSE.
#include "zero_mappane.h"
#include "zero_theme.h"
#include "zero_insights.h"
#include "zero_model.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hz
{
namespace
{
const Fixed DARK{0x060C12}, TEXT{0xFFFFFF}, HINT{0x9AA8B6};
// the ground, where no street is drawn, and what is written straight on it: the theme's
bool themed() { return paletteTheme() >= kThemePack; }
lv_color_t ground() { return themed() ? pal.light ? pal.card2 : pal.bar : lv_color_hex(0x07151A); }
lv_color_t rim() { return themed() ? pal.line : lv_color_hex(0x24505A); }
lv_color_t faint() { return themed() ? pal.muted : HINT; }
constexpr double kMaxLat = 85.05;
constexpr int kZoomMax = 17, kZoomMin = 3;

double worldX(double lo, int z) { return (lo + 180.0) / 360.0 * 256.0 * (double)(1u << z); }
double worldY(double la, int z)
{
    la = std::max(-kMaxLat, std::min(kMaxLat, la)) * M_PI / 180.0;
    return (1.0 - asinh(tan(la)) / M_PI) / 2.0 * 256.0 * (double)(1u << z);
}

void seg(lv_layer_t *l, int x1, int y1, int x2, int y2, int wd, lv_color_t c, lv_opa_t opa, int dash = 0)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = c, d.width = wd, d.opa = opa;
    d.dash_width = d.dash_gap = dash;
    d.p1.x = x1, d.p1.y = y1, d.p2.x = x2, d.p2.y = y2;
    lv_draw_line(l, &d);
}
bool over(const lv_area_t &a, const lv_area_t &b) { return a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2; }
// cut a line to the box, so nothing far off the view reaches the renderer; false: it misses the box
bool clip(double &x1, double &y1, double &x2, double &y2, double X1, double Y1, double X2, double Y2)
{
    double t0 = 0, t1 = 1;
    const double dx = x2 - x1, dy = y2 - y1;
    const double p[4] = {-dx, dx, -dy, dy}, q[4] = {x1 - X1, X2 - x1, y1 - Y1, Y2 - y1};
    for (int i = 0; i < 4; i++) {
        if (p[i] == 0) {
            if (q[i] < 0)
                return false;
            continue;
        }
        const double r = q[i] / p[i];
        if (p[i] < 0)
            t0 = std::max(t0, r);
        else
            t1 = std::min(t1, r);
    }
    if (t0 > t1)
        return false;
    x2 = x1 + t1 * dx, y2 = y1 + t1 * dy;
    x1 = x1 + t0 * dx, y1 = y1 + t0 * dy;
    return true;
}
lv_point_t sizeOf(const lv_font_t *f, const std::string &t)
{
    lv_point_t s;
    lv_text_get_size(&s, t.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return s;
}
} // namespace

MapPane::~MapPane()
{
    if (o)
        lv_obj_remove_event_cb_with_user_data(o, onEvent, this);
}

lv_obj_t *MapPane::create(lv_obj_t *parent, hx::App *a, int wd, int ht, const Look &k)
{
    if (o)
        lv_obj_remove_event_cb_with_user_data(o, onEvent, this);
    app = a, look = k;
    if (w != wd || h != ht) {
        w = wd, h = ht;
        img = lv_image_dsc_t{};
    }
    o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(o, onEvent, LV_EVENT_DRAW_MAIN, this);
    lv_obj_add_event_cb(o, onEvent, LV_EVENT_DELETE, this);
    return o;
}

void MapPane::onEvent(lv_event_t *e)
{
    MapPane *m = (MapPane *)lv_event_get_user_data(e);
    if (!m || lv_event_get_current_target_obj(e) != m->o)
        return;
    if (lv_event_get_code(e) == LV_EVENT_DELETE) {
        m->o = nullptr;
        return;
    }
    lv_layer_t *layer = lv_event_get_layer(e);
    if (!layer)
        return;
    lv_area_t a, keep = layer->_clip_area, c;
    lv_obj_get_coords(m->o, &a);
    c = {std::max(keep.x1, a.x1), std::max(keep.y1, a.y1), std::min(keep.x2, a.x2), std::min(keep.y2, a.y2)};
    if (c.x1 > c.x2 || c.y1 > c.y2)
        return;
    layer->_clip_area = c; // nothing outside its own box, whatever the numbers say
    m->draw(layer, a);
    layer->_clip_area = keep;
}

void MapPane::redraw()
{
    if (o)
        lv_obj_invalidate(o);
}

bool MapPane::xy(double la, double lo, int &x, int &y) const
{
    const double X = worldX(lo, z) - cx + w / 2.0, Y = worldY(la, z) - cy + h / 2.0;
    if (!(X > -200 && X < w + 200 && Y > -200 && Y < h + 200))
        return false;
    x = (int)lround(X), y = (int)lround(Y);
    return true;
}

bool MapPane::at(int x, int y, double &la, double &lo) const
{
    if (!have)
        return false;
    const double n = 256.0 * (double)(1u << z);
    lo = (cx - w / 2.0 + x) / n * 360.0 - 180.0;
    la = atan(sinh(M_PI * (1 - 2 * (cy - h / 2.0 + y) / n))) * 180.0 / M_PI;
    return lo >= -180 && lo <= 180 && la >= -90 && la <= 90;
}

void MapPane::raw(double la, double lo, double &x, double &y) const { x = worldX(lo, z) - cx + w / 2.0, y = worldY(la, z) - cy + h / 2.0; }

void MapPane::Bounds::take(double la, double lo) { la1 = std::min(la1, la), la2 = std::max(la2, la), lo1 = std::min(lo1, lo), lo2 = std::max(lo2, lo); }

void MapPane::fitTo(const Bounds &b, int maxZoom)
{
    have = b.la1 <= b.la2;
    if (!have)
        return redraw();
    for (z = std::min(maxZoom, kZoomMax); z > kZoomMin; z--)
        if (fabs(worldX(b.lo2, z) - worldX(b.lo1, z)) < w * 0.78 && fabs(worldY(b.la1, z) - worldY(b.la2, z)) < (h - look.top - look.foot) * 0.72)
            break;
    cx = (worldX(b.lo1, z) + worldX(b.lo2, z)) / 2, cy = (worldY(b.la1, z) + worldY(b.la2, z)) / 2 - off();
    redraw();
}

void MapPane::centre(double la, double lo, int minZoom)
{
    z = std::max(z, std::min(minZoom, kZoomMax));
    cx = worldX(lo, z), cy = worldY(la, z) - off();
    have = true;
    redraw();
}

bool MapPane::topo(void) const { return model.uiPref("maptopo", 0) == 1; } // More > Location > Map type, the TV's too

void MapPane::request(int dx, int dy)
{
    hoptics::MapView v;
    v.z = (uint8_t)z;
    v.ox = (int32_t)lround(cx) - w / 2, v.oy = (int32_t)lround(cy) - h / 2;
    v.w = (int16_t)w, v.h = (int16_t)h;
    v.style = pal.light                               ? hoptics::MapStyle::Light
              : paletteTheme() == hx::TH_NIGHTRED ? hoptics::MapStyle::Red
              : paletteTheme() == hx::TH_AMBER    ? hoptics::MapStyle::Amber
                                                  : hoptics::MapStyle::Dark;
    v.bg = lv_color_to_u16(ground());
    v.topo = topo();
    if (dx || dy)
        tiles.shiftAndRequest(dx, dy, v);
    else
        tiles.request(v);
}

void MapPane::pan(int dx, int dy)
{
    if (!have || (!dx && !dy))
        return;
    const double n = 256.0 * (double)(1u << z);
    const long ox = lround(cx), oy = lround(cy);
    cx = std::max(0.0, std::min(n, cx + dx)), cy = std::max(0.0, std::min(n, cy + dy));
    if (img.data) // what is drawn moves at once; the tiles along the new edge follow
        request((int)(ox - lround(cx)), (int)(oy - lround(cy)));
    redraw();
}

void MapPane::zoom(int step, int atX, int atY)
{
    const int nz = std::max(kZoomMin, std::min(kZoomMax, z + step));
    if (!have || nz == z)
        return;
    if (atX < 0)
        atX = w / 2, atY = h / 2 + off();
    const double f = pow(2.0, nz - z), px = cx - w / 2.0 + atX, py = cy - h / 2.0 + atY;
    cx = px * f - atX + w / 2.0, cy = py * f - atY + h / 2.0;
    z = nz;
    redraw();
}

void MapPane::tickTiles()
{
    if (o && tiles.takeDirty())
        redraw();
}

void MapPane::dot(lv_layer_t *l, const lv_area_t &a, int x, int y, int r, lv_color_t c, bool square) const
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = c, d.bg_opa = LV_OPA_COVER, d.radius = square ? 2 : LV_RADIUS_CIRCLE;
    const lv_area_t b = {a.x1 + x - r, a.y1 + y - r, a.x1 + x + r, a.y1 + y + r};
    lv_draw_rect(l, &d, &b);
}
void MapPane::ring(lv_layer_t *l, const lv_area_t &a, int x, int y, int r, int wd, lv_color_t c, lv_opa_t opa) const
{
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = c, d.width = wd, d.opa = opa, d.radius = (uint16_t)r, d.start_angle = 0, d.end_angle = 360;
    d.center.x = a.x1 + x, d.center.y = a.y1 + y;
    lv_draw_arc(l, &d);
}
void MapPane::line(lv_layer_t *l, const lv_area_t &a, double la1, double lo1, double la2, double lo2, int wd, lv_color_t c, lv_opa_t opa, int dash,
                   double part) const
{
    double x1, y1, x2, y2;
    raw(la1, lo1, x1, y1), raw(la2, lo2, x2, y2);
    x2 = x1 + (x2 - x1) * part, y2 = y1 + (y2 - y1) * part;
    if (clip(x1, y1, x2, y2, -8, -8, w + 8, h + 8))
        seg(l, a.x1 + (int)x1, a.y1 + (int)y1, a.x1 + (int)x2, a.y1 + (int)y2, wd, c, opa, dash);
}
void MapPane::words(lv_layer_t *l, const lv_area_t &a, const lv_font_t *f, const std::string &t, int x, int y, lv_color_t c) const
{
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = f, d.color = c, d.text = t.c_str(), d.text_local = 1;
    const lv_point_t s = sizeOf(f, t);
    const lv_area_t b = {a.x1 + x, a.y1 + y, a.x1 + x + s.x, a.y1 + y + s.y};
    lv_draw_label(l, &d, &b);
}
void MapPane::rings(lv_layer_t *l, const lv_area_t &a, double la, double lo) const // 1, 2 or 5 of the unit apart
{
    int mx, my;
    if (model.uiPref("maprings", 1) == 0 || !xy(la, lo, mx, my)) // off: More > Location > Distance rings, the TV's too
        return;
    const double kmPx = 40075.017 * cos(la * M_PI / 180.0) / (256.0 * (double)(1u << z));
    double step = 0.1;
    for (int k = 0; step / kmPx < h / 5.0 && k < 20; k++)
        step *= k % 3 == 1 ? 2.5 : 2;
    for (int k = 1; k <= 6; k++) {
        const int rr = (int)(step * k / kmPx);
        if (rr > 2 * w)
            break;
        ring(l, a, mx, my, rr, 1, rim(), LV_OPA_70);
        if (look.big) // on the Zero the scale bar says it: the names need the room
            words(l, a, look.small, hx::App::dist(step * k), mx + 3, my - rr + 1, faint());
    }
}
// names never cover a dot or each other: beside it, else above or below, else left out. The ones that must, always show
void MapPane::tags(lv_layer_t *l, const lv_area_t &a, std::vector<Tag> &v, std::vector<lv_area_t> &taken) const
{
    if (look.hint)
        taken.push_back({w - sizeOf(look.small, look.hint).x - 9, look.top, w, look.top + 16});
    const size_t dots = taken.size(); // what is in it before the names
    std::stable_sort(v.begin(), v.end(), [](const Tag &p, const Tag &q) { return p.must > q.must; });
    for (const Tag &t : v) {
        const std::string txt = ins::tvText(t.t.c_str(), t.f);
        const lv_point_t s = sizeOf(t.f, txt);
        const int py = look.big ? 3 : 1, H = s.y + 2 * py, W = s.x + 6;
        const int cand[4][2] = {{t.x + t.off, t.y - H / 2}, {t.x - t.off - W, t.y - H / 2}, {t.x - W / 2, t.y - t.off - H}, {t.x - W / 2, t.y + t.off}};
        int pick = -1;
        for (int pass = 0; pass < (t.must ? 2 : 1) && pick < 0; pass++) // one that must show may cover a dot, never another name
            for (int k = 0; k < 4 && pick < 0; k++) {
                const lv_area_t b = {cand[k][0], cand[k][1], cand[k][0] + W, cand[k][1] + H};
                if (b.x1 >= 0 && b.y1 >= look.top && b.x2 < w && b.y2 < h - look.foot &&
                    std::none_of(taken.begin() + (pass ? (long)dots : 0), taken.end(), [&](const lv_area_t &q) { return over(b, q); }))
                    pick = k;
            }
        if (pick < 0 && !t.must)
            continue;
        pick = std::max(pick, 0);
        const lv_area_t b = {cand[pick][0], cand[pick][1], cand[pick][0] + W, cand[pick][1] + H};
        taken.push_back(b);
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = DARK, d.bg_opa = LV_OPA_80, d.radius = look.big ? 6 : 3;
        const lv_area_t ba = {a.x1 + b.x1, a.y1 + b.y1, a.x1 + b.x2, a.y1 + b.y2};
        lv_draw_rect(l, &d, &ba);
        words(l, a, t.f, txt, b.x1 + 3, b.y1 + py, t.c);
    }
}
void MapPane::crossHair(lv_layer_t *l, const lv_area_t &a) const
{
    const int X = a.x1 + w / 2, Y = a.y1 + h / 2 + off(), n = look.r + 1;
    seg(l, X - n, Y, X + n, Y, 3, DARK, LV_OPA_COVER), seg(l, X, Y - n, X, Y + n, 3, DARK, LV_OPA_COVER);
    seg(l, X - n, Y, X + n, Y, 1, TEXT, LV_OPA_COVER), seg(l, X, Y - n, X, Y + n, 1, TEXT, LV_OPA_COVER);
}

void MapPane::furniture(lv_layer_t *l, const lv_area_t &a, bool streets) const
{
    // the scale: a bar of 1, 2 or 5 of the unit people use here
    double la = 0, lo = 0;
    middle(la, lo);
    const double kmPx = 40075.017 * cos(la * M_PI / 180.0) / (256.0 * (double)(1u << z));
    const bool miles = hx::App::dist(100).find("mi") != std::string::npos;
    const double unit = miles ? 1.609344 : 1.0, most = (look.big ? 180 : 56) * kmPx / unit;
    if (most > 0 && std::isfinite(most)) {
        double n = pow(10, floor(log10(most)));
        n *= most / n >= 5 ? 5 : most / n >= 2 ? 2 : 1;
        const int px = (int)(n * unit / kmPx), x = look.big ? 16 : 5, y = h - look.foot - (look.big ? 14 : 5), t = look.big ? 6 : 3, wd = look.big ? 2 : 1;
        char b[24];
        snprintf(b, sizeof(b), "%g %s", n, miles ? "mi" : "km");
        for (int pass = 0; pass < 2; pass++) { // dark round it, so it reads on any street
            const lv_color_t c = (pass != 0) == !pal.light ? TEXT : DARK;
            const int k = pass ? wd : wd + 2;
            seg(l, a.x1 + x, a.y1 + y, a.x1 + x + px, a.y1 + y, k, c, LV_OPA_COVER);
            seg(l, a.x1 + x, a.y1 + y - t, a.x1 + x, a.y1 + y, k, c, LV_OPA_COVER);
            seg(l, a.x1 + x + px, a.y1 + y - t, a.x1 + x + px, a.y1 + y, k, c, LV_OPA_COVER);
        }
        words(l, a, look.small, b, x + px + (look.big ? 8 : 4), y - sizeOf(look.small, b).y + (look.big ? 4 : 3), pal.light ? DARK : TEXT);
    }
    if (look.hint) {
        const lv_point_t s = sizeOf(look.small, look.hint);
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = DARK, d.bg_opa = LV_OPA_70, d.radius = 3;
        const lv_area_t b = {a.x2 - s.x - 8, a.y1 + look.top + 2, a.x2 - 2, a.y1 + look.top + 4 + s.y};
        lv_draw_rect(l, &d, &b);
        words(l, a, look.small, look.hint, w - s.x - 6, look.top + 3, HINT);
    }
    if (streets) { // the map's makers, as their licence asks
        int y = h - look.foot - 2;
        for (const char *t : {topo() ? "(c) OpenTopoMap (CC-BY-SA)" : "(c) OpenStreetMap", topo() ? "(c) OpenStreetMap, SRTM" : ""}) { // from the bottom up
            if (!*t)
                continue;
            const lv_point_t s = sizeOf(look.small, t);
            y -= s.y;
            if (topo()) { // busy everywhere: the page's colour behind the words
                lv_draw_rect_dsc_t d;
                lv_draw_rect_dsc_init(&d);
                d.bg_color = ground(), d.bg_opa = LV_OPA_70, d.radius = 3;
                const lv_area_t b = {a.x2 - s.x - 7, a.y1 + y, a.x2 - 2, a.y1 + y + s.y};
                lv_draw_rect(l, &d, &b);
            }
            words(l, a, look.small, t, w - s.x - 5, y, faint());
        }
    }
}

void MapPane::draw(lv_layer_t *layer, const lv_area_t &a)
{
    lv_draw_rect_dsc_t bg;
    lv_draw_rect_dsc_init(&bg);
    bg.bg_color = ground(), bg.bg_opa = LV_OPA_COVER;
    lv_draw_rect(layer, &bg, &a);
    if (!have) {
        const std::string t = emptyText();
        const lv_point_t s = sizeOf(look.name, t);
        return words(layer, a, look.name, t, (w - s.x) / 2, (h - s.y) / 2, faint());
    }
    // the street or topo map, when it's on (More > Location). The Zero's setting is the TV's too
    bool drawn = false;
    if (model.uiPref("maptiles", 1) != 0) {
        if (uint16_t *buf = tiles.buffer((int16_t)w, (int16_t)h)) {
            if (img.data != (const uint8_t *)buf) {
                std::fill_n(buf, (size_t)w * h, lv_color_to_u16(ground()));
                img.header.magic = LV_IMAGE_HEADER_MAGIC;
                img.header.cf = LV_COLOR_FORMAT_RGB565;
                img.header.w = (uint32_t)w, img.header.h = (uint32_t)h, img.header.stride = (uint32_t)w * 2;
                img.data_size = (uint32_t)w * h * 2;
                img.data = (const uint8_t *)buf;
            }
            request(0, 0);
            lv_draw_image_dsc_t d;
            lv_draw_image_dsc_init(&d);
            d.src = &img;
            lv_draw_image(layer, &d, &a);
            drawn = tiles.status().shown > 0;
        }
    }
    paint(layer, a, drawn);
    furniture(layer, a, drawn);
}
} // namespace hz
