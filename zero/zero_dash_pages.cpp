// Hoptics Zero: the TV dashboard's pages (Deck, Nodes, Node, Messages; Insights is in zero_dash_insights.cpp) and its controls: a mouse pointer, and keys that move a
// highlight to the nearest control in the direction pressed. Everything clickable is reachable with the keys alone.
// MIT licence, see LICENSE.
#include "zero_dash.h"
#include "zero_theme.h"
#include "zero_model.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

LV_FONT_DECLARE(hx_emoji_16)
LV_FONT_DECLARE(hx_emoji_18)
LV_FONT_DECLARE(hx_emoji_24)

namespace hz
{

namespace
{
const lv_color_t &CARD = pal.card, &CARD2 = pal.card2, &LINE = pal.line, &TEXT = pal.text, &MUTED = pal.muted,
                 &CYAN = pal.cyan, &GREEN = pal.green, &AMBER = pal.amber, &RED = pal.red, &VIOLET = pal.violet;

// shared styles (one copy for every control): the key highlight, the pointer's hover and a press
lv_style_t stFocus, stHover, stPress, stOn, stOff;
int ringOut = 4; // how far the focus ring reaches outside a control
} // namespace

void initDashStyles(int ring)
{
    static bool made = false;
    for (lv_style_t *s : {&stFocus, &stHover, &stPress, &stOn, &stOff}) // again when the theme changes
        made ? lv_style_reset(s) : lv_style_init(s);
    made = true;
    ringOut = 2 * ring + 1;
    lv_style_set_outline_width(&stFocus, ring);
    lv_style_set_outline_color(&stFocus, CYAN);
    lv_style_set_outline_opa(&stFocus, LV_OPA_COVER);
    lv_style_set_outline_pad(&stFocus, ring);
    lv_style_set_bg_color(&stHover, pal.hover);
    lv_style_set_bg_opa(&stHover, LV_OPA_90);
    lv_style_set_border_color(&stHover, lv_color_mix(CYAN, LINE, 150));
    lv_style_set_bg_color(&stPress, pal.press);
    lv_style_set_bg_opa(&stPress, LV_OPA_COVER);
    // a chosen tab, filter or sort
    lv_style_set_bg_color(&stOn, pal.press);
    lv_style_set_bg_opa(&stOn, LV_OPA_COVER);
    lv_style_set_border_color(&stOn, CYAN);
    lv_style_set_text_color(&stOn, CYAN);
    // a button with nothing to do now
    lv_style_set_bg_opa(&stOff, paletteTheme() >= kThemePack ? LV_OPA_70 : LV_OPA_30);
    lv_style_set_text_opa(&stOff, LV_OPA_40);
}

void dashLines(lv_obj_t *l, int n)
{
    const int32_t ls = lv_obj_get_style_text_line_space(l, LV_PART_MAIN);
    lv_obj_set_height(l, n * lv_font_get_line_height(lv_obj_get_style_text_font(l, LV_PART_MAIN)) + (n - 1) * ls +
                             lv_obj_get_style_pad_top(l, LV_PART_MAIN) + lv_obj_get_style_pad_bottom(l, LV_PART_MAIN));
}

namespace
{
lv_obj_t *mkLabel(lv_obj_t *parent, const lv_font_t *f, lv_color_t c, const char *t)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, t);
    return l;
}

// the Hoptics mark, drawn into its object: the MC web page's hxmark (32 x 32: a ring of radius 14 and a zig-zag
// through four dots, the ring and line shading from cyan at the top left to violet at the bottom right), scaled to
// the object's size
void drawLogo(lv_event_t *e)
{
    lv_obj_t *o = (lv_obj_t *)lv_event_get_current_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    if (!o || !layer)
        return;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int32_t s = std::min(lv_area_get_width(&a), lv_area_get_height(&a));
    if (s < 8)
        return;
    const lv_color_t c0 = lv_color_hex(0x3FD6E0), c1 = lv_color_hex(0xA78BFA);
    auto X = [&](float v) { return a.x1 + (int32_t)(v * (float)s / 32.0f + 0.5f); };
    auto Y = [&](float v) { return a.y1 + (int32_t)(v * (float)s / 32.0f + 0.5f); };
    // the gradient along the diagonal: 0 at the top left, 1 at the bottom right (in the 32-unit design)
    auto shade = [&](float x, float y) {
        const float t = std::max(0.0f, std::min(1.0f, (x + y) / 64.0f));
        return lv_color_mix(c1, c0, (uint8_t)(t * 255.0f + 0.5f));
    };
    auto width = [&](float v) { return std::max<int32_t>(1, (int32_t)(v * (float)s / 32.0f + 0.5f)); };
    // the ring, in short arcs, each its own shade (LVGL angles run clockwise from 3 o'clock)
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.width = width(2.0f);
    arc.center.x = X(16), arc.center.y = Y(16);
    arc.radius = (uint16_t)((int32_t)(15.0f * (float)s / 32.0f + 0.5f)); // the stroke's outer edge (r 14 + half of 2)
    for (int k = 0; k < 24; k++) {
        const float mid = (k * 15 + 7.5f) * 3.14159265f / 180.0f;
        arc.color = shade(16 + 14 * std::cos(mid), 16 + 14 * std::sin(mid));
        arc.start_angle = k * 15;
        arc.end_angle = k * 15 + 16; // a degree of overlap: no seams
        lv_draw_arc(layer, &arc);
    }
    // the zig-zag, rounded, each leg shaded at its middle
    const float pt[4][2] = {{8, 20}, {13, 12}, {18, 18}, {24, 9}};
    lv_draw_line_dsc_t ln;
    lv_draw_line_dsc_init(&ln);
    ln.width = width(2.2f);
    ln.round_start = ln.round_end = 1;
    for (int k = 0; k < 3; k++) {
        ln.color = shade((pt[k][0] + pt[k + 1][0]) / 2, (pt[k][1] + pt[k + 1][1]) / 2);
        ln.p1.x = X(pt[k][0]), ln.p1.y = Y(pt[k][1]);
        ln.p2.x = X(pt[k + 1][0]), ln.p2.y = Y(pt[k + 1][1]);
        lv_draw_line(layer, &ln);
    }
    // the four dots: cyan, green, blue, violet
    const uint32_t dotC[4] = {0x3FD6E0, 0x46E08A, 0x5B9DFF, 0xA78BFA};
    lv_draw_arc_dsc_t dot;
    lv_draw_arc_dsc_init(&dot);
    dot.start_angle = 0, dot.end_angle = 360;
    dot.radius = (uint16_t)width(2.0f);
    dot.width = dot.radius; // filled
    for (int k = 0; k < 4; k++) {
        dot.color = lv_color_hex(dotC[k]);
        dot.center.x = X(pt[k][0]), dot.center.y = Y(pt[k][1]);
        lv_draw_arc(layer, &dot);
    }
}

void setTxt(lv_obj_t *l, const char *t)
{
    if (!l)
        return;
    // what the label's font can't draw becomes a plain look-alike or is left out: never a hollow box
    const std::string v = ins::tvText(t, lv_obj_get_style_text_font(l, LV_PART_MAIN));
    if (strcmp(lv_label_get_text(l), v.c_str()) != 0)
        lv_label_set_text(l, v.c_str());
}

void setOn(lv_obj_t *o, bool on)
{
    if (o && lv_obj_has_state(o, LV_STATE_CHECKED) != on) {
        if (on)
            lv_obj_add_state(o, LV_STATE_CHECKED);
        else
            lv_obj_remove_state(o, LV_STATE_CHECKED);
    }
}

std::string agoText(uint32_t now, uint32_t t)
{
    if (!t)
        return "-";
    if (t >= now || now - t < 60)
        return "now";
    const uint32_t d = now - t;
    char b[24];
    if (d < 3600)
        snprintf(b, sizeof(b), "%um ago", (unsigned)(d / 60));
    else if (d < 86400)
        snprintf(b, sizeof(b), "%uh ago", (unsigned)(d / 3600));
    else
        snprintf(b, sizeof(b), "%ud ago", (unsigned)(d / 86400));
    return b;
}

std::string clockText(uint32_t t)
{
    if (!t)
        return "-";
    tm g;
    const time_t tt = t;
    localtime_r(&tt, &g);
    char b[16];
    strftime(b, sizeof(b), "%H:%M", &g);
    return b;
}

std::string dateText(uint32_t t) // "Dec 23 14:05"
{
    if (!t)
        return "-";
    tm g;
    const time_t tt = t;
    localtime_r(&tt, &g);
    char d[16];
    strftime(d, sizeof(d), "%b %d ", &g);
    return d + clockText(t);
}

const char *typeWord(hx::NodeType t)
{
    switch (t) {
    case hx::NodeType::Chat: return "Client";
    case hx::NodeType::Repeater: return "Repeater";
    case hx::NodeType::Room: return "Room server";
    case hx::NodeType::Sensor: return "Sensor";
    default: return "-";
    }
}

double distanceKm(int32_t la1, int32_t lo1, int32_t la2, int32_t lo2) // degrees * 1e6, haversine
{
    const double r = M_PI / 180e6, p1 = la1 * r, p2 = la2 * r, dp = (la2 - la1) * r, dl = (lo2 - lo1) * r;
    const double a = sin(dp / 2) * sin(dp / 2) + cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
    return 6371.0 * 2 * atan2(sqrt(a), sqrt(1 - a));
}

// the same chat (as ConvKey's ==, which lives with the app: this file is also built without it, for tests)
bool sameChat(const hx::ConvKey &a, const hx::ConvKey &b)
{
    return a.dm == b.dm && (a.dm ? memcmp(a.key, b.key, 6) == 0 : a.channel == b.channel);
}

void keySig(std::string &s, const hx::ConvKey &k)
{
    char b[24];
    snprintf(b, sizeof(b), "%d.%u.%02x%02x%02x%02x%02x%02x|", k.dm, k.channel, k.key[0], k.key[1], k.key[2], k.key[3],
             k.key[4], k.key[5]);
    s += b;
}
} // namespace

// ---- names ----
std::string Dashboard::nodeKey(const std::string &from, int *hops)
{
    if (from.rfind("MT ", 0) != 0)
        return from;
    // Meshtastic labels carry the hop count after the name ("MT Name 2h"); none means it came direct (firmware
    // since 2.3 always says how far a packet came)
    std::string key = from;
    int h = 0;
    const size_t sp = key.rfind(' ');
    if (sp > 3 && sp + 2 < key.size() && sp + 4 >= key.size() && key.back() == 'h') {
        bool digits = true;
        for (size_t i = sp + 1; i + 1 < key.size(); i++)
            digits &= key[i] >= '0' && key[i] <= '9';
        if (digits) {
            h = atoi(key.c_str() + sp + 1);
            key.resize(sp);
        }
    }
    if (hops)
        *hops = h;
    return key;
}

Dashboard::Seen Dashboard::seen(const std::string &key, bool byHash) const
{
    Seen r;
    const auto &m = byHash ? hopRaw : nodes;
    auto it = m.find(key);
    if (it == m.end())
        return r;
    const uint32_t now = (uint32_t)time(nullptr);
    r.found = true;
    r.own24 = it->second.own24(now);
    r.relay24 = it->second.relay24(now);
    r.lastRssi = it->second.lastRssi;
    return r;
}

bool Dashboard::contactFor(const std::string &key, hx::Contact &c) const
{
    for (size_t k = 0; k < model.contactCount(); k++)
        if (model.contactAt(k, c) && key == c.name)
            return true;
    return false;
}

