// Hoptics Zero: a Chasqui team on the map (zero_teammap.h). MIT licence, see LICENSE.
#include "zero_teammap.h"
#include "zero_insights.h"
#include "zero_model.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace hz
{
namespace
{
const lv_color_t BG = lv_color_hex(0x07151A), DARK = lv_color_hex(0x060C12), LINE = lv_color_hex(0x24505A),
                 TEXT = lv_color_hex(0xFFFFFF), MUTED = lv_color_hex(0x9AA8B6), CYAN = lv_color_hex(0x22D3EE),
                 GREEN = lv_color_hex(0x34D399), AMBER = lv_color_hex(0xFBBF24), RED = lv_color_hex(0xF87171),
                 BLUE = lv_color_hex(0x60A5FA), GREY = lv_color_hex(0x94A3B8), VIOLET = lv_color_hex(0xA78BFA),
                 ORANGE = lv_color_hex(0xFB923C), MINT = lv_color_hex(0x6EE7B7);
constexpr double kMaxLat = 85.05;
constexpr int kZoomMax = 17;

double worldX(double lo, int z) { return (lo + 180.0) / 360.0 * 256.0 * (double)(1u << z); }
double worldY(double la, int z)
{
    la = std::max(-kMaxLat, std::min(kMaxLat, la)) * M_PI / 180.0;
    return (1.0 - asinh(tan(la)) / M_PI) / 2.0 * 256.0 * (double)(1u << z);
}

void dot(lv_layer_t *l, int x, int y, int r, lv_color_t c, bool square = false)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = c, d.bg_opa = LV_OPA_COVER, d.radius = square ? 2 : LV_RADIUS_CIRCLE;
    const lv_area_t a = {x - r, y - r, x + r, y + r};
    lv_draw_rect(l, &d, &a);
}
void ring(lv_layer_t *l, int x, int y, int r, int wd, lv_color_t c, lv_opa_t opa)
{
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = c, d.width = wd, d.opa = opa, d.radius = (uint16_t)r, d.start_angle = 0, d.end_angle = 360;
    d.center.x = x, d.center.y = y;
    lv_draw_arc(l, &d);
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
std::string firstChar(const std::string &s)
{
    size_t n = 1;
    while (n < s.size() && ((uint8_t)s[n] & 0xC0) == 0x80)
        n++;
    return s.substr(0, n);
}
} // namespace

lv_color_t teamColor(int st)
{
    switch (st) {
    case ST_OK: return GREEN;
    case ST_MOVE: return CYAN;
    case ST_RALLY: return AMBER;
    case ST_HELP: return RED;
    case ST_S1:
    case ST_S2:
    case ST_S3: return BLUE;
    default: return GREY;
    }
}

const char *teamMarkWord(int kind)
{
    static const char *const W[MK_N] = {"Rally point", "Hazard", "Water", "Medical", "Checkpoint", "Note"};
    return kind >= 0 && kind < MK_N ? W[kind] : "Marker";
}

std::string teamAge(uint32_t then)
{
    const uint32_t s = (lv_tick_get() - then) / 1000;
    char b[16];
    if (s < 60)
        return "now";
    snprintf(b, sizeof(b), s < 3600 ? "%u min" : "%u h", (unsigned)(s < 3600 ? s / 60 : s / 3600));
    return b;
}

std::string teamWhere(hx::App &app, double la, double lo)
{
    static const char *const D[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    double x, y, km;
    int deg;
    if (!app.teamPos(x, y))
        return "";
    hx::Chasqui::distBearing(x, y, la, lo, km, deg);
    return hx::App::dist(km) + " " + D[((deg + 22) % 360) / 45];
}

std::string teamHops(const hx::Chasqui::Runner &u)
{
    if (u.hops < 0)
        return "";
    if (!u.hops)
        return "direct";
    return std::to_string(u.hops) + (u.hops == 1 ? " hop" : " hops");
}

// ---- trails ----
void TeamTrails::note(const hx::Chasqui &c)
{
    if (team != c.team())
        all.clear(), team = c.team();
    for (int i = 0; i < c.runnerCount(); i++) {
        const auto &u = c.runner(i);
        if (!u.hasPos)
            continue;
        auto it = std::find_if(all.begin(), all.end(), [&](const Trail &t) { return t.name == u.name; });
        if (it == all.end()) {
            if (all.size() >= 2 * (size_t)hx::Chasqui::kRunners) // made-up names coming and going: the oldest gives way
                all.erase(all.begin());
            all.push_back({u.name, 0, {}});
            it = all.end() - 1;
        }
        if (!it->pts.empty() && it->at == u.posMs)
            continue;
        it->at = u.posMs;
        if (it->pts.empty() || it->pts.back() != std::make_pair(u.lat, u.lon))
            it->pts.push_back({u.lat, u.lon});
        if (it->pts.size() > 12)
            it->pts.erase(it->pts.begin());
    }
}

const TeamTrails::Trail *TeamTrails::of(const char *name) const
{
    for (const Trail &t : all)
        if (t.name == name)
            return &t;
    return nullptr;
}

// ---- the map ----
TeamMap::~TeamMap()
{
    if (o)
        lv_obj_remove_event_cb_with_user_data(o, onEvent, this);
}

lv_obj_t *TeamMap::create(lv_obj_t *parent, hx::App *a, int wd, int ht, const Look &k)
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

void TeamMap::onEvent(lv_event_t *e)
{
    TeamMap *m = (TeamMap *)lv_event_get_user_data(e);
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

void TeamMap::redraw()
{
    if (o)
        lv_obj_invalidate(o);
}

bool TeamMap::xy(double la, double lo, int &x, int &y) const
{
    const double X = worldX(lo, z) - cx + w / 2.0, Y = worldY(la, z) - cy + h / 2.0;
    if (!(X > -200 && X < w + 200 && Y > -200 && Y < h + 200))
        return false;
    x = (int)lround(X), y = (int)lround(Y);
    return true;
}

bool TeamMap::at(int x, int y, double &la, double &lo) const
{
    if (!have)
        return false;
    const double n = 256.0 * (double)(1u << z);
    lo = (cx - w / 2.0 + x) / n * 360.0 - 180.0;
    la = atan(sinh(M_PI * (1 - 2 * (cy - h / 2.0 + y) / n))) * 180.0 / M_PI;
    return lo >= -180 && lo <= 180 && la >= -90 && la <= 90;
}

void TeamMap::fit()
{
    hx::Chasqui *c = app ? app->team() : nullptr;
    double la1 = 91, la2 = -91, lo1 = 181, lo2 = -181, la, lo;
    auto take = [&](double a, double b) {
        la1 = std::min(la1, a), la2 = std::max(la2, a), lo1 = std::min(lo1, b), lo2 = std::max(lo2, b);
    };
    if (app && app->teamPos(la, lo))
        take(la, lo);
    for (int i = 0; c && i < c->runnerCount(); i++)
        if (c->runner(i).hasPos)
            take(c->runner(i).lat, c->runner(i).lon);
    for (int i = 0; c && i < c->markCount(); i++)
        take(c->markAt(i).lat, c->markAt(i).lon);
    have = la1 <= la2;
    if (!have)
        return redraw();
    for (z = 15; z > 2; z--)
        if (fabs(worldX(lo2, z) - worldX(lo1, z)) < w * 0.78 && fabs(worldY(la1, z) - worldY(la2, z)) < h * 0.72)
            break;
    cx = (worldX(lo1, z) + worldX(lo2, z)) / 2, cy = (worldY(la1, z) + worldY(la2, z)) / 2;
    redraw();
}

void TeamMap::centre(double la, double lo, int minZoom)
{
    z = std::max(z, std::min(minZoom, kZoomMax));
    cx = worldX(lo, z), cy = worldY(la, z);
    have = true;
    redraw();
}

void TeamMap::request(int dx, int dy)
{
    hoptics::MapView v;
    v.z = (uint8_t)z;
    v.ox = (int32_t)lround(cx) - w / 2, v.oy = (int32_t)lround(cy) - h / 2;
    v.w = (int16_t)w, v.h = (int16_t)h;
    v.style = hoptics::MapStyle::Dark;
    v.bg = lv_color_to_u16(BG);
    if (dx || dy)
        tiles.shiftAndRequest(dx, dy, v);
    else
        tiles.request(v);
}

void TeamMap::pan(int dx, int dy)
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

void TeamMap::zoom(int step, int atX, int atY)
{
    const int nz = std::max(3, std::min(kZoomMax, z + step));
    if (!have || nz == z)
        return;
    if (atX < 0)
        atX = w / 2, atY = h / 2;
    const double f = pow(2.0, nz - z), px = cx - w / 2.0 + atX, py = cy - h / 2.0 + atY;
    cx = px * f - atX + w / 2.0, cy = py * f - atY + h / 2.0;
    z = nz;
    redraw();
}

std::string TeamMap::runnerAt(int x, int y) const
{
    hx::Chasqui *c = app ? app->team() : nullptr;
    std::string best;
    int bestD = (look.r * 3) * (look.r * 3);
    for (int i = 0; have && c && i < c->runnerCount(); i++) {
        const auto &u = c->runner(i);
        int px, py;
        if (!u.hasPos || !xy(u.lat, u.lon, px, py))
            continue;
        const int d = (px - x) * (px - x) + (py - y) * (py - y);
        if (d < bestD)
            bestD = d, best = u.name;
    }
    return best;
}

void TeamMap::tick(uint32_t ms)
{
    if (!o)
        return;
    if (tiles.takeDirty())
        redraw();
    hx::Chasqui *c = app ? app->team() : nullptr;
    if ((int32_t)(ms - pulseAt) < 500)
        return;
    pulseAt = ms;
    pulse = !pulse;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    for (int i = 0; have && c && i < c->runnerCount(); i++) { // only the rings: a TV-sized map isn't drawn twice a second
        int x, y;
        if (!c->runner(i).help || !c->runner(i).hasPos || !xy(c->runner(i).lat, c->runner(i).lon, x, y))
            continue;
        const int r = look.r * 3 + 4;
        const lv_area_t b = {a.x1 + x - r, a.y1 + y - r, a.x1 + x + r, a.y1 + y + r};
        lv_obj_invalidate_area(o, &b);
    }
}

void TeamMap::draw(lv_layer_t *layer, const lv_area_t &a)
{
    lv_draw_rect_dsc_t bg;
    lv_draw_rect_dsc_init(&bg);
    bg.bg_color = BG, bg.bg_opa = LV_OPA_COVER;
    lv_draw_rect(layer, &bg, &a);
    hx::Chasqui *c = app ? app->team() : nullptr;
    auto words = [&](const lv_font_t *f, const std::string &t, int x, int y, lv_color_t col) {
        lv_draw_label_dsc_t d;
        lv_draw_label_dsc_init(&d);
        d.font = f, d.color = col, d.text = t.c_str(), d.text_local = 1;
        lv_point_t s;
        lv_text_get_size(&s, t.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        const lv_area_t b = {x, y, x + s.x, y + s.y};
        lv_draw_label(layer, &d, &b);
    };
    auto size = [&](const lv_font_t *f, const std::string &t) {
        lv_point_t s;
        lv_text_get_size(&s, t.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        return s;
    };
    if (!c || !have) {
        const std::string t = "No positions yet";
        const lv_point_t s = size(look.name, t);
        return words(look.name, t, a.x1 + (w - s.x) / 2, a.y1 + (h - s.y) / 2, MUTED);
    }
    // the street map, when it's on (More > Position). The Zero's setting is the TV's too
    const bool streets = model.uiPref("maptiles", 1) != 0;
    bool drawn = false;
    if (streets) {
        if (uint16_t *buf = tiles.buffer((int16_t)w, (int16_t)h)) {
            if (img.data != (const uint8_t *)buf) {
                std::fill_n(buf, (size_t)w * h, lv_color_to_u16(BG));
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
    const int ox = a.x1, oy = a.y1, r = look.r, thin = look.big ? 2 : 1;
    double myLa = 0, myLo = 0;
    int mx = 0, my = 0;
    const bool me = app->teamPos(myLa, myLo), meIn = me && xy(myLa, myLo, mx, my);
    // range rings round this radio when there is no map under them: 1, 2 or 5 of the unit apart
    if (!drawn && meIn) {
        const double kmPx = 40075.017 * cos(myLa * M_PI / 180.0) / (256.0 * (double)(1u << z));
        double step = 0.1;
        for (int k = 0; step / kmPx < h / 5.0 && k < 20; k++)
            step *= k % 3 == 1 ? 2.5 : 2;
        for (int k = 1; k <= 6; k++) {
            const int rr = (int)(step * k / kmPx);
            if (rr > 2 * w)
                break;
            ring(layer, ox + mx, oy + my, rr, 1, LINE, LV_OPA_70);
            words(look.small, hx::App::dist(step * k), ox + mx + 3, oy + my - rr + 1, MUTED);
        }
    }
    // the way to whoever needs help
    for (int i = 0; me && i < c->runnerCount(); i++) {
        const auto &u = c->runner(i);
        if (!u.help || !u.hasPos)
            continue;
        double x1 = worldX(myLo, z) - cx + w / 2.0, y1 = worldY(myLa, z) - cy + h / 2.0;
        double x2 = worldX(u.lon, z) - cx + w / 2.0, y2 = worldY(u.lat, z) - cy + h / 2.0;
        if (clip(x1, y1, x2, y2, -8, -8, w + 8, h + 8))
            seg(layer, ox + (int)x1, oy + (int)y1, ox + (int)x2, oy + (int)y2, look.big ? 4 : 2, RED, LV_OPA_COVER, look.big ? 12 : 5);
    }
    for (int i = 0; i < c->runnerCount(); i++) { // where they came from
        const auto &u = c->runner(i);
        const TeamTrails::Trail *t = trails.of(u.name);
        for (size_t k = 1; t && k < t->pts.size(); k++) {
            double x1 = worldX(t->pts[k - 1].second, z) - cx + w / 2.0, y1 = worldY(t->pts[k - 1].first, z) - cy + h / 2.0;
            double x2 = worldX(t->pts[k].second, z) - cx + w / 2.0, y2 = worldY(t->pts[k].first, z) - cy + h / 2.0;
            if (clip(x1, y1, x2, y2, -8, -8, w + 8, h + 8))
                seg(layer, ox + (int)x1, oy + (int)y1, ox + (int)x2, oy + (int)y2, look.big ? 4 : 2, teamColor(u.st), LV_OPA_60);
        }
    }
    // names never cover a dot or each other: beside it, else above or below, else left out (the list has them all). The
    // one selected and a call for help always show
    std::vector<lv_area_t> taken;
    struct Tag {
        int x, y, off;
        std::string t;
        lv_color_t c;
        bool must;
        const lv_font_t *f;
    };
    std::vector<Tag> tags;
    for (int i = 0; i < c->markCount(); i++) {
        const auto &k = c->markAt(i);
        int x, y;
        if (!xy(k.lat, k.lon, x, y))
            continue;
        const bool quick = k.id[0] == 'q';
        const lv_color_t col = k.kind == MK_HAZ ? ORANGE : quick ? MINT : VIOLET;
        lv_draw_triangle_dsc_t d;
        lv_draw_triangle_dsc_init(&d);
        d.color = col, d.opa = LV_OPA_COVER;
        const int m = r, X = ox + x, Y = oy + y; // a diamond standing on its place
        d.p[0].x = X, d.p[0].y = Y - 3 * m, d.p[1].x = X - m, d.p[1].y = Y - 3 * m / 2, d.p[2].x = X + m, d.p[2].y = Y - 3 * m / 2;
        lv_draw_triangle(layer, &d);
        d.p[0].y = Y;
        lv_draw_triangle(layer, &d);
        taken.push_back({x - m, y - 3 * m, x + m, y});
        if (look.big || crossOn)
            tags.push_back({x, y - 3 * m / 2, m + 5, k.label[0] ? k.label : teamMarkWord(k.kind), col, false, look.small});
    }
    for (int i = c->runnerCount() - 1; i >= 0; i--) { // HELP last, so on top
        const auto &u = c->runner(i);
        int x, y;
        if (!u.hasPos || !xy(u.lat, u.lon, x, y))
            continue;
        const bool on = sel == u.name;
        if (u.help)
            ring(layer, ox + x, oy + y, pulse ? r * 3 : r * 2, look.big ? 4 : 2, RED, pulse ? LV_OPA_50 : LV_OPA_80);
        dot(layer, ox + x, oy + y, r + thin + (on ? 1 : 0), on ? TEXT : DARK, u.post);
        dot(layer, ox + x, oy + y, r, teamColor(u.st), u.post);
        taken.push_back({x - r, y - r, x + r, y + r});
        const std::string nm = ins::tvText(u.name, look.name);
        const bool must = on || u.help;
        tags.push_back({x, y, u.help ? r * 3 + 3 : r + 4, look.big || must ? nm : firstChar(nm), u.help ? lv_color_hex(0xFCA5A5) : TEXT, must, must || look.big ? look.name : look.small});
    }
    if (meIn) {
        dot(layer, ox + mx, oy + my, r + thin, TEXT);
        dot(layer, ox + mx, oy + my, r, teamColor(c->myStatus()));
        taken.push_back({mx - r, my - r, mx + r, my + r});
        tags.push_back({mx, my, r + 4, "You", TEXT, true, look.name});
    }
    std::reverse(tags.begin(), tags.end());
    std::stable_sort(tags.begin(), tags.end(), [](const Tag &p, const Tag &q) { return p.must > q.must; });
    for (const Tag &t : tags) {
        const std::string txt = ins::tvText(t.t.c_str(), t.f);
        const lv_point_t s = size(t.f, txt);
        const int py = look.big ? 3 : 1, H = s.y + 2 * py, W = s.x + 6;
        const int cand[4][2] = {{t.x + t.off, t.y - H / 2}, {t.x - t.off - W, t.y - H / 2}, {t.x - W / 2, t.y - t.off - H}, {t.x - W / 2, t.y + t.off}};
        int pick = t.must ? 0 : -1;
        for (int k = 0; k < 4; k++) {
            const lv_area_t b = {cand[k][0], cand[k][1], cand[k][0] + W, cand[k][1] + H};
            if (b.x1 < 0 || b.y1 < 0 || b.x2 >= w || b.y2 >= h || std::any_of(taken.begin(), taken.end(), [&](const lv_area_t &q) { return over(b, q); }))
                continue;
            pick = k;
            break;
        }
        if (pick < 0)
            continue;
        const lv_area_t b = {cand[pick][0], cand[pick][1], cand[pick][0] + W, cand[pick][1] + H};
        taken.push_back(b);
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = DARK, d.bg_opa = LV_OPA_80, d.radius = look.big ? 6 : 3;
        const lv_area_t ba = {ox + b.x1, oy + b.y1, ox + b.x2, oy + b.y2};
        lv_draw_rect(layer, &d, &ba);
        words(t.f, txt, ox + b.x1 + 3, oy + b.y1 + py, t.c);
    }
    if (crossOn) { // where a marker would go
        const int X = ox + w / 2, Y = oy + h / 2, n = r + 1;
        seg(layer, X - n, Y, X + n, Y, 3, DARK, LV_OPA_COVER), seg(layer, X, Y - n, X, Y + n, 3, DARK, LV_OPA_COVER);
        seg(layer, X - n, Y, X + n, Y, 1, TEXT, LV_OPA_COVER), seg(layer, X, Y - n, X, Y + n, 1, TEXT, LV_OPA_COVER);
    }
    if (drawn) { // the map's makers, as their licence asks
        const std::string t = "(c) OpenStreetMap";
        const lv_point_t s = size(look.small, t);
        words(look.small, t, a.x2 - s.x - 4, a.y2 - s.y - 1, MUTED);
    }
}
} // namespace hz
