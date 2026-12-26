// Hoptics Zero: the TV's node map: who is where. Opened on one node from its own page ("See on map"), or on everyone
// from the Nodes page. Drag it, zoom with the wheel, click a node; the one chosen is beside it, with what can be done.
// MIT licence, see LICENSE.
#include "zero_dash.h"
#include "zero_model.h"
#include <algorithm>
#include <cstdlib>
#include <ctime>

namespace hz
{
namespace
{
const lv_color_t LINE = lv_color_hex(0x243141), TEXT = lv_color_hex(0xE6EDF3), MUTED = lv_color_hex(0x8695A5), CYAN = lv_color_hex(0x22D3EE);

void set(lv_obj_t *l, const std::string &t)
{
    const std::string v = l ? ins::tvText(t.c_str(), lv_obj_get_style_text_font(l, LV_PART_MAIN)) : std::string();
    if (l && v != lv_label_get_text(l))
        lv_label_set_text(l, v.c_str());
}
void see(lv_obj_t *o, bool on)
{
    if (o && lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) == on)
        lv_obj_set_flag(o, LV_OBJ_FLAG_HIDDEN, !on);
}
lv_obj_t *plain(lv_obj_t *p, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}
const char *typeWord(hx::NodeType t)
{
    return t == hx::NodeType::Chat ? "Client" : t == hx::NodeType::Repeater ? "Repeater" : t == hx::NodeType::Room ? "Room server" : t == hx::NodeType::Sensor ? "Sensor" : "Node";
}
std::string ago(uint32_t now, uint32_t t)
{
    const uint32_t s = now > t ? now - t : 0;
    return !t ? "not heard yet" : s < 60 ? "heard now" : "heard " + (s < 3600 ? std::to_string(s / 60) + " min" : s < 86400 ? std::to_string(s / 3600) + " h" : std::to_string(s / 86400) + " d") + " ago";
}
} // namespace

