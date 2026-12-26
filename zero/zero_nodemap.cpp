// Hoptics Zero: the nodes on the TV's map (zero_nodemap.h). MIT licence, see LICENSE.
#include "zero_nodemap.h"
#include "zero_insights.h"
#include <algorithm>

namespace hz
{
namespace
{
const lv_color_t DARK = lv_color_hex(0x060C12), TEXT = lv_color_hex(0xFFFFFF), CYAN = lv_color_hex(0x22D3EE), GREEN = lv_color_hex(0x34D399),
                 AMBER = lv_color_hex(0xFBBF24), VIOLET = lv_color_hex(0xA78BFA), GREY = lv_color_hex(0x94A3B8);
}

lv_color_t NodeMap::color(hx::NodeType t)
{
    switch (t) {
    case hx::NodeType::Repeater: return CYAN;
    case hx::NodeType::Room: return VIOLET;
    case hx::NodeType::Chat: return GREEN;
    case hx::NodeType::Sensor: return AMBER;
    default: return GREY;
    }
}

void NodeMap::set(std::vector<Pin> v, const Spot &f)
{
    from = f;
    v.erase(std::remove_if(v.begin(), v.end(), [](const Pin &p) { return !p.at.ok || p.key.empty(); }), v.end());
    std::vector<std::pair<double, size_t>> order(v.size());
    for (size_t i = 0; i < v.size(); i++)
        order[i] = {from.ok ? kmApart(from, v[i].at) : -(double)v[i].last, i};
    std::sort(order.begin(), order.end());
    all.clear();
    for (const auto &o : order)
        all.push_back(std::move(v[o.second]));
    redraw();
}

const NodeMap::Pin *NodeMap::chosen() const
{
    for (const Pin &p : all)
        if (!sel.empty() && p.key == sel)
            return &p;
    return nullptr;
}

void NodeMap::show(const std::string &key)
{
    sel = key;
    Bounds b;
    if (const Pin *p = chosen()) {
        b.take(p->at.lat, p->at.lon);
        if (from.ok)
            b.take(from.lat, from.lon);
        fitTo(b, 14);
    }
    redraw();
}

void NodeMap::fitAll()
{
    Bounds b;
    if (from.ok)
        b.take(from.lat, from.lon);
    for (const Pin &p : all)
        if (!from.ok || kmApart(from, p.at) < 500) // one wrong position far away doesn't shrink the map to nothing
            b.take(p.at.lat, p.at.lon);
    fitTo(b, 14);
}

std::string NodeMap::next(int dir) const
{
    const int n = (int)all.size();
    if (!n)
        return "";
    const Pin *p = chosen();
    return all[p ? (size_t)(((int)(p - all.data()) + dir + n) % n) : 0].key;
}

std::string NodeMap::pinAt(int x, int y) const
{
    std::string best;
    int bestD = (look.r * 3) * (look.r * 3);
    for (const Pin &p : all) {
        int px, py;
        if (!fitted() || !xy(p.at.lat, p.at.lon, px, py))
            continue;
        const int d = (px - x) * (px - x) + (py - y) * (py - y);
        if (d < bestD)
            bestD = d, best = p.key;
    }
    return best;
}

void NodeMap::paint(lv_layer_t *l, const lv_area_t &a, bool streets)
{
    const int r = look.r, thin = 2;
    if (!streets && from.ok)
        rings(l, a, from.lat, from.lon);
    const Pin *on = chosen();
    if (on && from.ok)
        line(l, a, from.lat, from.lon, on->at.lat, on->at.lon, 4, color(on->type), LV_OPA_80, 12);
    std::vector<lv_area_t> taken;
    std::vector<Tag> names;
    size_t drawn = 0;
    auto pin = [&](const Pin &p, bool chosenOne) {
        int x, y;
        if (!xy(p.at.lat, p.at.lon, x, y) || (!chosenOne && (x < -r || y < -r || x > w + r || y > h + r)))
            return;
        dot(l, a, x, y, r + thin + (chosenOne ? 1 : 0), chosenOne ? TEXT : DARK);
        dot(l, a, x, y, r, color(p.type));
        if (!p.fresh) // not heard for a day: hollow
            dot(l, a, x, y, r - 3, DARK);
        taken.push_back({x - r, y - r, x + r, y + r});
        const std::string nm = p.key.rfind("MT ", 0) == 0 ? p.key.substr(3) : p.key;
        if (chosenOne || names.size() < kNamed)
            names.push_back({x, y, r + 4, ins::screenName(nm, 32), TEXT, chosenOne, chosenOne ? look.name : look.small});
        drawn++;
    };
    for (const Pin &p : all)
        if (&p != on && drawn < kDrawn)
            pin(p, false);
    int x, y;
    if (from.ok && xy(from.lat, from.lon, x, y)) {
        dot(l, a, x, y, r + thin, DARK);
        dot(l, a, x, y, r, TEXT);
        taken.push_back({x - r, y - r, x + r, y + r});
        names.push_back({x, y, r + 4, "You", TEXT, true, look.name});
    }
    if (on)
        pin(*on, true);
    tags(l, a, names, taken);
}
} // namespace hz