// ---- controls ----
void Dashboard::act(lv_obj_t *o, int pg, std::function<void()> f)
{
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICK_FOCUSABLE); // the highlight is the keys' (focus()): a click leaves none behind
    lv_obj_add_style(o, &stFocus, LV_STATE_FOCUSED);
    lv_obj_add_style(o, &stHover, LV_STATE_HOVERED);
    lv_obj_add_style(o, &stPress, LV_STATE_PRESSED);
    if (f) {
        actions.emplace_back(new std::function<void()>([this, f = std::move(f)] {
            lv_display_t *d = lv_display_get_default(); // the TV during a click (begin()): what it opens may be on the Zero
            if (homeDisp)
                lv_display_set_default(homeDisp);
            f();
            lv_display_set_default(d);
        }));
        lv_obj_add_event_cb(
            o,
            [](lv_event_t *e) {
                auto *fn = (std::function<void()> *)lv_event_get_user_data(e);
                (*fn)();
            },
            LV_EVENT_CLICKED, actions.back().get());
    }
    focusable[pg < 0 ? P_COUNT : pg].push_back(o);
}

lv_obj_t *Dashboard::button(lv_obj_t *parent, const char *text, lv_color_t c, int pg, std::function<void()> f)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(b, CARD2, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, LINE, 0);
    lv_obj_set_style_radius(b, px(std::min(6, pal.radius)), 0);
    lv_obj_set_style_pad_hor(b, px(9), 0);
    lv_obj_set_style_pad_ver(b, px(4), 0);
    lv_obj_set_style_text_color(b, c, 0);
    lv_obj_add_style(b, &stOn, LV_STATE_CHECKED);
    lv_obj_add_style(b, &stOff, LV_STATE_DISABLED);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    if (!lv_obj_has_flag(parent, LV_OBJ_FLAG_OVERFLOW_VISIBLE)) {
        // a row of buttons: room for the focus ring around them (a parent clips to its own area otherwise)
        lv_obj_add_flag(parent, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        lv_obj_add_event_cb(
            parent, [](lv_event_t *e) { lv_event_set_ext_draw_size(e, ringOut); }, LV_EVENT_REFR_EXT_DRAW_SIZE, nullptr);
        lv_obj_refresh_ext_draw_size(parent);
    }
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, fSmall, 0);
    lv_label_set_text(l, text);
    act(b, pg, std::move(f));
    return b;
}

void Dashboard::focus(lv_obj_t *o)
{
    if (focused && focused != o)
        ring(focused, false);
    focused = o;
    if (o && keys)
        ring(o, true);
    msgHint();
}

void Dashboard::frameRing(lv_obj_t *frame) { lv_obj_add_style(frame, &stFocus, LV_STATE_FOCUSED); }

void Dashboard::ring(lv_obj_t *o, bool on)
{
    const bool map = (tMap && o == tMap->obj()) || (rMap && o == rMap->obj()) || (nMap && o == nMap->obj());
    lv_obj_set_state(map ? lv_obj_get_parent(o) : o, LV_STATE_FOCUSED, on);
}

lv_obj_t *Dashboard::under(int x, int y) const
{
    lv_point_t p = {x, y};
    const auto v = candidates();
    for (lv_obj_t *o = scr ? lv_indev_search_obj(scr, &p) : nullptr; o; o = lv_obj_get_parent(o)) // what is in front, or what it is part of
        if (std::find(v.begin(), v.end(), o) != v.end())
            return o;
    return nullptr;
}

std::vector<lv_obj_t *> Dashboard::candidates() const
{
    std::vector<lv_obj_t *> v;
    if (page == P_TEAM && tPickWhat != TP_NONE && tPick && lv_obj_is_visible(tPick)) { // a menu is open: the highlight stays in it
        if (tPickWhat == TP_PLACE && tMap && tMap->obj())
            v.push_back(tMap->obj());
        for (lv_obj_t *o : tPickB)
            if (lv_obj_is_visible(o))
                v.push_back(o);
        return v;
    }
    for (int g : {(int)P_COUNT, page})
        for (lv_obj_t *o : focusable[g])
            if (lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE) && !lv_obj_has_state(o, LV_STATE_DISABLED) && lv_obj_is_visible(o))
                v.push_back(o);
    return v;
}

int Dashboard::towards(const std::vector<lv_area_t> &v, const lv_area_t &f, int dx, int dy)
{
    const int fx = (f.x1 + f.x2) / 2, fy = (f.y1 + f.y2) / 2;
    int best = -1;
    long bestScore = LONG_MAX;
    for (size_t i = 0; i < v.size(); i++) {
        const lv_area_t &a = v[i];
        const int cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
        const bool overlap = dx ? a.y1 <= f.y2 && a.y2 >= f.y1 : a.x1 <= f.x2 && a.x2 >= f.x1;
        const long along = dx ? (long)(cx - fx) * dx : (long)(cy - fy) * dy, side = overlap ? 0 : std::labs((long)(dx ? cy - fy : cx - fx));
        if (along > 0 && along + 2 * side < bestScore)
            bestScore = along + 2 * side, best = (int)i;
    }
    return best;
}

// the nearest control in the direction pressed: along that way counts once, off to the side twice (overlapping
// columns or rows count as straight ahead), so rows of a list and tiles in a grid move the way the eye expects
void Dashboard::moveFocus(int dx, int dy)
{
    auto v = candidates();
    if (v.empty())
        return;
    if (!focused || std::find(v.begin(), v.end(), focused) == v.end()) { // nothing yet: the page's first control
        for (lv_obj_t *o : v)
            if (std::find(focusable[P_COUNT].begin(), focusable[P_COUNT].end(), o) == focusable[P_COUNT].end())
                return focus(o);
        return focus(v[0]);
    }
    lv_area_t f;
    lv_obj_get_coords(focused, &f);
    // what the highlight sits on (a map behind its buttons, a card round its box) isn't "next to" it: its middle can be
    // anywhere. It is only gone to when nothing else is that way
    const auto behind = [&](lv_obj_t *o) {
        lv_area_t a;
        lv_obj_get_coords(o, &a);
        return o != focused && a.x1 <= f.x1 && a.x2 >= f.x2 && a.y1 <= f.y1 && a.y2 >= f.y2;
    };
    const auto mid = std::stable_partition(v.begin(), v.end(), [&](lv_obj_t *o) { return !behind(o); });
    const size_t front = (size_t)(mid - v.begin());
    std::vector<lv_area_t> at(v.size());
    for (size_t i = 0; i < v.size(); i++)
        lv_obj_get_coords(v[i], &at[i]);
    int best = towards({at.begin(), at.begin() + (long)front}, f, dx, dy); // (never the one it is on: that is no way along)
    if (best < 0 && (best = towards({at.begin() + (long)front, at.end()}, f, dx, dy)) >= 0)
        best += (int)front;
    if (best >= 0)
        focus(v[(size_t)best]);
}

void Dashboard::stepFocus(int dir) // TAB: reading order, top to bottom, left to right
{
    auto v = candidates();
    if (v.empty())
        return;
    std::stable_sort(v.begin(), v.end(), [](lv_obj_t *a, lv_obj_t *b) {
        lv_area_t x, y;
        lv_obj_get_coords(a, &x);
        lv_obj_get_coords(b, &y);
        return x.y1 / 8 != y.y1 / 8 ? x.y1 < y.y1 : x.x1 < y.x1;
    });
    auto it = std::find(v.begin(), v.end(), focused);
    long i = it == v.end() ? (dir > 0 ? -1 : 0) : (long)(it - v.begin());
    i = (i + dir + (long)v.size()) % (long)v.size();
    focus(v[(size_t)i]);
}

void Dashboard::setKeys(bool on)
{
    if (on == keys)
        return;
    if (!on)
        insLeave(); // out of a chart the arrows were in
    keys = on;
    setOn(keysChip, on);
    if (on) {
        if (!focused)
            moveFocus(0, 1);
        else
            focus(focused);
    } else if (focused) {
        ring(focused, false);
    }
    msgHint();
    if (keysChanged)
        keysChanged(on);
}

int Dashboard::listEdge(Key k, const lv_obj_t *top, const lv_obj_t *bottom, int first, int rows, int total) const
{
    return !focused ? 0 : k == K_UP && focused == top && first > 0 ? -1 : k == K_DOWN && focused == bottom && first + rows < total ? 1 : 0;
}

void Dashboard::key(Key k)
{
    if (!scr || (page == P_TEAM && teamKey(k)) || (page == P_REACH && reachKey(k)) || (page == P_NMAP && nodeMapKey(k)) || (page == P_INSIGHTS && insKey(k)))
        return;
    const bool onChart = focused && (focused == ui.mcRate || focused == ui.mtRate || focused == ndChart);
    const int which = focused == ui.mcRate ? 0 : focused == ui.mtRate ? 1 : 2;
    switch (k) {
    case K_LEFT:
    case K_RIGHT:
        if (onChart)
            return chartPick(which, k == K_LEFT ? -1 : 1);
        if (focused && focused == mInput && page == P_MSGS && lv_textarea_get_text(mInput)[0]) { // along the text
            const uint32_t was = lv_textarea_get_cursor_pos(mInput);
            k == K_LEFT ? lv_textarea_cursor_left(mInput) : lv_textarea_cursor_right(mInput);
            if (lv_textarea_get_cursor_pos(mInput) != was || k == K_LEFT)
                return;
        }
        return moveFocus(k == K_LEFT ? -1 : 1, 0);
    case K_UP:
    case K_DOWN:
        if (page == P_NODES) {
            if (const int d = listEdge(k, nRows[0].row, nRows[kRows - 1].row, nFirst, kRows, nTotal)) {
                nFirst += d;
                return nodeRows((uint32_t)time(nullptr));
            }
        } else if (page == P_PKTS) {
            if (const int d = listEdge(k, pkRow[0], pkRow[kPkRows - 1], (int)pkFirst, kPkRows, (int)pkList.size())) {
                pkFirst = d < 0 ? pkFirst - 1 : pkFirst + 1;
                return pkRows();
            }
        } else if (page == P_TEAM) {
            const int n = app && app->team() ? app->team()->runnerCount() : 0;
            if (const int d = listEdge(k, tRows[0].row, tRows[kTeamRows - 1].row, tFirst, kTeamRows, n)) {
                tFirst += d;
                return renderTeam(true);
            }
            if (const int d = listEdge(k, tLogRow[0], tLogRow[kTeamLog - 1], tLog0, kTeamLog, app && app->team() ? app->team()->logCount() : 0)) {
                tLog0 += d;
                return renderTeam(true);
            }
        } else if (page == P_MSGS) {
            if (const int d = listEdge(k, mRow[0], mRow[kChatRows - 1], mFirst, kChatRows, (int)mChats.size()))
                return chatScroll(d);
            if (k == K_UP && focused && (focused == mInput || focused == mSend)) // out of the box: the conversation above it
                return focus(mBox);
            if (focused && focused == mBox) { // the conversation: older above, newer below, and on past its ends
                const int was = mBack;
                msgScroll(k == K_UP ? 1 : -1);
                if (mBack != was)
                    return;
            }
        }
        return moveFocus(0, k == K_UP ? -1 : 1);
    case K_OK:
        if (focused && !lv_obj_has_state(focused, LV_STATE_DISABLED))
            lv_obj_send_event(focused, LV_EVENT_CLICKED, nullptr);
        return;
    case K_BACK:
        if (onChart && which < 2 && ratePick[which] >= 0) { // ESC first lets go of a picked point
            ratePick[which] = -1;
            return chartNote(which);
        }
        if (onChart && which == 2 && ndPick >= 0) {
            ndPick = -1, nodeSig = 0;
            return renderNode((uint32_t)time(nullptr));
        }
        if (page == P_MSGS && focused && focused == mInput) // out of the box first; what was written stays in it
            return focus(mBox);
        return back();
    case K_TAB: return stepFocus(1);
    case K_PGUP:
    case K_PGDN:
        if (page == P_NODES) {
            nFirst = std::max(0, std::min(std::max(0, nTotal - kRows), nFirst + (k == K_PGDN ? kRows : -kRows)));
            nodeRows((uint32_t)time(nullptr));
        } else if (page == P_PKTS) {
            pkFirst = k == K_PGDN ? pkFirst + kPkRows : pkFirst > (size_t)kPkRows ? pkFirst - kPkRows : 0;
            pkRows(); // (it keeps the first row in range)
        } else if (page == P_MSGS) {
            if (focused && (focused == mBox || focused == mInput || focused == mSend))
                msgScroll(k == K_PGUP ? 6 : -6);
            else
                chatScroll(k == K_PGDN ? kChatRows : -kChatRows);
        } else if (page == P_TEAM) { // (renderTeam keeps them in range)
            if (focused && std::find(tLogRow.begin(), tLogRow.end(), focused) != tLogRow.end())
                tLog0 = std::max(0, tLog0 + (k == K_PGDN ? kTeamLog : -kTeamLog));
            else
                tFirst = std::max(0, tFirst + (k == K_PGDN ? kTeamRows : -kTeamRows));
            renderTeam(true);
        }
        return;
    case K_PAGE1: return show(P_DECK);
    case K_PAGE2: return show(P_NODES);
    case K_DEL:
    case K_HOME:
    case K_END:
        if (page == P_MSGS && focused && focused == mInput) {
            if (k == K_DEL)
                lv_textarea_delete_char_forward(mInput), msgHint();
            else
                lv_textarea_set_cursor_pos(mInput, k == K_HOME ? 0 : LV_TEXTAREA_CURSOR_LAST);
        }
        return;
    }
}

