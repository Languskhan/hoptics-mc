// Hoptics Zero: a packet's trip on a map (zero_reachmap.h). MIT licence, see LICENSE.
#include "zero_reachmap.h"
#include "zero_insights.h"
#include <algorithm>
#include <cmath>

namespace hz
{
namespace
{
const lv_color_t DARK = lv_color_hex(0x060C12), TEXT = lv_color_hex(0xFFFFFF), CYAN = lv_color_hex(0x22D3EE), GREEN = lv_color_hex(0x34D399),
                 AMBER = lv_color_hex(0xFBBF24), VIOLET = lv_color_hex(0xA78BFA), PINK = lv_color_hex(0xF472B6);
constexpr double kHopMs = 700; // one hop of the replay
constexpr uint32_t kFrameMs = 70;
std::string shortName(const std::string &s, size_t n) // by letters, not bytes
{
    size_t i = 0, k = 0;
    for (; i < s.size() && k < n; k++)
        for (i++; i < s.size() && ((uint8_t)s[i] & 0xC0) == 0x80;)
            i++;
    return i < s.size() ? s.substr(0, i) + ".." : s;
}
} // namespace

lv_color_t hopColor(int d) { return d <= 1 ? GREEN : d == 2 ? CYAN : d == 3 ? VIOLET : AMBER; }

std::string reachWhere(const Spot &from, const Spot &at)
{
    static const char *const D[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    const double km = kmApart(from, at);
    return km < 0 ? "" : hx::App::dist(km) + " " + D[((bearingTo(from, at) + 22) % 360) / 45];
}

void ReachMap::set(const Trip &t, const Spot &f, const std::string &name)
{
    trip = t, from = f, fromName = name;
    if (sel >= stops())
        sel = -1;
    select(sel);
}

void ReachMap::fit()
{
    Bounds b;
    if (from.ok)
        b.take(from.lat, from.lon);
    for (const Hop &h : trip.hops)
        if (h.at.ok && !(h.guess && kmApart(from, h.at) > 500)) // a wrong guess far away doesn't shrink the map to nothing
            b.take(h.at.lat, h.at.lon);
    for (const Watcher &w : trip.watchers)
        if (w.at.ok)
            b.take(w.at.lat, w.at.lon);
    fitTo(b, 13);
}

Spot ReachMap::stopAt(int i) const
{
    const int n = (int)trip.watchers.size();
    return i < 0 || i >= stops() ? Spot() : i < n ? trip.watchers[(size_t)i].at : trip.hops[(size_t)(i - n)].at;
}

void ReachMap::select(int i)
{
    sel = i < 0 || i >= stops() ? -1 : i;
    lit.assign(trip.hops.size(), false);
    const int n = (int)trip.watchers.size();
    if (sel >= 0 && sel < n) {
        for (const std::string &c : trip.watchers[(size_t)sel].path) {
            const int h = trip.hop(c);
            if (h >= 0)
                lit[(size_t)h] = true;
        }
    } else if (sel >= n)
        for (int h = sel - n, k = 0; h >= 0 && k < 64; h = trip.hops[(size_t)h].up, k++)
            lit[(size_t)h] = true;
    redraw();
}

void ReachMap::show(int i)
{
    select(i);
    const Spot at = stopAt(sel);
    if (!at.ok)
        return;
    Bounds b;
    b.take(at.lat, at.lon);
    if (from.ok)
        b.take(from.lat, from.lon);
    for (size_t h = 0; h < lit.size(); h++)
        if (lit[h] && trip.hops[h].at.ok)
            b.take(trip.hops[h].at.lat, trip.hops[h].at.lon);
    fitTo(b, 14);
}

void ReachMap::play()
{
    step = 0;
    playAt = lv_tick_get() | 1;
    redraw();
}

void ReachMap::tick(uint32_t)
{
    tickTiles();
    if (!playAt)
        return;
    const uint32_t now = lv_tick_get();
    if ((int32_t)(now - frameAt) < (int32_t)kFrameMs)
        return;
    frameAt = now;
    step = std::max<int32_t>(0, (int32_t)(now - playAt)) / kHopMs;
    if (step > trip.depth + 1.2)
        playAt = 0, step = 1e9;
    redraw();
}

Spot ReachMap::before(int h, int &d) const
{
    d = 0;
    for (int k = 0; h >= 0 && h < (int)trip.hops.size() && k < 64; h = trip.hops[(size_t)h].up, k++)
        if (trip.hops[(size_t)h].at.ok) {
            d = trip.hops[(size_t)h].d;
            return trip.hops[(size_t)h].at;
        }
    return from;
}

void ReachMap::paint(lv_layer_t *l, const lv_area_t &a, bool streets)
{
    const int r = look.r, wd = look.big ? 4 : 2, thin = look.big ? 2 : 1, nw = (int)trip.watchers.size();
    if (!streets && from.ok)
        rings(l, a, from.lat, from.lon);
    const bool picked = sel >= 0;
    // the lines first: each repeater from the one before it, then each observer from the last one that carried it there
    for (int pass = 0; pass < 2; pass++) { // the chosen route on top
        for (size_t i = 0; i < trip.hops.size(); i++) {
            const Hop &h = trip.hops[i];
            const bool on = picked && lit[i];
            int d0;
            const Spot p = before(h.up, d0);
            if (on != (pass == 1) || !h.at.ok || !p.ok || step <= h.d - 1)
                continue;
            line(l, a, p.lat, p.lon, h.at.lat, h.at.lon, on ? wd + thin : wd, hopColor(h.d), picked && !on ? LV_OPA_30 : LV_OPA_80,
                 h.guess ? (look.big ? 12 : 5) : 0, std::min(1.0, step - (h.d - 1)));
        }
        for (int i = 0; i < nw; i++) {
            const Watcher &w = trip.watchers[(size_t)i];
            const bool on = sel == i;
            int d0 = 0;
            const Spot p = w.path.empty() ? (w.direct ? from : Spot()) : before(trip.hop(w.path.back()), d0);
            const double at = (double)w.path.size();
            if (on != (pass == 1) || !w.at.ok || !p.ok || step <= at)
                continue;
            line(l, a, p.lat, p.lon, w.at.lat, w.at.lon, on ? wd + thin : thin, PINK, picked && !on ? LV_OPA_20 : LV_OPA_70, look.big ? 8 : 4, std::min(1.0, step - at));
        }
    }
    std::vector<lv_area_t> taken;
    std::vector<Tag> names;
    int x, y;
    auto stop = [&](const Spot &at, lv_color_t c, bool square, bool on, bool guess, const std::string &name, const lv_font_t *f, bool must) {
        if (!at.ok || !xy(at.lat, at.lon, x, y))
            return;
        dot(l, a, x, y, r + thin + (on ? 1 : 0), on ? TEXT : DARK, square);
        dot(l, a, x, y, r, c, square);
        if (guess) // which repeater it was isn't certain: hollow
            dot(l, a, x, y, r - (look.big ? 3 : 2), DARK, square);
        taken.push_back({x - r, y - r, x + r, y + r});
        names.push_back({x, y, r + 4, look.big || on ? ins::tvText(name.c_str(), f) : shortName(ins::tvText(name.c_str(), f), 12), TEXT, must, f});
    };
    for (int i = nw - 1; i >= 0; i--) {
        const Watcher &w = trip.watchers[(size_t)i];
        if (step >= (double)w.path.size() + 1 && i != sel)
            stop(w.at, PINK, true, false, false, w.name, look.small, false);
    }
    for (size_t i = trip.hops.size(); i-- > 0;) {
        const Hop &h = trip.hops[i];
        if (step >= h.d && (int)i + nw != sel)
            stop(h.at, hopColor(h.d), false, picked && lit[i], h.guess, h.name.empty() ? h.code : h.name, look.small, picked && lit[i] && look.big);
    }
    stop(from, TEXT, false, false, false, fromName, look.name, true);
    if (sel >= 0 && !playAt) {
        if (sel < nw)
            stop(trip.watchers[(size_t)sel].at, PINK, true, true, false, trip.watchers[(size_t)sel].name, look.name, true);
        else {
            const Hop &h = trip.hops[(size_t)(sel - nw)];
            stop(h.at, hopColor(h.d), false, true, h.guess, h.name.empty() ? h.code : h.name, look.name, true);
        }
    }
    std::reverse(names.begin(), names.end());
    tags(l, a, names, taken);
}
} // namespace hz