void Dashboard::buildNodeMap()
{
    lv_obj_t *pg = pageObj[P_NMAP];
    const int P = P_NMAP;
    nmKeys = false;
    if (!pg)
        return;
    const int mw = px(648), mh = px(436), b = std::max(1, px(1)); // as the team's and Reach's: they share one picture of the streets
    lv_obj_t *mf = plain(pg, px(12), px(50), mw, mh);
    lv_obj_set_style_border_width(mf, b, 0);
    lv_obj_set_style_border_color(mf, lv_color_mix(CYAN, LINE, 110), 0);
    frameRing(mf);
    if (!nMap)
        nMap.reset(new NodeMap(model, hoptics::TileMap::second()));
    NodeMap::Look k;
    k.name = fBody, k.small = fSmall, k.r = px(6), k.big = true;
    lv_obj_t *m = nMap->create(mf, app, mw - 2 * b, mh - 2 * b, k);
    act(m, P, [this] {
        if (!lv_indev_active()) { // OK from the keys: the arrows move the map now
            nmKeys = true;
            return renderNodeMap(true);
        }
        if (nmMoved > px(5))
            return;
        lv_area_t a;
        lv_obj_get_coords(nMap->obj(), &a);
        nMap->select(nMap->pinAt(ptX - a.x1, ptY - a.y1));
        renderNodeMap(true);
    });
    lv_obj_add_event_cb(
        m,
        [](lv_event_t *e) {
            Dashboard *d = (Dashboard *)lv_event_get_user_data(e);
            const lv_event_code_t code = lv_event_get_code(e);
            if (code == LV_EVENT_PRESSED)
                d->nmMoved = 0;
            if (code != LV_EVENT_PRESSING)
                return;
            lv_indev_t *in = lv_indev_active();
            lv_point_t v = {0, 0};
            if (in)
                lv_indev_get_vect(in, &v);
            d->nmMoved = std::min(100000, d->nmMoved + std::abs((int)v.x) + std::abs((int)v.y));
            if (d->nmMoved > d->px(5))
                d->nMap->pan(-v.x, -v.y);
        },
        LV_EVENT_ALL, this);
    lv_obj_t *zb = plain(mf, mw - px(44), px(8), px(38), px(108));
    lv_obj_set_flex_flow(zb, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(zb, px(6), 0);
    lv_obj_remove_flag(zb, LV_OBJ_FLAG_CLICKABLE);
    auto zbtn = [&](const char *t, std::function<void()> f) {
        lv_obj_t *o = button(zb, t, TEXT, P, std::move(f));
        lv_obj_set_size(o, px(34), px(28));
        lv_obj_center(lv_obj_get_child(o, 0));
        lv_obj_set_style_pad_all(o, 0, 0);
    };
    zbtn(LV_SYMBOL_PLUS, [this] { nMap->zoom(1); });
    zbtn(LV_SYMBOL_MINUS, [this] { nMap->zoom(-1); });
    zbtn("Fit", [this] { nMap->select(""), nMap->fitAll(), renderNodeMap(true); });

    // the one chosen, and what can be done with it
    lv_obj_t *c = card(pg, 672, 50, 276, 200, "ON THE MAP", CYAN);
    auto mk = [&](const lv_font_t *f, lv_color_t col, int y, int lines) {
        lv_obj_t *l = lv_label_create(c);
        lv_obj_set_style_text_font(l, f, 0);
        lv_obj_set_style_text_color(l, col, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(l, 0, px(y));
        lv_obj_set_width(l, px(260));
        dashLines(l, lines);
        lv_label_set_text(l, "");
        return l;
    };
    nmName = mk(fBody, TEXT, 22, 1), nmSub = mk(fSmall, MUTED, 44, 5);
    lv_obj_t *row = plain(c, 0, px(150), px(260), px(28));
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, px(6), 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);
    nmOpen = button(row, LV_SYMBOL_EYE_OPEN "  Its page", TEXT, P, [this] {
        if (const NodeMap::Pin *p = nMap->chosen())
            openNodePage(std::string(p->key));
    });
    nmChat = button(row, LV_SYMBOL_EDIT "  Message", TEXT, P, [this] {
        const NodeMap::Pin *p = nMap->chosen();
        hx::Contact to;
        if (!p || !contactFor(p->key, to))
            return;
        hx::ConvKey k;
        k.dm = true;
        memcpy(k.key, to.key, 6);
        openChatHere(k, to.name);
    });
    // what the colours mean
    lv_obj_t *lc = card(pg, 672, 258, 276, 160, "WHAT THE DOTS ARE", CYAN);
    static const hx::NodeType kT[] = {hx::NodeType::Repeater, hx::NodeType::Chat, hx::NodeType::Room, hx::NodeType::Sensor};
    for (int i = 0; i < 5; i++) {
        lv_obj_t *dot = plain(lc, 0, px(23 + i * 22), px(10), px(10));
        mark(dot, i < 4 ? NodeMap::color(kT[i]) : MUTED, false, i == 4);
        lv_obj_t *l = lv_label_create(lc);
        lv_obj_set_style_text_font(l, fSmall, 0);
        lv_obj_set_style_text_color(l, TEXT, 0);
        lv_obj_set_pos(l, px(18), px(23 + i * 22));
        lv_label_set_text(l, i < 4 ? typeWord(kT[i]) : "Hollow: not heard for a day");
    }
    lv_obj_t *bar = plain(pg, px(12), px(492), px(936), px(38));
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar, px(10), 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    button(bar, LV_SYMBOL_LEFT "  Back", TEXT, P, [this] { back(); });
    nmHint = lv_label_create(bar);
    lv_obj_set_style_text_font(nmHint, fSmall, 0);
    lv_obj_set_style_text_color(nmHint, MUTED, 0);
    lv_label_set_text(nmHint, "");
}

void Dashboard::openNodeMap(const std::string &key)
{
    if (!nMap)
        return;
    nodeMapPins();
    if (key.empty())
        nMap->select(""), nMap->fitAll();
    else
        nMap->show(key);
    nmKeys = keys; // the arrows move the map from the start
    show(P_NMAP);
    if (keys)
        focus(nMap->obj());
    renderNodeMap(true);
}

void Dashboard::nodeMapPins()
{
    const uint32_t now = (uint32_t)time(nullptr);
    const std::string self = insightsSelf();
    int32_t la, lo;
    Spot here;
    if (model.gpsFix(la, lo) || model.selfPosition(la, lo))
        here = Spot::of(la / 1e6, lo / 1e6);
    std::vector<NodeMap::Pin> v;
    std::set<std::string> had; // a name once, as the node pages have it
    hx::Contact c;
    for (size_t i = 0; i < std::min<size_t>(model.contactCount(), 10000); i++) {
        if (!model.contactAt(i, c) || !c.hasPos)
            continue;
        NodeMap::Pin p;
        p.key.assign(c.name, strnlen(c.name, sizeof(c.name)));
        p.at = Spot::of(c.lat / 1e6, c.lon / 1e6);
        if (!p.at.ok || p.key.empty() || p.key == self || !had.insert(p.key).second)
            continue;
        const auto it = nodes.find(p.key);
        p.type = c.type, p.last = std::max(c.lastHeard, it == nodes.end() ? 0u : it->second.last);
        p.fresh = p.last && (p.last >= now || now - p.last < 86400);
        v.push_back(std::move(p));
    }
    nMap->set(std::move(v), here);
    nmVer = model.contactsVersion(), nmAt = lv_tick_get();
}

void Dashboard::renderNodeMap(bool force)
{
    if (!nMap || !nmName || page != P_NMAP)
        return;
    const uint32_t since = lv_tick_get() - nmAt;
    if (since >= 10000 || (since >= 1000 && model.contactsVersion() != nmVer))
        nodeMapPins(), force = true;
    if (!force)
        return;
    const NodeMap::Pin *p = nMap->chosen();
    const size_t n = nMap->pins().size();
    see(nmOpen, p != nullptr);
    hx::Contact c;
    const bool mt = p && p->key.rfind("MT ", 0) == 0;
    see(nmChat, p && sendChat && contactFor(p->key, c) && (c.type == hx::NodeType::Chat || c.type == hx::NodeType::Room || mt));
    if (p) {
        const std::string where = reachWhere(nMap->here(), p->at);
        char at[48];
        snprintf(at, sizeof(at), "%.5f, %.5f", p->at.lat, p->at.lon);
        set(nmName, ins::screenName(mt ? p->key.substr(3) : p->key, 32));
        set(nmSub, std::string(mt ? "Meshtastic " : "MeshCore ") + typeWord(p->type) + "\n" + (where.empty() ? "This radio's position isn't known" : where + " of you") + "\n" +
                       ago((uint32_t)time(nullptr), p->last) + "\n" + at);
    } else {
        set(nmName, std::to_string(n) + (n == 1 ? " node" : " nodes") + " with a position");
        set(nmSub, n ? "Click one to see who it is. Nodes that don't share a position aren't here." : "A node shows here once it shares its position in an advert.");
    }
    set(nmHint, nmKeys && keys ? "Arrows move the map   PgUp and PgDn zoom   Tab the next node   Esc lets go"
                               : keys ? "OK on the map: the arrows move it" : "Drag to move   wheel to zoom   click a node");
    if (keys && focused && !lv_obj_is_visible(focused)) // what was highlighted is gone: never keys on nothing
        focus(nMap->obj());
}

void Dashboard::nodeMapTick()
{
    if (page != P_NMAP || !nMap)
        return;
    nMap->tick();
    renderNodeMap(false);
}

bool Dashboard::nodeMapKey(Key k)
{
    if (!nMap || !nmKeys || focused != nMap->obj()) {
        if (nmKeys)
            nmKeys = false, renderNodeMap(true);
        return false;
    }
    const int s = px(40);
    switch (k) {
    case K_LEFT: nMap->pan(-s, 0); return true;
    case K_RIGHT: nMap->pan(s, 0); return true;
    case K_UP: nMap->pan(0, -s); return true;
    case K_DOWN: nMap->pan(0, s); return true;
    case K_PGUP: nMap->zoom(1); return true;
    case K_PGDN: nMap->zoom(-1); return true;
    case K_TAB:
        nMap->select(nMap->next(1));
        if (const NodeMap::Pin *p = nMap->chosen())
            nMap->centre(p->at.lat, p->at.lon);
        renderNodeMap(true);
        return true;
    case K_BACK:
        nmKeys = false;
        renderNodeMap(true);
        return true;
    default: return false;
    }
}

void Dashboard::nodeMapWheel(int clicks)
{
    if (!nMap || !nMap->obj())
        return;
    lv_area_t a;
    lv_obj_get_coords(nMap->obj(), &a);
    if (ptX >= a.x1 && ptX <= a.x2 && ptY >= a.y1 && ptY <= a.y2)
        nMap->zoom(clicks > 0 ? 1 : -1, ptX - a.x1, ptY - a.y1);
}
} // namespace hz