bool Dashboard::typing() const
{
    return keys && ((page == P_MSGS && mHave && mInput && sendChat) || (page == P_TEAM && tPickWhat == TP_PLACE));
}

bool Dashboard::type(char c)
{
    if (!typing() || ((uint8_t)c < 0x20 && c != '\b') || (uint8_t)c >= 0x7F)
        return false;
    if (page == P_TEAM) { // a name for the marker being placed; a space can't start one, so it is still OK
        if ((c == '\b' || c == ' ') && tLabel.empty())
            return false;
        if (c == '\b')
            tLabel.pop_back();
        else if (tLabel.size() < sizeof(hx::Chasqui::Mark::label) - 1)
            tLabel += c;
        teamPickTitle();
        return true;
    }
    if (focused != mInput) { // a letter starts a message from anywhere on the page; space and backspace keep their other use
        if (c == '\b' || c == ' ')
            return false;
        focus(mInput);
    }
    msgDraft();
    mSaid.clear();
    if (c == '\b')
        lv_textarea_delete_char(mInput);
    else
        lv_textarea_add_char(mInput, (uint32_t)c);
    msgHint();
    return true;
}

// ---- the pointer ----
void Dashboard::readPointer(lv_indev_t *in, lv_indev_data_t *d)
{
    Dashboard *self = (Dashboard *)lv_indev_get_user_data(in);
    if (self->ptRelease && self->ptSeen) // released before LVGL saw the press: it saw it on the last read
        self->ptDown = self->ptRelease = false;
    d->point.x = self->ptX;
    d->point.y = self->ptY;
    d->state = self->ptDown ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    self->ptSeen = self->ptDown;
}

void Dashboard::mouseMove(int dx, int dy)
{
    if (!cursor)
        return;
    if (dx < -2000 || dx > 2000 || dy < -2000 || dy > 2000)
        return;
    // smooth acceleration on the move's speed (one report): slow moves are 1:1 and precise, a flick crosses the
    // screen. Fractions carry over, so slow moves on a smaller TV still move, and nothing jumps
    const float sp = std::sqrt((float)(dx * dx + dy * dy));
    const float gain = std::min(3.f, 1.f + std::max(0.f, sp - 4.f) * 0.08f);
    ptFx += dx * gain * W / 1920.f;
    ptFy += dy * gain * H / 1080.f;
    const int mx = (int)ptFx, my = (int)ptFy;
    ptFx -= (float)mx, ptFy -= (float)my;
    ptX = std::max(0, std::min(W - 1, ptX + mx));
    ptY = std::max(0, std::min(H - 1, ptY + my));
    ptMovedAt = lv_tick_get() | 1;
    if (lv_obj_has_flag(cursor, LV_OBJ_FLAG_HIDDEN))
        lv_obj_remove_flag(cursor, LV_OBJ_FLAG_HIDDEN);
}

void Dashboard::pointTo(int x, int y)
{
    ptX = std::max(0, std::min(W - 1, x));
    ptY = std::max(0, std::min(H - 1, y));
    ptMovedAt = lv_tick_get() | 1;
    if (cursor)
        lv_obj_remove_flag(cursor, LV_OBJ_FLAG_HIDDEN);
}

void Dashboard::mouseButton(bool down)
{
    if (down)
        ptDown = true, ptSeen = false, ptRelease = false;
    else if (ptSeen)
        ptDown = false;
    else
        ptRelease = true;
    if (cursor) {
        ptMovedAt = lv_tick_get() | 1;
        lv_obj_remove_flag(cursor, LV_OBJ_FLAG_HIDDEN);
    }
    if (down && ptr) // a click moves the key highlight there too, so the keys carry on from what was clicked
        if (lv_obj_t *o = under(ptX, ptY))
            focus(o);
}

void Dashboard::mouseCancel()
{
    if (ptr && ptDown)
        lv_indev_reset(ptr, nullptr); // what was pressed isn't clicked
    ptDown = ptRelease = ptSeen = false;
}

void Dashboard::mouseWheel(int clicks)
{
    if (page == P_PKTS && clicks) {
        const long next = (long)pkFirst - (long)clicks * 3;
        pkFirst = next < 0 ? 0 : (size_t)next;
        pkRows();
        return;
    }
    if (page == P_TEAM && clicks && tMap && tMap->obj()) { // over the map: zoom there; over the list: scroll it
        lv_area_t a;
        lv_obj_get_coords(tMap->obj(), &a);
        if (ptX >= a.x1 && ptX <= a.x2 && ptY >= a.y1 && ptY <= a.y2)
            return tMap->zoom(clicks > 0 ? 1 : -1, ptX - a.x1, ptY - a.y1);
        int &first = tLogRow[0] && lv_obj_get_parent(tLogRow[0]) && (lv_obj_get_coords(lv_obj_get_parent(tLogRow[0]), &a), ptY >= a.y1) ? tLog0 : tFirst;
        first = std::max(0, first - clicks);
        return renderTeam(true);
    }
    if (page == P_REACH && clicks)
        return reachWheel(clicks);
    if (page == P_NMAP && clicks)
        return nodeMapWheel(clicks);
    if (page == P_MSGS && clicks && mBox) { // over the conversation: its lines; over the chats: them
        lv_area_t a;
        lv_obj_get_coords(mBox, &a);
        return ptX >= a.x1 ? msgScroll(clicks * 2) : chatScroll(-clicks * 2);
    }
    if (page != P_NODES || !clicks)
        return;
    nFirst = std::max(0, std::min(std::max(0, nTotal - kRows), nFirst - clicks * 3));
    nodeRows((uint32_t)time(nullptr));
}

// ---- pages ----
void Dashboard::show(int p, bool remember)
{
    if (p < 0 || p >= P_COUNT)
        return;
    if (remember && p != page)
        history.push_back(page);
    if (history.size() > 16)
        history.erase(history.begin());
    if (p != page) { // a picked point belongs to the page it was picked on
        ratePick[0] = ratePick[1] = -1, ndPick = -1;
        chartNote(0), chartNote(1);
    }
    page = p;
    insLeave();
    for (int i = 0; i < P_COUNT; i++)
        if (pageObj[i]) {
            if (i == p)
                lv_obj_remove_flag(pageObj[i], LV_OBJ_FLAG_HIDDEN);
            else
                lv_obj_add_flag(pageObj[i], LV_OBJ_FLAG_HIDDEN);
        }
    setOn(tabs[0], p == P_DECK);
    setOn(tabs[1], p == P_NODES || p == P_NODE || p == P_NMAP);
    setOn(tabs[2], p == P_MSGS);
    setOn(tabs[3], p == P_INSIGHTS || p == P_PKTS);
    setOn(tabs[4], p == P_TEAM);
    setOn(tabs[5], p == P_REACH);
    // the highlight: the page's first control (the Node page: its first action), or none
    if (focused && std::find(focusable[P_COUNT].begin(), focusable[P_COUNT].end(), focused) == focusable[P_COUNT].end())
        focus(nullptr);
    if (keys) {
        const auto v = candidates();
        lv_obj_t *first = nullptr;
        for (lv_obj_t *o : v)
            if (std::find(focusable[P_COUNT].begin(), focusable[P_COUNT].end(), o) == focusable[P_COUNT].end()) {
                first = o;
                break;
            }
        if (first)
            focus(first);
    }
    const uint32_t now = (uint32_t)time(nullptr);
    if (p == P_DECK) {
        fillDeck(now);
    } else if (p == P_NODES) {
        nodesShownVer = ~0u;
        renderNodes(now);
    } else if (p == P_NODE) {
        nodeSig = 0;
        renderNode(now);
    } else if (p == P_MSGS) {
        renderMsgs(true);
    } else if (p == P_INSIGHTS) {
        renderInsights(true);
    } else if (p == P_PKTS) {
        renderPackets();
    } else if (p == P_TEAM) {
        renderTeam(true);
    } else if (p == P_REACH) {
        renderReach(true);
    } else if (p == P_NMAP) {
        renderNodeMap(true);
    }
    // the Nodes page starts on its first node, not on the advert buttons
    if (keys && p == P_NODES && nTotal > nFirst && nRows[0].row)
        focus(nRows[0].row);
}

void Dashboard::back()
{
    if (!history.empty()) {
        const int p = history.back();
        history.pop_back();
        return show(p, false);
    }
    if (page != P_DECK)
        return show(P_DECK, false);
    setKeys(false); // ESC on the Deck: the keys go back to the Zero
}

void Dashboard::openNodePage(const std::string &key)
{
    if (key.empty())
        return;
    nodeShown = key, ndPick = -1;
    setTxt(ndNote, ""); // what an action on the node before said
    show(P_NODE);
}

