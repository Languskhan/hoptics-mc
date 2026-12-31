// Hoptics Zero: a Chasqui team on the map (zero_teammap.h). MIT licence, see LICENSE.
#include "zero_teammap.h"
#include "zero_theme.h"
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
const Fixed DARK{0x060C12}, TEXT{0xFFFFFF}, CYAN{0x22D3EE},
            GREEN{0x34D399}, AMBER{0xFBBF24}, RED{0xF87171},
            BLUE{0x60A5FA}, GREY{0x94A3B8}, VIOLET{0xA78BFA},
            ORANGE{0xFB923C}, MINT{0x6EE7B7};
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
bool TeamMap::fit()
{
    hx::Chasqui *c = app ? app->team() : nullptr;
    Bounds b;
    double la, lo;
    if (app && app->teamPos(la, lo))
        b.take(la, lo);
    for (int i = 0; c && i < c->runnerCount(); i++)
        if (c->runner(i).hasPos)
            b.take(c->runner(i).lat, c->runner(i).lon);
    for (int i = 0; c && i < c->markCount(); i++)
        b.take(c->markAt(i).lat, c->markAt(i).lon);
    if (b.la1 > b.la2 && fitted())
        return false; // nobody and nothing has a place now: the map stays where it was, not blank with its keys dead
    fitTo(b, 15);
    return fitted();
}

TeamMap::Hit TeamMap::hit(int x, int y) const
{
    hx::Chasqui *c = app ? app->team() : nullptr;
    Hit best;
    int bestD = (look.r * 3) * (look.r * 3);
    for (int i = 0; fitted() && c && i < c->runnerCount(); i++) {
        const auto &u = c->runner(i);
        int px, py;
        if (!u.hasPos || !xy(u.lat, u.lon, px, py))
            continue;
        const int d = (px - x) * (px - x) + (py - y) * (py - y);
        if (d < bestD)
            bestD = d, best.runner = u.name;
    }
    for (int i = 0; fitted() && c && i < c->markCount(); i++) {
        const auto &k = c->markAt(i);
        int px, py;
        if (!xy(k.lat, k.lon, px, py))
            continue;
        py -= 3 * look.r / 2; // the diamond stands on its place: its middle is above it
        const int d = (px - x) * (px - x) + (py - y) * (py - y);
        if (d < bestD)
            bestD = d, best.runner.clear(), best.mark = &k;
    }
    return best;
}

void TeamMap::tick(uint32_t ms)
{
    if (!o)
        return;
    tickTiles();
    hx::Chasqui *c = app ? app->team() : nullptr;
    if ((int32_t)(ms - pulseAt) < 500)
        return;
    pulseAt = ms;
    pulse = !pulse;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    for (int i = 0; fitted() && c && i < c->runnerCount(); i++) { // only the rings: a TV-sized map isn't drawn twice a second
        int x, y;
        if (!c->runner(i).help || !c->runner(i).hasPos || !xy(c->runner(i).lat, c->runner(i).lon, x, y))
            continue;
        const int r = look.r * 3 + 4;
        const lv_area_t b = {a.x1 + x - r, a.y1 + y - r, a.x1 + x + r, a.y1 + y + r};
        lv_obj_invalidate_area(o, &b);
    }
}

void TeamMap::paint(lv_layer_t *layer, const lv_area_t &a, bool streets)
{
    hx::Chasqui *c = app ? app->team() : nullptr;
    if (!c)
        return;
    const int r = look.r, thin = look.big ? 2 : 1;
    double myLa = 0, myLo = 0;
    int mx = 0, my = 0;
    const bool me = app->teamPos(myLa, myLo), meIn = me && xy(myLa, myLo, mx, my);
    if (!streets && meIn)
        rings(layer, a, myLa, myLo);
    // the way to whoever needs help
    for (int i = 0; me && i < c->runnerCount(); i++) {
        const auto &u = c->runner(i);
        if (!u.help || !u.hasPos)
            continue;
        line(layer, a, myLa, myLo, u.lat, u.lon, look.big ? 4 : 2, RED, LV_OPA_COVER, look.big ? 12 : 5);
    }
    for (int i = 0; i < c->runnerCount(); i++) { // where they came from
        const auto &u = c->runner(i);
        const TeamTrails::Trail *t = trails.of(u.name);
        for (size_t k = 1; t && k < t->pts.size(); k++)
            line(layer, a, t->pts[k - 1].first, t->pts[k - 1].second, t->pts[k].first, t->pts[k].second, look.big ? 4 : 2, teamColor(u.st), LV_OPA_60);
    }
    // names never cover a dot or each other: beside it, else above or below, else left out (the list has them all). The
    // one selected and a call for help always show
    std::vector<lv_area_t> taken;
    std::vector<Tag> names;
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
        const bool on = markOwner == k.owner && markId == k.id;
        if (on)
            ring(layer, a, x, y - 3 * r / 2, r * 2 + 2, look.big ? 4 : 2, TEXT, LV_OPA_COVER);
        const int m = r, X = a.x1 + x, Y = a.y1 + y; // a diamond standing on its place
        d.p[0].x = X, d.p[0].y = Y - 3 * m, d.p[1].x = X - m, d.p[1].y = Y - 3 * m / 2, d.p[2].x = X + m, d.p[2].y = Y - 3 * m / 2;
        lv_draw_triangle(layer, &d);
        d.p[0].y = Y;
        lv_draw_triangle(layer, &d);
        taken.push_back({x - m, y - 3 * m, x + m, y});
        if (look.big || crossOn || on)
            names.push_back({x, y - 3 * m / 2, m + 5, k.label[0] ? k.label : teamMarkWord(k.kind), on ? TEXT : col, on, look.small});
    }
    for (int i = c->runnerCount() - 1; i >= 0; i--) { // HELP last, so on top
        const auto &u = c->runner(i);
        int x, y;
        if (!u.hasPos || !xy(u.lat, u.lon, x, y))
            continue;
        const bool on = sel == u.name;
        if (u.help)
            ring(layer, a, x, y, pulse ? r * 3 : r * 2, look.big ? 4 : 2, RED, pulse ? LV_OPA_50 : LV_OPA_80);
        dot(layer, a, x, y, r + thin + (on ? 1 : 0), on ? TEXT : DARK, u.post);
        dot(layer, a, x, y, r, teamColor(u.st), u.post);
        const bool old = c->oldPos(u); // hollow, with its age: where they were, not where they are
        if (old)
            dot(layer, a, x, y, r / 2 + 1, DARK, u.post);
        taken.push_back({x - r, y - r, x + r, y + r});
        const std::string nm = ins::tvText(u.name, look.name) + (old && (look.big || on || u.help) ? " " + teamAge(u.posMs) : "");
        const bool must = on || u.help;
        names.push_back({x, y, u.help ? r * 3 + 3 : r + 4, look.big || must ? nm : firstChar(nm), u.help ? Fixed{0xFCA5A5} : TEXT, must, must || look.big ? look.name : look.small});
    }
    if (meIn) {
        dot(layer, a, mx, my, r + thin, TEXT);
        dot(layer, a, mx, my, r, teamColor(c->myStatus()));
        taken.push_back({mx - r, my - r, mx + r, my + r});
        names.push_back({mx, my, r + 4, "You", TEXT, true, look.name});
    }
    std::reverse(names.begin(), names.end());
    tags(layer, a, names, taken);
    if (crossOn) // where a marker would go
        crossHair(layer, a);
}
} // namespace hz