void Dashboard::buildHeader()
{
    lv_obj_t *hdr = lv_obj_create(scr);
    lv_obj_remove_style_all(hdr);
    lv_obj_set_size(hdr, W, px(40));
    lv_obj_set_style_bg_color(hdr, pal.bar, 0);
    lv_obj_set_style_bg_opa(hdr, LV_OPA_70, 0);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(hdr, 1, 0);
    lv_obj_set_style_border_color(hdr, lv_color_mix(CYAN, LINE, 90), 0);
    lv_obj_remove_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);
    // one row: the name, the pages, who has the keys, the Zero's health (it takes what's left and ends in "..."),
    // then the node's name, battery and clock on the right
    lv_obj_t *row = lv_obj_create(hdr);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, W, px(40));
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(row, px(14), 0);
    lv_obj_set_style_pad_right(row, px(14), 0);
    lv_obj_set_style_pad_column(row, px(8), 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    // the Hoptics mark (as on the MC web page and the Zero's app icon), drawn at the header's size so it stays sharp
    // at any TV resolution
    lv_obj_t *logo = lv_obj_create(row);
    lv_obj_remove_style_all(logo);
    lv_obj_set_size(logo, px(26), px(26));
    lv_obj_remove_flag(logo, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(logo, drawLogo, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_t *t = mkLabel(row, fHead, CYAN, "HOPTICS ZERO");
    lv_obj_set_style_pad_right(t, px(6), 0);
    tabs[0] = button(row, "Deck", TEXT, -1, [this] { show(P_DECK); });
    tabs[1] = button(row, "Nodes", TEXT, -1, [this] { show(P_NODES); });
    tabs[2] = button(row, LV_SYMBOL_ENVELOPE "  Messages", TEXT, -1, [this] { openMessages(); });
    tabs[3] = button(row, "Insights", TEXT, -1, [this] { show(P_INSIGHTS); });
    tabs[4] = button(row, "Team", TEXT, -1, [this] { show(P_TEAM); });
    tabs[5] = button(row, "Reach", TEXT, -1, [this] { show(P_REACH); });
    keysChip = button(row, LV_SYMBOL_KEYBOARD "  ctrl+T", MUTED, -1, [this] { setKeys(!keys); }); // lit while the TV has the keys
    setOn(keysChip, keys);
    hdrLinks = mkLabel(row, fSmall, MUTED, "");
    lv_obj_set_flex_grow(hdrLinks, 1);
    lv_obj_set_style_min_width(hdrLinks, 0, 0);
    lv_label_set_long_mode(hdrLinks, LV_LABEL_LONG_DOT);
    // at most two lines, as many as the header holds: a narrow space wraps the line, and without a height the label
    // grew past the header and was cut at both ends; now the end of the second line is "..." instead
    const int32_t lh = lv_font_get_line_height(fSmall);
    lv_obj_set_height(hdrLinks, std::max<int32_t>(lh, std::min<int32_t>(2 * lh, px(40) - 2)));
    lv_obj_set_style_text_line_space(hdrLinks, 0, 0);
    hdrName = mkLabel(row, fBody, TEXT, "");
    lv_label_set_long_mode(hdrName, LV_LABEL_LONG_DOT);
    dashLines(hdrName);
    hdrRight = mkLabel(row, fBody, TEXT, "");
}

// the Deck: what can be opened from it. Tiles about nodes open Nodes, rows open their node, the rate charts pick a
// point (clicked, or with the arrows) and switch between the last hour and 24 hours, bars and lines
void Dashboard::deckControls()
{
    const int pg = P_DECK;
    auto card = [](Tile &t) { return t.val ? lv_obj_get_parent(t.val) : nullptr; };
    if (lv_obj_t *c = card(ui.mcNodes))
        act(c, pg, [this] { nFilter = ui.split ? 1 : 0, nSort = 0, nFirst = 0, show(P_NODES); });
    if (lv_obj_t *c = card(ui.mcPackets))
        act(c, pg, [this] { nFilter = ui.split ? 1 : 0, nSort = 1, nFirst = 0, show(P_NODES); });
    if (lv_obj_t *c = card(ui.mcSignal)) // the radio that sent what was heard last: a flood's last repeater, or the sender
        act(c, pg, [this] {
            if (recent[MC].empty())
                return;
            const Row &r = recent[MC].front();
            const std::string rep = r.hop.empty() ? std::string() : repeaterName(r.hop);
            if (!rep.empty())
                openNodePage(rep);
            else if (r.hop.empty() && !r.from.empty())
                openNodePage(nodeKey(r.from));
        });
    if (lv_obj_t *c = card(ui.mcContacts))
        act(c, pg, [this] { nFilter = ui.split ? 1 : 0, nSort = 3, nFirst = 0, show(P_NODES); });
    // the notice tabs: unread messages open Messages on the newest unread chat, new nodes open Nodes showing only those
    for (int pr = MC; pr <= MT; pr++) {
        if (ui.mail[pr])
            act(ui.mail[pr], pg, [this, pr] { openMessages(pr); });
        if (ui.fresh[pr])
            act(ui.fresh[pr], pg, [this] { nFilter = 3, nSort = 0, nFirst = 0, show(P_NODES); });
    }
    if (lv_obj_t *c = card(ui.mtNodes))
        act(c, pg, [this] { nFilter = 2, nSort = 0, nFirst = 0, show(P_NODES); });
    if (lv_obj_t *c = card(ui.mtPackets))
        act(c, pg, [this] { nFilter = 2, nSort = 1, nFirst = 0, show(P_NODES); });
    for (Rows *r : {&ui.mcMost, &ui.mcHops, &ui.mcLive, &ui.mtMost, &ui.mtLive})
        for (size_t i = 0; i < r->r.size(); i++) {
            act(r->r[i], pg, [this, r, i] {
                if (i < r->to.size())
                    openNodePage(r->to[i]);
            });
            lv_obj_remove_flag(r->r[i], LV_OBJ_FLAG_CLICKABLE); // until a row has a node to open (fillList)
        }
    // the rate charts
    lv_obj_t *charts[2] = {ui.mcRate, ui.mtRate};
    for (int w = 0; w < 2; w++) {
        lv_obj_t *ch = charts[w];
        if (!ch)
            continue;
        lv_obj_t *c = lv_obj_get_parent(ch);
        ui.rateTitle[w] = lv_obj_get_child(c, 1); // card(): the stripe, then the title
        act(ch, pg, nullptr);
        lv_obj_add_event_cb(
            ch,
            [](lv_event_t *e) {
                Dashboard *d = (Dashboard *)lv_event_get_user_data(e);
                lv_obj_t *o = (lv_obj_t *)lv_event_get_target(e);
                const int w = o == d->ui.mcRate ? 0 : 1;
                const uint32_t id = lv_chart_get_pressed_point(o);
                if (id != LV_CHART_POINT_NONE) {
                    d->ratePick[w] = (int)id;
                    d->chartNote(w);
                }
            },
            LV_EVENT_VALUE_CHANGED, this);
        // a marker on the picked point
        lv_obj_t *m = lv_obj_create(ch);
        lv_obj_remove_style_all(m);
        lv_obj_set_size(m, 2, lv_pct(100)); // the chart has no size yet while it's built
        lv_obj_set_style_bg_color(m, TEXT, 0);
        lv_obj_set_style_bg_opa(m, LV_OPA_60, 0);
        lv_obj_add_flag(m, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(m, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_remove_flag(m, LV_OBJ_FLAG_CLICKABLE);
        ui.rateNote[w] = m;
        // range and style, top right of the card
        lv_obj_t *bx = lv_obj_create(c);
        lv_obj_remove_style_all(bx);
        lv_obj_set_size(bx, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(bx, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(bx, px(4), 0);
        lv_obj_align(bx, LV_ALIGN_TOP_RIGHT, 0, -px(3));
        rateBtn[w][0] = button(bx, rateRange ? "24 h" : "1 h", MUTED, pg, [this] {
            rateRange = !rateRange, ratePick[0] = ratePick[1] = -1;
            applyRateMode();
        });
        rateBtn[w][1] = button(bx, rateStyle ? "Lines" : "Bars", MUTED, pg, [this] {
            rateStyle = !rateStyle;
            applyRateMode();
        });
        for (int k = 0; k < 2; k++)
            lv_obj_set_style_pad_ver(rateBtn[w][k], px(1), 0);
    }
    applyRateMode();
}

void Dashboard::applyRateMode()
{
    lv_obj_t *charts[2] = {ui.mcRate, ui.mtRate};
    for (int w = 0; w < 2; w++) {
        lv_obj_t *ch = charts[w];
        if (!ch)
            continue;
        lv_chart_set_type(ch, rateStyle ? LV_CHART_TYPE_LINE : LV_CHART_TYPE_BAR);
        lv_chart_set_point_count(ch, rateRange ? 24 : 60);
        setTxt(ui.rateAx[w].from, rateRange ? "24 h ago" : "1 h ago");
        lv_obj_set_style_pad_column(ch, rateRange ? px(4) : px(2), 0);
        lv_obj_set_style_radius(ch, px(2), LV_PART_ITEMS);
        lv_obj_set_style_line_width(ch, px(2), LV_PART_ITEMS);
        lv_obj_set_style_size(ch, 0, 0, LV_PART_INDICATOR);
        for (int k = 0; k < 2; k++)
            if (rateBtn[w][k])
                lv_label_set_text(lv_obj_get_child(rateBtn[w][k], 0), k == 0 ? (rateRange ? "24 h" : "1 h") : (rateStyle ? "Lines" : "Bars"));
    }
    rateSig = 0; // redraw with the new points
    renderAt = 0;
}

void Dashboard::chartPick(int which, int step)
{
    if (which == 2) { // the Node page's signal chart: 96 slots of 15 minutes
        const int n = 96;
        int &p = ndPick;
        p = p < 0 ? (step < 0 ? n - 1 : 0) : std::max(0, std::min(n - 1, p + step));
        nodeSig = 0;
        return renderNode((uint32_t)time(nullptr));
    }
    const int n = (int)rateData.size();
    if (!n)
        return;
    int &p = ratePick[which];
    p = p < 0 ? (step < 0 ? n - 1 : 0) : std::max(0, std::min(n - 1, p + step));
    chartNote(which);
}

// a rate chart's title: what it shows, or the picked point's numbers (and a marker on it)
void Dashboard::chartNote(int which)
{
    lv_obj_t *ch = which == 0 ? ui.mcRate : ui.mtRate;
    if (!ch || !ui.rateTitle[which])
        return;
    char b[128];
    const int p = ratePick[which];
    if (p < 0 || p >= (int)rateData.size()) {
        const bool both = !ui.split;
        snprintf(b, sizeof(b), "%s", rateRange ? (both ? "PACKETS PER HOUR, LAST 24 HOURS" : "PER HOUR, 24 H")
                                               : (both ? "PACKETS PER MINUTE, LAST HOUR" : "PER MINUTE, LAST HOUR"));
        lv_obj_set_style_text_color(ui.rateTitle[which], MUTED, 0);
        if (ui.rateNote[which])
            lv_obj_add_flag(ui.rateNote[which], LV_OBJ_FLAG_HIDDEN);
    } else {
        const uint32_t t = rateT0 + (uint32_t)p * (rateRange ? 3600 : 60);
        tm g;
        const time_t tt = t;
        localtime_r(&tt, &g);
        const auto &d = rateData[(size_t)p];
        if (ui.split)
            snprintf(b, sizeof(b), "%02d:%02d  %u PACKET%s", g.tm_hour, g.tm_min, (unsigned)d[(size_t)which], d[(size_t)which] == 1 ? "" : "S");
        else
            snprintf(b, sizeof(b), "%02d:%02d  %u MESHCORE  %u MESHTASTIC", g.tm_hour, g.tm_min, (unsigned)d[0], (unsigned)d[1]);
        lv_obj_set_style_text_color(ui.rateTitle[which], which ? GREEN : CYAN, 0);
        if (lv_obj_t *m = ui.rateNote[which]) {
            lv_point_t pt;
            lv_chart_get_point_pos_by_id(ch, which ? ui.serMt : ui.serMc, (uint32_t)p, &pt);
            lv_obj_set_pos(m, pt.x - 1, 0);
            lv_obj_remove_flag(m, LV_OBJ_FLAG_HIDDEN);
        }
    }
    setTxt(ui.rateTitle[which], b);
}

// ---- Nodes: every node heard in 24 hours, sorted and filtered, a page of rows at a time ----
void Dashboard::buildNodes()
{
    lv_obj_t *pg = pageObj[P_NODES];
    const int P = P_NODES;
    // top: the title and count, the adverts on the right
    lv_obj_t *t = mkLabel(pg, fHead, TEXT, "Nodes");
    lv_obj_set_pos(t, px(14), px(48));
    nCount = mkLabel(pg, fBody, MUTED, "");
    lv_obj_align_to(nCount, t, LV_ALIGN_OUT_RIGHT_MID, px(12), px(2));
    lv_obj_t *adv = lv_obj_create(pg);
    lv_obj_remove_style_all(adv);
    lv_obj_set_size(adv, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(adv, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(adv, px(10), 0);
    lv_obj_align(adv, LV_ALIGN_TOP_RIGHT, -px(12), px(48));
    button(adv, LV_SYMBOL_GPS "  Map", CYAN, P, [this] { openNodeMap(""); });
    button(adv, LV_SYMBOL_WIFI "  Zero-hop advert", CYAN, P, [this] {
        nMsgAt = lv_tick_get() | 1;
        setTxt(nFoot, model.sendAdvert(false) ? "Zero-hop advert sent: radios in direct range hear it."
                                              : "The radio isn't connected: no advert sent.");
    });
    floodBtn = button(adv, LV_SYMBOL_SHUFFLE "  Flood advert", AMBER, P, [this] {
        // a flood crosses the whole mesh: a second click (or OK) within 5 seconds sends it
        if (!floodArmed) {
            floodArmed = lv_tick_get() | 1;
            lv_label_set_text(lv_obj_get_child(floodBtn, 0), LV_SYMBOL_WARNING "  Again to flood the mesh");
            return;
        }
        floodArmed = 0;
        lv_label_set_text(lv_obj_get_child(floodBtn, 0), LV_SYMBOL_SHUFFLE "  Flood advert");
        nMsgAt = lv_tick_get() | 1;
        setTxt(nFoot, model.sendAdvert(true) ? "Flood advert sent: repeaters pass it across the mesh."
                                             : "The radio isn't connected: no advert sent.");
    });
    // the filters and sorts
    lv_obj_t *bar = lv_obj_create(pg);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, px(936), LV_SIZE_CONTENT);
    lv_obj_set_pos(bar, px(12), px(82));
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar, px(5), 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    mkLabel(bar, fSmall, MUTED, "Show");
    const char *fl[4] = {"All", "MeshCore", "Meshtastic", LV_SYMBOL_BELL " New"};
    for (int i = 0; i < 4; i++)
        nFilterBtn[i] = button(bar, fl[i], i == 1 ? CYAN : i == 2 ? GREEN : i == 3 ? AMBER : TEXT, P, [this, i] {
            nFilter = i, nFirst = 0, nodesShownVer = ~0u;
            renderNodes((uint32_t)time(nullptr));
        });
    lv_obj_t *gap = mkLabel(bar, fSmall, MUTED, "   Sort");
    (void)gap;
    const char *so[4] = {"Recent", "Most heard", "Strongest", "Name"};
    for (int i = 0; i < 4; i++)
        nSortBtn[i] = button(bar, so[i], TEXT, P, [this, i] {
            nSort = i, nFirst = 0, nodesShownVer = ~0u;
            renderNodes((uint32_t)time(nullptr));
        });
    // the table: a header, then a fixed set of rows filled from the sorted list
    struct Col {
        const char *t;
        int x, w;
    };
    static const Col cols[] = {{"", 6, 34},          {"NAME", 46, 300},       {"TYPE", 352, 96},  {"HEARD", 452, 84},
                               {"PACKETS", 540, 78}, {"LAST SIGNAL", 622, 142}, {"BEST SNR", 768, 76}, {"PATH", 848, 92}};
    if (paletteTheme() >= kThemePack) { // over the theme's picture the headings need a ground too
        lv_obj_t *g = lv_obj_create(pg);
        lv_obj_remove_style_all(g);
        lv_obj_set_pos(g, px(12), px(114));
        lv_obj_set_size(g, px(936), px(20));
        lv_obj_remove_flag(g, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(g, px(4), 0);
        lv_obj_set_style_bg_color(g, CARD, 0);
        lv_obj_set_style_bg_opa(g, pal.cardOpa, 0);
    }
    for (const Col &c : cols) {
        lv_obj_t *h = mkLabel(pg, fSmall, MUTED, c.t);
        lv_obj_set_pos(h, px(12 + c.x), px(116));
        lv_obj_set_style_text_letter_space(h, 1, 0);
    }
    for (int i = 0; i < kRows; i++) {
        NodeRow &r = nRows[(size_t)i];
        r.row = lv_obj_create(pg);
        lv_obj_remove_style_all(r.row);
        lv_obj_set_pos(r.row, px(12), px(136 + i * 23));
        lv_obj_set_size(r.row, px(936), px(21));
        lv_obj_set_style_radius(r.row, px(4), 0);
        lv_obj_set_style_bg_color(r.row, CARD, 0);
        lv_obj_set_style_bg_opa(r.row, paletteTheme() >= kThemePack ? pal.cardOpa - i % 2 * 24 : i % 2 ? LV_OPA_50 : LV_OPA_80, 0);
        lv_obj_remove_flag(r.row, LV_OBJ_FLAG_SCROLLABLE);
        act(r.row, P, [this, i] {
            if (nFirst + i < (int)nOrder.size())
                openNodePage(nOrder[(size_t)(nFirst + i)]);
        });
        lv_obj_t **cell[] = {&r.proto, &r.name, &r.type, &r.heard, &r.count, &r.rssi, &r.snr, &r.reach};
        for (size_t k = 0; k < 8; k++) {
            *cell[k] = mkLabel(r.row, k == 1 ? fBody : fSmall, k == 1 ? TEXT : k >= 5 ? TEXT : MUTED, "");
            lv_obj_set_width(*cell[k], px(cols[k].w));
            lv_label_set_long_mode(*cell[k], LV_LABEL_LONG_CLIP);
            lv_obj_align(*cell[k], LV_ALIGN_LEFT_MID, px(cols[k].x), 0);
        }
        lv_obj_set_style_text_font(r.proto, fSmall, 0);
    }
    nFoot = mkLabel(pg, fSmall, MUTED, "");
    lv_obj_set_pos(nFoot, px(14), px(136 + kRows * 23 + 4));
    lv_obj_set_width(nFoot, px(930));
    lv_label_set_long_mode(nFoot, LV_LABEL_LONG_DOT);
    dashLines(nFoot);
    onPicture(nFoot);
}

void Dashboard::renderNodes(uint32_t now)
{
    // the order changes with what is heard: sorted again when a packet came in, at most every 2 seconds
    if (nodesVer != nodesShownVer && (nodesShownVer == ~0u || now - nodesShownAt >= 2)) {
        nodesShownVer = nodesVer;
        nodesShownAt = now;
        std::vector<const Node *> v;
        char selfName[16] = "";
        if (model.meshtasticSelf())
            snprintf(selfName, sizeof(selfName), "MT !%08x", (unsigned)model.meshtasticSelf());
        for (auto &kv : nodes) {
            const Node &n = kv.second;
            const bool mt = kv.first.rfind("MT ", 0) == 0;
            if (n.last + 86400 <= now || kv.first == selfName || (nFilter == 1 && mt) || (nFilter == 2 && !mt) ||
                (nFilter == 3 && n.first + 3600 <= now)) // New: first heard in the last hour, as the Deck's tab counts
                continue;
            v.push_back(&n);
        }
        auto avg = [](const Node *n) { return n->rssiN ? (int)(n->rssiSum / (int64_t)n->rssiN) : -999; };
        switch (nSort) {
        case 0: std::sort(v.begin(), v.end(), [](auto a, auto b) { return a->last > b->last; }); break;
        case 1: std::sort(v.begin(), v.end(), [now](auto a, auto b) { return a->heard24(now) > b->heard24(now); }); break;
        case 2: std::sort(v.begin(), v.end(), [&](auto a, auto b) { return avg(a) > avg(b); }); break;
        default: std::sort(v.begin(), v.end(), [](auto a, auto b) { return a->name < b->name; }); break;
        }
        nOrder.clear();
        for (auto *n : v)
            nOrder.push_back(n->name);
        nTotal = (int)nOrder.size();
        nFirst = std::max(0, std::min(nFirst, std::max(0, nTotal - kRows)));
        for (int i = 0; i < 4; i++)
            setOn(nFilterBtn[i], nFilter == i);
        for (int i = 0; i < 4; i++)
            setOn(nSortBtn[i], nSort == i);
        char b[96];
        snprintf(b, sizeof(b), nFilter == 3 ? "%d new: first heard in the last hour" : "%d heard in 24 hours", nTotal);
        setTxt(nCount, b);
    }
    nodeRows(now);
    if (floodArmed && (int32_t)(lv_tick_get() - floodArmed) > 5000) { // not confirmed in time: back to a plain button
        floodArmed = 0;
        lv_label_set_text(lv_obj_get_child(floodBtn, 0), LV_SYMBOL_SHUFFLE "  Flood advert");
    }
}

void Dashboard::nodeRows(uint32_t now)
{
    char b[96];
    for (int i = 0; i < kRows; i++) {
        NodeRow &r = nRows[(size_t)i];
        const int k = nFirst + i;
        auto it = k < (int)nOrder.size() ? nodes.find(nOrder[(size_t)k]) : nodes.end();
        if (it == nodes.end()) {
            if (!lv_obj_has_flag(r.row, LV_OBJ_FLAG_HIDDEN)) {
                if (focused == r.row)
                    focus(nullptr);
                lv_obj_add_flag(r.row, LV_OBJ_FLAG_HIDDEN);
            }
            continue;
        }
        lv_obj_remove_flag(r.row, LV_OBJ_FLAG_HIDDEN);
        const Node &n = it->second;
        const bool mt = n.name.rfind("MT ", 0) == 0;
        setTxt(r.proto, mt ? "MT" : "MC");
        lv_obj_set_style_text_color(r.proto, mt ? GREEN : CYAN, 0);
        setTxt(r.name, utf8Cut(n.name.c_str() + (mt ? 3 : 0), 30).c_str());
        hx::NodeType ty;
        setTxt(r.type, typeOf(n.name, ty) ? typeWord(ty) : "-");
        setTxt(r.heard, agoText(now, n.last).c_str());
        snprintf(b, sizeof(b), "%u", (unsigned)n.heard24(now));
        setTxt(r.count, b);
        // its own signal: heard direct, or relaying. A node only ever heard through repeaters has none of its own
        if (n.lastRssi)
            snprintf(b, sizeof(b), "%d dBm  %+.1f", n.lastRssi, n.lastSnr4 / 4.0);
        else
            snprintf(b, sizeof(b), n.hops > 0 ? "via repeaters" : "-");
        setTxt(r.rssi, b);
        lv_obj_set_style_text_color(r.rssi, !n.lastRssi ? MUTED : n.lastSnr4 >= 20 ? GREEN : n.lastSnr4 >= 0 ? TEXT : AMBER, 0);
        if (n.bestSnr4 > -128)
            snprintf(b, sizeof(b), "%+.1f", n.bestSnr4 / 4.0);
        else
            snprintf(b, sizeof(b), "-");
        setTxt(r.snr, b);
        if (n.hops == 0)
            snprintf(b, sizeof(b), "direct");
        else if (n.hops > 0)
            snprintf(b, sizeof(b), "%d hop%s", n.hops, n.hops == 1 ? "" : "s");
        else if (n.relayed)
            snprintf(b, sizeof(b), "relays to you"); // a repeater heard only by what it sent on
        else
            snprintf(b, sizeof(b), "-");
        setTxt(r.reach, b);
    }
    if (nTotal > kRows)
        snprintf(b, sizeof(b), "%d-%d of %d   page up/down or the wheel for more", nFirst + 1, std::min(nTotal, nFirst + kRows), nTotal);
    else if (!nTotal)
        snprintf(b, sizeof(b), "Nothing heard in the last 24 hours%s", nFilter ? " with this filter" : "");
    else
        b[0] = 0;
    if (nMsgAt && (int32_t)(lv_tick_get() - nMsgAt) > 6000)
        nMsgAt = 0;
    if (!nMsgAt)
        setTxt(nFoot, b);
    lv_obj_set_style_opa(nFoot, *lv_label_get_text(nFoot) ? LV_OPA_COVER : LV_OPA_TRANSP, 0); // (no empty bar)
}

// ---- a node: 24 h of signal, how it reaches us, details and actions ----
void Dashboard::buildNode()
{
    lv_obj_t *pg = pageObj[P_NODE];
    const int P = P_NODE;
    lv_obj_t *top = lv_obj_create(pg);
    lv_obj_remove_style_all(top);
    lv_obj_set_size(top, px(936), px(30));
    lv_obj_set_pos(top, px(12), px(46));
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, px(10), 0);
    lv_obj_remove_flag(top, LV_OBJ_FLAG_SCROLLABLE);
    button(top, LV_SYMBOL_LEFT "  Back", TEXT, P, [this] { back(); });
    // a name can carry emoji: the emoji font, its biggest size here (the heading font has no emoji)
    ndName = mkLabel(top, H >= 900 ? &hx_emoji_24 : H >= 700 ? &hx_emoji_18 : &hx_emoji_16, TEXT, "");
    ndProto = mkLabel(top, fSmall, CYAN, "");
    lv_obj_set_style_border_width(ndProto, 1, 0);
    lv_obj_set_style_radius(ndProto, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(ndProto, px(8), 0);
    lv_obj_set_style_pad_ver(ndProto, px(2), 0);
    ndSub = mkLabel(top, fBody, MUTED, "");

    // signal over 24 hours
    lv_obj_t *sc = card(pg, 12, 84, 600, 236, "SIGNAL, LAST 24 HOURS   RSSI dBm (cyan)  SNR dB (amber)", CYAN);
    ndChartNote = mkLabel(sc, fSmall, MUTED, "");
    lv_obj_align(ndChartNote, LV_ALIGN_TOP_RIGHT, 0, px(1));
    ndChart = chart(sc, 600, 236, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(ndChart, 96);
    lv_chart_set_range(ndChart, LV_CHART_AXIS_PRIMARY_Y, -130, -40);
    lv_chart_set_range(ndChart, LV_CHART_AXIS_SECONDARY_Y, -80, 60); // SNR * 4: -20 to +15 dB
    const Axes ax = axes(ndChart, 28, 24, "-40", "-130", "24 h ago");
    for (lv_obj_t *l : {ax.hi, ax.lo}) { // and the SNR's own scale, on the right
        lv_obj_t *r = mkLabel(sc, fSmall, AMBER, l == ax.hi ? "+15" : "-20");
        lv_obj_set_pos(r, px(584 - 20), lv_obj_get_style_y(l, LV_PART_MAIN));
        lv_obj_set_style_text_color(l, CYAN, 0);
    }
    lv_obj_set_style_line_width(ndChart, px(2), LV_PART_ITEMS);
    lv_obj_set_style_size(ndChart, px(3), px(3), LV_PART_INDICATOR);
    ndRssi = lv_chart_add_series(ndChart, CYAN, LV_CHART_AXIS_PRIMARY_Y);
    ndSnr = lv_chart_add_series(ndChart, AMBER, LV_CHART_AXIS_SECONDARY_Y);
    ndMark = lv_obj_create(ndChart); // a marker on the picked quarter hour
    lv_obj_remove_style_all(ndMark);
    lv_obj_set_size(ndMark, 2, lv_pct(100));
    lv_obj_set_style_bg_color(ndMark, TEXT, 0);
    lv_obj_set_style_bg_opa(ndMark, LV_OPA_60, 0);
    lv_obj_add_flag(ndMark, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(ndMark, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_remove_flag(ndMark, LV_OBJ_FLAG_CLICKABLE);
    act(ndChart, P, nullptr);
    lv_obj_add_event_cb(
        ndChart,
        [](lv_event_t *e) {
            Dashboard *d = (Dashboard *)lv_event_get_user_data(e);
            const uint32_t id = lv_chart_get_pressed_point(d->ndChart);
            if (id != LV_CHART_POINT_NONE) {
                d->ndPick = (int)id;
                d->nodeSig = 0;
                d->renderNode((uint32_t)time(nullptr));
            }
        },
        LV_EVENT_VALUE_CHANGED, this);

    // how it reaches us: up to five bars
    lv_obj_t *rc = card(pg, 12, 328, 600, 200, nullptr, VIOLET);
    ndReachTitle = mkLabel(rc, fSmall, MUTED, "HOW IT REACHES YOU");
    lv_obj_set_pos(ndReachTitle, 0, px(1));
    lv_obj_set_style_text_letter_space(ndReachTitle, 1, 0);
    for (size_t i = 0; i < ndBar.size(); i++) {
        const int y = 24 + (int)i * 28;
        ndBarLbl[i] = mkLabel(rc, fBody, TEXT, "");
        lv_obj_set_pos(ndBarLbl[i], 0, px(y));
        lv_obj_set_width(ndBarLbl[i], px(210));
        lv_label_set_long_mode(ndBarLbl[i], LV_LABEL_LONG_DOT);
        dashLines(ndBarLbl[i]);
        ndBar[i] = lv_bar_create(rc);
        lv_obj_set_size(ndBar[i], px(250), px(10));
        lv_obj_set_pos(ndBar[i], px(220), px(y + 6));
        lv_obj_set_style_bg_color(ndBar[i], pal.bar, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(ndBar[i], LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(ndBar[i], px(5), LV_PART_MAIN);
        lv_obj_set_style_radius(ndBar[i], px(5), LV_PART_INDICATOR);
        lv_bar_set_range(ndBar[i], 0, 1000);
        ndBarVal[i] = mkLabel(rc, fSmall, MUTED, "");
        lv_obj_set_pos(ndBarVal[i], px(480), px(y + 2));
    }
    ndReachNote = mkLabel(rc, fSmall, MUTED, "");
    lv_obj_align(ndReachNote, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_width(ndReachNote, px(580));
    lv_label_set_long_mode(ndReachNote, LV_LABEL_LONG_WRAP);

    // details
    lv_obj_t *dc = card(pg, 624, 84, 324, 292, "DETAILS", pal.blue);
    for (size_t i = 0; i < ndKey.size(); i++) {
        const int y = 22 + (int)i * 22;
        ndKey[i] = mkLabel(dc, fSmall, MUTED, "");
        lv_obj_set_pos(ndKey[i], 0, px(y + 2));
        ndVal[i] = mkLabel(dc, fBody, TEXT, "");
        lv_obj_set_width(ndVal[i], px(200));
        lv_label_set_long_mode(ndVal[i], LV_LABEL_LONG_DOT);
        dashLines(ndVal[i]);
        lv_obj_set_style_text_align(ndVal[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(ndVal[i], LV_ALIGN_TOP_RIGHT, 0, px(y));
    }

    // actions (on the Zero's own screen: that's where typing happens)
    lv_obj_t *ac = card(pg, 624, 384, 324, 144, "ACTIONS", GREEN);
    lv_obj_t *col = lv_obj_create(ac);
    lv_obj_remove_style_all(col);
    lv_obj_set_size(col, px(308), LV_SIZE_CONTENT);
    lv_obj_set_pos(col, 0, px(22));
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(col, px(6), 0);
    lv_obj_set_style_pad_column(col, px(6), 0);
    ndChat = button(col, LV_SYMBOL_EDIT "  Message", TEXT, P, [this] {
        hx::Contact c;
        if (contactFor(nodeShown, c) && sendChat) {
            hx::ConvKey k;
            k.dm = true;
            memcpy(k.key, c.key, 6);
            openChatHere(k, c.name);
        } else if (contactFor(nodeShown, c) && chatOnZero) {
            chatOnZero(c.key);
            setTxt(ndNote, "The chat is open on the Zero's screen, with the keys.");
        } else {
            setTxt(ndNote, "Not in the radio's contacts any more: no chat to open.");
        }
    });
    ndOpen = button(col, LV_SYMBOL_EYE_OPEN "  Open on the Zero", TEXT, P, [this] {
        hx::Contact c;
        if (contactFor(nodeShown, c) && openOnZero) {
            openOnZero(c.key);
            setTxt(ndNote, "Shown on the Zero's screen, with the keys.");
        } else {
            setTxt(ndNote, "Not in the radio's contacts any more: nothing to open.");
        }
    });
    ndMap = button(col, LV_SYMBOL_GPS "  See on map", CYAN, P, [this] { openNodeMap(nodeShown); });
    ndFav = button(col, "", AMBER, P, [this] {
        hx::Contact c;
        if (!contactFor(nodeShown, c) || !model.setFavourite(c.key, !c.favourite))
            return setTxt(ndNote, "Couldn't change it (is the radio connected?)");
        setTxt(ndNote, c.favourite ? "Not a favourite any more." : "A favourite: never replaced when the radio's list is full.");
        renderNode((uint32_t)time(nullptr));
    });
    ndPkts = button(col, LV_SYMBOL_LIST "  Its packets", TEXT, P, [this] {
        PkFilter f;
        f.node = nodeShown;
        openPackets(f);
    });
    ndReset = button(col, LV_SYMBOL_REFRESH "  Reset path", AMBER, P, [this] {
        hx::Contact c;
        if (contactFor(nodeShown, c))
            setTxt(ndNote, model.resetPath(c.key) ? "Path forgotten: the next message floods and finds a new one."
                                                  : "Couldn't reset the path (is the radio connected?)");
    });
    ndNote = mkLabel(ac, fSmall, MUTED, "");
    lv_obj_set_width(ndNote, px(308));
    lv_label_set_long_mode(ndNote, LV_LABEL_LONG_WRAP);
    lv_obj_align(ndNote, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

void Dashboard::renderNode(uint32_t now)
{
    auto it = nodes.find(nodeShown);
    const Node *n = it == nodes.end() ? nullptr : &it->second;
    hx::Contact c;
    const bool known = contactFor(nodeShown, c);
    const bool mt = nodeShown.rfind("MT ", 0) == 0;
    char b[128];
    // header
    setTxt(ndName, utf8Cut(nodeShown.c_str() + (mt ? 3 : 0), 32).c_str());
    setTxt(ndProto, mt ? "Meshtastic" : "MeshCore");
    lv_obj_set_style_text_color(ndProto, mt ? GREEN : CYAN, 0);
    lv_obj_set_style_border_color(ndProto, mt ? GREEN : CYAN, 0);
    snprintf(b, sizeof(b), "%s   heard %s", known ? typeWord(c.type) : "not in contacts", n ? agoText(now, n->last).c_str() : "-");
    setTxt(ndSub, b);
    // actions: only what this node allows
    auto enable = [this](lv_obj_t *o, bool on) {
        if (on == lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) {
            if (on)
                lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
            else {
                lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
                if (focused == o)
                    focus(nullptr);
            }
        }
    };
    enable(ndChat, known && (c.type == hx::NodeType::Chat || c.type == hx::NodeType::Room || mt));
    enable(ndOpen, known);
    enable(ndMap, known && Spot::of(c.lat / 1e6, c.lon / 1e6).ok && c.hasPos && nodeShown != insightsSelf());
    enable(ndFav, known && model.canFavourite(c.key));
    setTxt(lv_obj_get_child(ndFav, 0), c.favourite ? LV_SYMBOL_MINUS "  Unfavourite" : LV_SYMBOL_PLUS "  Favourite");
    enable(ndReset, known && !mt && c.pathLen >= 0);
    if (!known)
        setTxt(ndNote, "Not a contact yet: heard only. Its advert adds it.");

    // the signal chart and the details change only when it was heard again, or a point is picked
    const uint32_t sig = (n ? (n->count + n->relayed) * 2654435761u + n->last : 1) ^ (uint32_t)(ndPick + 7) ^ (now / 900);
    if (sig == nodeSig)
        return;
    nodeSig = sig;
    const uint32_t slot0 = now / 900 - 95;
    constexpr int16_t kNone = INT16_MIN; // not -1: that can be a real average
    int16_t rv[96], sv[96];
    int lo = 0, hi = -200, cnt = 0;
    for (int i = 0; i < 96; i++) {
        rv[i] = sv[i] = kNone;
        if (!n || n->ring < 0)
            continue;
        const SigSlot &s = rings[(size_t)n->ring][(slot0 + (uint32_t)i) % 96];
        if (s.slot != slot0 + (uint32_t)i || !s.n)
            continue;
        rv[i] = (int16_t)(s.rssiSum / s.n);
        sv[i] = (int16_t)(s.snr4Sum / s.n);
        lo = std::min<int>(lo, rv[i]), hi = std::max<int>(hi, rv[i]), cnt++;
    }
    for (int i = 0; i < 96; i++) {
        lv_chart_set_value_by_id(ndChart, ndRssi, (uint32_t)i, rv[i] == kNone ? LV_CHART_POINT_NONE : rv[i]);
        lv_chart_set_value_by_id(ndChart, ndSnr, (uint32_t)i, sv[i] == kNone ? LV_CHART_POINT_NONE : sv[i]);
    }
    lv_chart_refresh(ndChart);
    if (ndPick >= 0 && ndPick < 96) {
        lv_point_t pt;
        lv_chart_get_point_pos_by_id(ndChart, ndRssi, (uint32_t)ndPick, &pt);
        lv_obj_set_pos(ndMark, pt.x - 1, 0);
        lv_obj_remove_flag(ndMark, LV_OBJ_FLAG_HIDDEN);
        const time_t t = (time_t)(slot0 + (uint32_t)ndPick) * 900;
        tm g;
        localtime_r(&t, &g);
        if (rv[ndPick] != kNone)
            snprintf(b, sizeof(b), "%02d:%02d  %d dBm  %+.1f dB", g.tm_hour, g.tm_min, rv[ndPick], sv[ndPick] / 4.0);
        else
            snprintf(b, sizeof(b), "%02d:%02d  not heard", g.tm_hour, g.tm_min);
        lv_obj_set_style_text_color(ndChartNote, TEXT, 0);
    } else if (cnt) {
        lv_obj_add_flag(ndMark, LV_OBJ_FLAG_HIDDEN);
        snprintf(b, sizeof(b), "%d to %d dBm   %d of 96 quarter hours", lo, hi, cnt);
        lv_obj_set_style_text_color(ndChartNote, MUTED, 0);
    } else {
        lv_obj_add_flag(ndMark, LV_OBJ_FLAG_HIDDEN);
        snprintf(b, sizeof(b), n && n->ring < 0 && n->rssiN ? "not kept for this many nodes"
                               : n && n->hops > 0 ? "heard only through repeaters: their signal, not its own"
                                                  : "nothing heard with a signal yet");
        lv_obj_set_style_text_color(ndChartNote, MUTED, 0);
    }
    setTxt(ndChartNote, b);

    // how it reaches us: MeshCore direct or via repeaters; Meshtastic by hops (it carries no route)
    std::vector<std::pair<std::string, uint32_t>> bars;
    if (n && mt) {
        const char *w[4] = {"Direct", "1 hop", "2 hops", "3 or more hops"};
        for (int i = 0; i < 4; i++)
            bars.push_back({w[i], n->hopHist[(size_t)i]});
        setTxt(ndReachTitle, "HOW IT REACHES YOU, SINCE START   (hops)");
        setTxt(ndReachNote, "Meshtastic packets say how many hops they took, not which nodes passed them on.");
    } else if (n) {
        bars.push_back({"Direct", n->direct});
        auto via = n->via;
        std::sort(via.begin(), via.end(), [](auto &a, auto &d) { return a.second > d.second; });
        // one bar per repeater (its one- and two-byte hashes together), named when one known repeater has the hash
        std::vector<std::pair<std::string, uint32_t>> named;
        for (auto &vh : via) {
            std::string w = repeaterName(vh.first);
            if (w == nodeShown)
                w.clear(); // a node never relays its own packet to us: the hash is another repeater's, one we don't know
            const std::string who = "via " + (w.empty() ? vh.first : w);
            auto have = std::find_if(named.begin(), named.end(), [&](auto &x) { return x.first == who; });
            if (have != named.end())
                have->second += vh.second;
            else
                named.push_back({who, vh.second});
        }
        std::sort(named.begin(), named.end(), [](auto &a, auto &d) { return a.second > d.second; });
        for (size_t i = 0; i < named.size() && bars.size() < 5; i++)
            bars.push_back(named[i]);
        setTxt(ndReachTitle, "HOW IT REACHES YOU, SINCE START   (direct, or the last repeater)");
        setTxt(ndReachNote, known && c.pathLen >= 0 ? (c.pathLen == 0 ? "Messages to it go direct." : "Messages to it follow a learned path.")
                                                   : "No learned path yet: the next message to it floods.");
    }
    uint32_t total = 0;
    for (auto &bv : bars)
        total += bv.second;
    for (size_t i = 0; i < ndBar.size(); i++) {
        const bool on = i < bars.size();
        for (lv_obj_t *o : {ndBarLbl[i], ndBar[i], ndBarVal[i]})
            if (on == lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) {
                if (on)
                    lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
                else
                    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
            }
        if (!on)
            continue;
        setTxt(ndBarLbl[i], utf8Cut(bars[i].first.c_str(), 26).c_str());
        lv_bar_set_value(ndBar[i], total ? (int32_t)(bars[i].second * 1000 / total) : 0, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(ndBar[i], i == 0 ? (mt ? GREEN : CYAN) : VIOLET, LV_PART_INDICATOR);
        snprintf(b, sizeof(b), "%u  %u%%", (unsigned)bars[i].second, total ? (unsigned)(bars[i].second * 100 / total) : 0u);
        setTxt(ndBarVal[i], b);
    }

    // details
    std::vector<std::pair<std::string, std::string>> d;
    auto num = [&](const char *f, double v) {
        snprintf(b, sizeof(b), f, v);
        return std::string(b);
    };
    d.push_back({"Its packets, 24 h", n ? num("%.0f", n->own24(now)) : "0"});
    if (n && n->relayed)
        d.push_back({"Relayed to you, 24 h", num("%.0f", n->relay24(now))});
    d.push_back({"First heard", n ? dateText(n->first) + "  (" + agoText(now, n->first) + ")" : "-"});
    d.push_back({"Last signal", n && n->lastRssi ? num("%.0f dBm", n->lastRssi) + num("  %+.1f dB", n->lastSnr4 / 4.0)
                                : n && n->hops > 0 ? "only via repeaters" : "-"});
    d.push_back({"Average RSSI since start", n && n->rssiN ? num("%.0f dBm", (double)(n->rssiSum / (int64_t)n->rssiN)) : "-"});
    d.push_back({"Best SNR since start", n && n->bestSnr4 > -128 ? num("%+.1f dB", n->bestSnr4 / 4.0) : "-"});
    d.push_back({"Last packet", n && !n->lastType.empty() ? n->lastType : "-"});
    if (mt) {
        d.push_back({"Hops, last packet", n && n->hops >= 0 ? num("%.0f", n->hops) : "-"});
        d.push_back({"Role", known ? typeWord(c.type) : "-"});
        if (known && c.key[0] == 'M' && c.key[1] == 'T') {
            snprintf(b, sizeof(b), "!%02x%02x%02x%02x", c.key[2], c.key[3], c.key[4], c.key[5]);
            d.push_back({"Node ID", b});
        }
    } else {
        d.push_back({"Hops, last packet", n && n->hops >= 0 ? (n->hops ? num("%.0f", n->hops) : std::string("direct")) : "-"});
        d.push_back({"Message route", known ? (c.pathLen < 0 ? "none yet (flood)" : c.pathLen == 0 ? "direct" : num(c.pathLen == 1 ? "%.0f hop" : "%.0f hops", c.pathLen)) : "-"});
        if (known) {
            snprintf(b, sizeof(b), "%02x%02x%02x%02x%02x%02x", c.key[0], c.key[1], c.key[2], c.key[3], c.key[4], c.key[5]);
            d.push_back({"Key", b});
        }
    }
    int32_t la = 0, lo2 = 0;
    if (known && c.hasPos && model.gpsFix(la, lo2))
        d.push_back({"Distance", num("%.1f km", distanceKm(la, lo2, c.lat, c.lon))});
    else if (known && c.hasPos)
        d.push_back({"Position", num("%.4f, ", c.lat / 1e6) + num("%.4f", c.lon / 1e6)});
    for (size_t i = 0; i < ndKey.size(); i++) {
        setTxt(ndKey[i], i < d.size() ? d[i].first.c_str() : "");
        setTxt(ndVal[i], i < d.size() ? d[i].second.c_str() : "");
    }
}

// ---- Messages ----
namespace
{
// a chat line for the screen: control characters become spaces (a line stays one paragraph), long ones are cut
std::string screenText(const std::string &in, size_t max)
{
    std::string o = utf8Cut(in.c_str(), max);
    for (char &ch : o)
        if ((uint8_t)ch < 0x20 || ch == 0x7f)
            ch = ' ';
    if (o.size() < in.size())
        o += "...";
    return o;
}
} // namespace

void Dashboard::openMessages(int pr)
{
    mHave = mNew = false;
    if (chats) {
        const auto v = chats(kChatsMax);
        const ChatItem *pick = nullptr;
        for (const ChatItem &c : v) // the newest with something unread (of that protocol, when asked)
            if (c.unread && (pr < 0 || c.mt == (pr == MT))) {
                pick = &c;
                break;
            }
        for (size_t i = 0; !pick && i < v.size(); i++) // else the newest of that protocol, else the newest
            if (pr < 0 || v[i].mt == (pr == MT))
                pick = &v[i];
        if (!pick && !v.empty())
            pick = &v[0];
        if (pick)
            mShown = pick->key, mHave = true;
        mFirst = mBack = 0;
        for (size_t i = 0; pick && i < v.size(); i++) // its row in view
            if (&v[i] == pick && i >= (size_t)kChatRows)
                mFirst = (int)i - kChatRows + 1;
    }
    if (page == P_MSGS)
        renderMsgs(true);
    else
        show(P_MSGS);
}

void Dashboard::buildMsgs()
{
    lv_obj_t *pg = pageObj[P_MSGS];
    const int P = P_MSGS;
    lv_obj_t *top = lv_obj_create(pg);
    lv_obj_remove_style_all(top);
    lv_obj_set_size(top, px(936), px(30));
    lv_obj_set_pos(top, px(12), px(46));
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, px(10), 0);
    lv_obj_remove_flag(top, LV_OBJ_FLAG_SCROLLABLE);
    button(top, LV_SYMBOL_LEFT "  Back", TEXT, P, [this] { back(); });
    mkLabel(top, fHead, TEXT, "Messages");
    mSub = mkLabel(top, fBody, MUTED, "");
    lv_obj_set_flex_grow(mSub, 1);
    mReply = button(top, LV_SYMBOL_EDIT "  Reply on the Zero", CYAN, P, [this] {
        if (mHave && replyOnZero)
            replyOnZero(mShown);
    });

    // the chats, newest first: a click shows one
    lv_obj_t *lc = card(pg, 12, 84, 300, 444, "CHATS", CYAN);
    mChatsT = lv_obj_get_child(lc, 1);
    const int rowH = (444 - 34) / kChatRows;
    for (int i = 0; i < kChatRows; i++) {
        lv_obj_t *l = mkLabel(lc, fList, TEXT, "");
        lv_obj_set_pos(l, -px(3), px(19 + i * rowH));
        lv_obj_set_width(l, px(290));
        lv_obj_set_style_pad_hor(l, px(4), 0);
        lv_obj_set_style_pad_ver(l, px(3), 0);
        lv_obj_set_style_radius(l, px(5), 0);
        lv_obj_set_style_border_width(l, 1, LV_STATE_CHECKED);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        dashLines(l);
        lv_obj_set_height(l, lv_obj_get_style_height(l, LV_PART_MAIN) + 2); // the chosen one has a border
        lv_obj_add_style(l, &stOn, LV_STATE_CHECKED);
        act(l, P, [this, i] {
            if ((size_t)(mFirst + i) < mChats.size()) {
                mShown = mChats[(size_t)(mFirst + i)].key, mHave = true, mNew = false, mBack = 0;
                renderMsgs(true);
            }
        });
        lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
        mRow[(size_t)i] = l;
    }

    // the chosen chat: its lines, the newest at the bottom (older ones go off the top). The wheel, or the arrows with the
    // highlight on it, scroll it
    lv_obj_t *rc = mBox = card(pg, 324, 84, 624, 444, nullptr, VIOLET);
    lv_obj_add_flag(rc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_style(rc, &stFocus, LV_STATE_FOCUSED);
    focusable[P].push_back(rc);
    mTitle = mkLabel(rc, fBody, TEXT, "");
    lv_obj_set_width(mTitle, px(440));
    lv_label_set_long_mode(mTitle, LV_LABEL_LONG_DOT);
    dashLines(mTitle);
    mNewer = mkLabel(rc, fSmall, CYAN, "");
    lv_obj_align(mNewer, LV_ALIGN_TOP_RIGHT, 0, px(2));
    lv_obj_t *box = mLines = lv_obj_create(rc);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, 0, px(32));
    lv_obj_set_size(box, px(608), px(444 - 16 - 32 - 54)); // room under it to write
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(box, px(7), 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < kMsgLines; i++) {
        lv_obj_t *l = mkLabel(box, fBody, TEXT, "");
        lv_obj_set_width(l, lv_pct(100));
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
        mLine[(size_t)i] = l;
    }
    mEmpty = mkLabel(rc, fBody, MUTED, "No messages yet. They show here as they arrive.");
    lv_obj_center(mEmpty);

    // writing: a click on the box, or any letter while the TV has the keys
    lv_obj_t *in = mInput = lv_textarea_create(rc);
    lv_obj_remove_style_all(in);
    lv_obj_set_pos(in, 0, px(444 - 16 - 48));
    lv_obj_set_size(in, px(516), px(30));
    lv_textarea_set_one_line(in, true);
    lv_obj_set_height(in, px(30)); // (one line sets a height of its own)
    lv_textarea_set_max_length(in, (uint32_t)kTextMax);
    lv_textarea_set_placeholder_text(in, "Write a message");
    lv_obj_set_scrollbar_mode(in, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_text_font(in, fBody, 0);
    lv_obj_set_style_text_color(in, TEXT, 0);
    lv_obj_set_style_text_color(in, MUTED, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_bg_color(in, CARD2, 0);
    lv_obj_set_style_bg_opa(in, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(in, 1, 0);
    lv_obj_set_style_border_color(in, LINE, 0);
    lv_obj_set_style_radius(in, px(std::min(6, pal.radius)), 0);
    lv_obj_set_style_pad_hor(in, px(9), 0);
    lv_obj_set_style_pad_ver(in, std::max(0, (px(30) - 2 - (int)lv_font_get_line_height(fBody)) / 2), 0);
    lv_obj_set_style_border_side(in, LV_BORDER_SIDE_LEFT, (lv_style_selector_t)LV_PART_CURSOR | (lv_style_selector_t)LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(in, std::max(2, px(1)), (lv_style_selector_t)LV_PART_CURSOR | (lv_style_selector_t)LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(in, CYAN, (lv_style_selector_t)LV_PART_CURSOR | (lv_style_selector_t)LV_STATE_FOCUSED);
    lv_obj_set_style_anim_duration(in, 0, LV_PART_CURSOR); // a steady cursor: nothing drawn twice a second
    act(in, P, [this] {
        if (!lv_indev_active()) // OK from the keys
            return msgSend();
        focus(mInput);
        setKeys(true); // the next thing is typed here, not on the Zero
    });
    lv_obj_t *side = lv_obj_create(rc);
    lv_obj_remove_style_all(side);
    lv_obj_set_pos(side, px(526), px(444 - 16 - 48));
    lv_obj_set_size(side, px(82), px(30));
    lv_obj_remove_flag(side, LV_OBJ_FLAG_CLICKABLE);
    mSend = button(side, "Send", CYAN, P, [this] { msgSend(); });
    lv_obj_set_size(mSend, px(82), px(30));
    lv_obj_center(lv_obj_get_child(mSend, 0));
    mHint = mkLabel(rc, fSmall, MUTED, "");
    lv_obj_set_pos(mHint, px(2), px(444 - 16 - 14));
    lv_obj_set_width(mHint, px(600));
    lv_label_set_long_mode(mHint, LV_LABEL_LONG_DOT);
    dashLines(mHint);
    mDraftSet = false; // (built again: the shown chat's text goes back in)
}

void Dashboard::openChatHere(const hx::ConvKey &k, const std::string &title)
{
    mShown = k, mHave = mNew = true, mNewTitle = title, mBack = 0;
    show(P_MSGS);
    focus(mInput);
    setKeys(true);
}

void Dashboard::msgKeep()
{
    if (!mInput || !mDraftSet)
        return;
    std::string id;
    keySig(id, mDraftFor);
    mDrafts.erase(std::remove_if(mDrafts.begin(), mDrafts.end(), [&](auto &d) { return d.first == id; }), mDrafts.end());
    if (const char *t = lv_textarea_get_text(mInput); t[0])
        mDrafts.push_back({id, t});
    if (mDrafts.size() > 50)
        mDrafts.erase(mDrafts.begin());
}

void Dashboard::msgDraft()
{
    if (!mInput || (mDraftSet && mHave && sameChat(mDraftFor, mShown)) || (!mDraftSet && !mHave))
        return;
    msgKeep();
    std::string id;
    mSaid.clear();
    mDraftSet = mHave;
    std::string text;
    if (mHave) {
        mDraftFor = mShown;
        keySig(id, mShown);
        for (const auto &d : mDrafts)
            if (d.first == id)
                text = d.second;
    }
    lv_textarea_set_text(mInput, text.c_str());
    msgHint();
}

void Dashboard::msgSend()
{
    if (!mInput || !mHave || !sendChat)
        return;
    msgDraft(); // the box holds this chat's text, never another's
    const std::string t = lv_textarea_get_text(mInput);
    if (t.find_first_not_of(' ') == std::string::npos)
        return;
    std::string err;
    if (sendChat(mShown, t, err)) {
        mSaid.clear();
        lv_textarea_set_text(mInput, "");
        mBack = 0; // the newest line is the one just sent
        renderMsgs(true);
    } else
        mSaid = err.empty() ? "Couldn't send: try again" : err;
    msgHint();
}

void Dashboard::msgHint()
{
    if (!mHint || !mInput)
        return;
    const size_t n = strlen(lv_textarea_get_text(mInput));
    char b[96];
    if (!mSaid.empty())
        snprintf(b, sizeof(b), "%s", mSaid.c_str());
    else if (keys && focused == mInput)
        snprintf(b, sizeof(b), "Enter sends    Esc leaves the box, and keeps the text    %zu of %zu", n, kTextMax);
    else
        snprintf(b, sizeof(b), "%s", keys ? "Start typing to write" : "Click the box, or press Ctrl+T on the keyboard, then type");
    setTxt(mHint, b);
    lv_obj_set_style_text_color(mHint, mSaid.empty() ? MUTED : AMBER, 0);
}

void Dashboard::renderMsgs(bool force)
{
    if (!mTitle)
        return;
    mChats = chats ? chats(kChatsMax) : std::vector<ChatItem>();
    mFirst = std::max(0, std::min(mFirst, (int)mChats.size() - kChatRows));
    if (!mHave && !mChats.empty())
        mShown = mChats[0].key, mHave = true;
    std::vector<ChatLine> lines;
    if (mHave && !(chatLines && chatLines(mShown, kLinesMax, mBack == 0, lines))) // (scrolled back: the newest aren't read yet)
        mHave = mNew; // gone (cleared on the Zero), or a new one with nothing in it yet
    msgDraft();
    auto lineSig = [](const ChatLine &l) { return std::to_string(l.t) + l.from + "|" + l.text; };
    if (mBack && !mAnchor.empty()) // new lines since: the ones in view stay where they are
        for (size_t i = lines.size(); i-- > 0;)
            if (lineSig(lines[i]) == mAnchor) {
                mBack = (int)(lines.size() - 1 - i);
                break;
            }
    mBack = std::max(0, std::min(mBack, (int)lines.size() - 1));
    const int newer = mBack;
    mAtOldest = lines.size() - (size_t)mBack <= (size_t)kMsgLines;
    lines.resize(lines.size() - (size_t)mBack);
    if (lines.size() > (size_t)kMsgLines)
        lines.erase(lines.begin(), lines.end() - kMsgLines);
    mAnchor = lines.empty() ? std::string() : lineSig(lines.back());
    // drawn again only when something changed
    const uint32_t now = (uint32_t)time(nullptr);
    std::string sig = std::to_string(now / 60) + "|" + std::to_string(mFirst) + "|" + std::to_string(newer) + "|"; // the ages move on every minute
    unsigned unreadAll = 0;
    for (const ChatItem &c : mChats) {
        keySig(sig, c.key);
        sig += c.title + "|" + std::to_string(c.unread) + "|" + std::to_string(c.last) + "\n";
        unreadAll += c.unread;
    }
    if (mHave)
        keySig(sig, mShown);
    for (const ChatLine &l : lines)
        sig += lineSig(l) + "|" + l.state + "\n"; // (a delivery changes only that)
    if (!force && sig == mSig)
        return;
    mSig.swap(sig);

    char b[96];
    snprintf(b, sizeof(b), "%zu chat%s%s", mChats.size(), mChats.size() == 1 ? "" : "s",
             unreadAll ? (", " + std::to_string(unreadAll) + " unread").c_str() : "");
    setTxt(mSub, b);
    const size_t shown = std::min(mChats.size(), (size_t)(mFirst + kChatRows));
    snprintf(b, sizeof(b), mChats.size() > (size_t)kChatRows ? "CHATS   %d-%zu OF %zu" : "CHATS", mFirst + 1, shown, mChats.size());
    setTxt(mChatsT, b);
    snprintf(b, sizeof(b), newer ? LV_SYMBOL_DOWN "  %d newer" : "", newer);
    setTxt(mNewer, b);
    for (size_t i = 0; i < mRow.size(); i++) {
        lv_obj_t *l = mRow[i];
        const size_t at = (size_t)mFirst + i;
        if (at >= mChats.size()) {
            lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        const ChatItem &c = mChats[at];
        const std::string head = c.unread ? std::to_string(c.unread) + " new  " : std::string(), age = "   " + agoText(now, c.last);
        std::string t;
        lv_point_t sz;
        for (size_t max = 40; max >= 8; max -= 2) { // a long name is cut, so its age always shows
            t = head + screenText(c.title, max) + age;
            lv_text_get_size(&sz, ins::tvText(t.c_str(), fList).c_str(), fList, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            if (sz.x <= px(290 - 8))
                break;
        }
        setTxt(l, t.c_str());
        lv_obj_set_style_text_color(l, c.unread ? AMBER : c.mt ? GREEN : CYAN, 0);
        setOn(l, mHave && sameChat(c.key, mShown));
        lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
    }
    std::string title;
    if (mHave) {
        for (const ChatItem &c : mChats)
            if (sameChat(c.key, mShown))
                title = screenText(c.title, 60);
        if (title.empty())
            title = mNew ? screenText(mNewTitle, 60) : "Chat";
    }
    setTxt(mTitle, title.c_str());
    if (mHave)
        lv_obj_remove_flag(mReply, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(mReply, LV_OBJ_FLAG_HIDDEN);
    for (size_t i = 0; i < mLine.size(); i++) {
        lv_obj_t *l = mLine[i];
        if (i >= lines.size()) {
            lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        const ChatLine &m = lines[i];
        // today's lines by the clock; older ones with their date too (a 21:05 from yesterday isn't today's)
        const std::string when = m.t && m.t < now && now - m.t > 18 * 3600 ? dateText(m.t) : clockText(m.t);
        const std::string t = when + "   " + (m.mine ? std::string("You") : screenText(m.from, 32)) + ":  " +
                              screenText(m.text, 300) + (m.state.empty() ? "" : "    " + m.state);
        setTxt(l, t.c_str());
        lv_obj_set_style_text_color(l, m.mine ? lv_color_mix(CYAN, TEXT, 140) : TEXT, 0);
        lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
    }
    for (lv_obj_t *o : {mInput, lv_obj_get_parent(mSend), mHint})
        lv_obj_set_flag(o, LV_OBJ_FLAG_HIDDEN, !mHave || !sendChat);
    if (keys && page == P_MSGS && focused && !lv_obj_is_visible(focused)) // what was highlighted is gone: never keys on nothing
        focus(mBox);
    setTxt(mEmpty, mHave ? "No messages in this chat yet." : "No messages yet. They show here as they arrive.");
    if (lines.empty())
        lv_obj_remove_flag(mEmpty, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(mEmpty, LV_OBJ_FLAG_HIDDEN);
}

void Dashboard::msgScroll(int older)
{
    if (!mLines)
        return;
    for (; older > 0; older--) { // up to the oldest line whole in view (they wrap, so only the layout knows)
        const int was = mBack;
        lv_obj_update_layout(mLines);
        if (mAtOldest && lv_obj_get_y(mLine[0]) >= 0)
            return;
        mBack++, mAnchor.clear();
        renderMsgs(true);
        if (mBack == was)
            return;
    }
    if (older < 0 && mBack) {
        mBack = std::max(0, mBack + older), mAnchor.clear();
        renderMsgs(true);
    }
}

void Dashboard::chatScroll(int down)
{
    mFirst = std::max(0, mFirst + down); // (renderMsgs keeps it in range)
    renderMsgs(true);
}

} // namespace hz
