// Hoptics Zero: the TV's Reach page: where your packets go, on a big map. The log of what this radio sent on the right,
// who got the chosen one under it, and a test that asks the mesh whether it hears this radio. The engine is the one the
// Zero's own page uses (zero_reach.h), so both screens show the same trips and the same test. Picking a server, testing
// another radio and tracing a route need typing or long lists: they stay on the Zero (ctrl+E). Names and messages are
// outside input: cleaned by the engine, and again by set(). MIT licence, see LICENSE.
#include "zero_dash.h"
#include "zero_model.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace hz
{
namespace
{
const lv_color_t CARD = lv_color_hex(0x0A1219), LINE = lv_color_hex(0x243141), TEXT = lv_color_hex(0xE6EDF3),
                 MUTED = lv_color_hex(0x8695A5), CYAN = lv_color_hex(0x22D3EE), GREEN = lv_color_hex(0x34D399),
                 AMBER = lv_color_hex(0xFBBF24), RED = lv_color_hex(0xF87171), VIOLET = lv_color_hex(0xA78BFA),
                 PINK = lv_color_hex(0xF472B6);

void set(lv_obj_t *l, const std::string &t)
{
    if (!l)
        return;
    const std::string v = ins::tvText(t.c_str(), lv_obj_get_style_text_font(l, LV_PART_MAIN));
    if (v != lv_label_get_text(l))
        lv_label_set_text(l, v.c_str());
}
void colour(lv_obj_t *o, lv_color_t c)
{
    if (o && !lv_color_eq(lv_obj_get_style_text_color(o, LV_PART_MAIN), c))
        lv_obj_set_style_text_color(o, c, 0);
}
void see(lv_obj_t *o, bool on)
{
    if (o && lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) == on)
        lv_obj_set_flag(o, LV_OBJ_FLAG_HIDDEN, !on);
}
void state(lv_obj_t *o, lv_state_t s, bool on)
{
    if (o && lv_obj_has_state(o, s) != on)
        lv_obj_set_state(o, s, on);
}
lv_obj_t *mk(lv_obj_t *p, const lv_font_t *f, lv_color_t c, int x, int y, int w, int lines = 1)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_width(l, w);
    dashLines(l, lines);
    lv_label_set_text(l, "");
    return l;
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
std::string count(size_t n, const char *what) { return std::to_string(n) + " " + what + (n == 1 ? "" : "s"); }
std::string ago(uint32_t now, uint32_t then)
{
    const uint32_t s = now > then ? now - then : 0;
    return s < 60 ? "now" : s < 3600 ? std::to_string(s / 60) + " min ago" : s < 86400 ? std::to_string(s / 3600) + " h ago" : std::to_string(s / 86400) + " d ago";
}
std::string join(const std::string &a, const std::string &b) { return a.empty() || b.empty() ? a + b : a + ", " + b; }
std::string hopTitle(const Hop &h) { return h.name.empty() ? "Unknown " + h.code : ins::screenName(h.name, 40); }
bool running(const Reach::Test &t) { return t.state != Reach::Test::IDLE && t.state != Reach::Test::DONE; }
std::string sentName(const Reach::Sent &s)
{
    return s.kind == Reach::ADVERT ? (s.what == "Advert" ? s.what : ins::screenName(s.what, 32) + "'s advert") : (s.what.empty() ? "?" : ins::screenName(s.what, 32)) + ": " + ins::screenName(s.text, 90);
}
// a tip is worded for the Zero's page: on the TV it says where the keys are
std::string onZero(std::string t)
{
    for (const auto &r : {std::pair<const char *, const char *>{"V picks one.", "ctrl+E on the Zero, then V, picks one."}, {"More > Radio", "On the Zero, More > Radio"}})
        if (const size_t i = t.find(r.first); i != std::string::npos)
            t.replace(i, strlen(r.first), r.second);
    return t;
}
} // namespace

void Dashboard::buildReach()
{
    lv_obj_t *pg = pageObj[P_REACH];
    const int P = P_REACH;
    rVer = rAt = 0, rNoteAt = 0;
    rMapKeys = false;
    if (!pg)
        return;
    rEmpty = mk(pg, fBody, MUTED, 0, 0, px(600));
    lv_obj_set_style_text_align(rEmpty, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(rEmpty, "Reach isn't running.");
    lv_obj_center(rEmpty);
    rBody = plain(pg, 0, 0, W, H);
    lv_obj_remove_flag(rBody, LV_OBJ_FLAG_CLICKABLE);

    // the map, in the same frame as the team's: they share one picture of the streets
    const int mw = px(648), mh = px(436), b = std::max(1, px(1));
    lv_obj_t *mf = rFrame = plain(rBody, px(12), px(50), mw, mh);
    lv_obj_set_style_border_width(mf, b, 0);
    lv_obj_set_style_border_color(mf, lv_color_mix(CYAN, LINE, 110), 0);
    if (!rMap && reach)
        rMap.reset(new ReachMap(model, hoptics::TileMap::second()));
    frameRing(mf);
    if (rMap) {
        ReachMap::Look k;
        k.name = fBody, k.small = fSmall, k.r = px(6), k.big = true;
        lv_obj_t *m = rMap->create(mf, app, mw - 2 * b, mh - 2 * b, k);
        act(m, P, [this] {
            if (!lv_indev_active()) { // OK from the keys: the arrows move the map now
                rMapKeys = true;
                reachSay("Arrows move the map, PgUp and PgDn zoom, TAB the next stop, ESC lets go");
            } else if (rMoved <= px(5))
                reachMapClick();
        });
        lv_obj_add_event_cb(
            m,
            [](lv_event_t *e) {
                Dashboard *d = (Dashboard *)lv_event_get_user_data(e);
                const lv_event_code_t code = lv_event_get_code(e);
                if (code == LV_EVENT_PRESSED)
                    d->rMoved = 0;
                if (code != LV_EVENT_PRESSING)
                    return;
                lv_indev_t *in = lv_indev_active();
                lv_point_t v = {0, 0};
                if (in)
                    lv_indev_get_vect(in, &v);
                d->rMoved = std::min(100000, d->rMoved + std::abs((int)v.x) + std::abs((int)v.y));
                if (d->rMoved > d->px(5))
                    d->rFit = false, d->rMap->pan(-v.x, -v.y);
            },
            LV_EVENT_ALL, this);
    }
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
    zbtn(LV_SYMBOL_PLUS, [this] { if (rMap) rFit = false, rMap->zoom(1); });
    zbtn(LV_SYMBOL_MINUS, [this] { if (rMap) rFit = false, rMap->zoom(-1); });
    zbtn("Fit", [this] { reachStop(-1); });
    auto panel = [&](int x, int y, int w, int h) {
        lv_obj_t *o = plain(mf, px(x), px(y), w == LV_SIZE_CONTENT ? w : px(w), px(h));
        lv_obj_set_style_bg_color(o, CARD, 0);
        lv_obj_set_style_bg_opa(o, 235, 0);
        lv_obj_set_style_radius(o, px(7), 0);
        lv_obj_set_style_border_width(o, b, 0);
        lv_obj_set_style_border_color(o, LINE, 0);
        return o;
    };
    // what the colours and shapes mean
    lv_obj_t *lg = panel(8, 8, LV_SIZE_CONTENT, 20);
    lv_obj_remove_flag(lg, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_pad_hor(lg, px(8), 0);
    lv_obj_set_flex_flow(lg, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(lg, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(lg, px(4), 0);
    auto dot = [&](lv_obj_t *p) {
        lv_obj_t *o = plain(p, 0, 0, px(9), px(9));
        lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
        return o;
    };
    static const char *const kLegend[] = {"1 hop", "2", "3", "4 or more", "not sure which repeater", "observer"};
    for (int i = 0; i < 6; i++) {
        mark(dot(lg), i == 5 ? PINK : i == 4 ? MUTED : hopColor(i + 1), i == 5, i == 4);
        lv_obj_t *l = lv_label_create(lg);
        lv_obj_set_style_text_font(l, fSmall, 0);
        lv_obj_set_style_text_color(l, TEXT, 0);
        lv_obj_set_style_pad_right(l, i < 5 ? px(5) : 0, 0);
        lv_label_set_text(l, kLegend[i]);
    }
    // the stop chosen, bottom left: what is known of it, and the way there
    rCard = panel(8, 356, 440, 72);
    lv_obj_set_style_pad_all(rCard, px(7), 0);
    rCardT = mk(rCard, fBody, TEXT, 0, -px(3), px(392));
    rCardS = mk(rCard, fSmall, TEXT, 0, px(15), px(424));
    rCardR = mk(rCard, fSmall, MUTED, 0, px(29), px(424), 2);
    lv_obj_t *cx = plain(rCard, 0, 0, px(24), px(22));
    lv_obj_align(cx, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_remove_flag(cx, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(button(cx, LV_SYMBOL_CLOSE, MUTED, P, [this] { reachStop(-1); }));

    // the actions, and beside them who is being asked
    lv_obj_t *bar = plain(rBody, px(12), px(492), px(330), px(38));
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar, px(6), 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    auto abtn = [&](const char *t, lv_color_t c, int grow, std::function<void()> f) {
        lv_obj_t *o = button(bar, t, c, P, std::move(f));
        lv_obj_set_height(o, px(32));
        lv_obj_set_flex_grow(o, grow);
        lv_obj_set_style_pad_hor(o, px(2), 0);
        lv_obj_center(lv_obj_get_child(o, 0));
        return o;
    };
    abtn(LV_SYMBOL_WIFI "  Test this radio", CYAN, 14, [this] { reachTestOpen(true); });
    rAsk = abtn(LV_SYMBOL_REFRESH "  Refresh", TEXT, 10, [this] {
        const Reach::Sent *s = reachSent();
        if (!s || !reach)
            return;
        if (reach->asking())
            return reachSay("Still asking " + reach->serverName() + ". Try again in a moment.");
        if (!s->known)
            return reachSay("Nobody was heard passing this one on, so there's nothing to look it up by.", true);
        rAskAt = lv_tick_get();
        reach->ask(s->no, true);
    });
    rPlay = abtn(LV_SYMBOL_PLAY "  Play", TEXT, 8, [this] {
        if (rMap)
            rMap->play();
    });
    rServer = mk(rBody, fSmall, MUTED, px(352), px(498), px(308), 2);

    // what this radio sent
    auto row = [&](lv_obj_t *c, int i, bool withDot, ReachRow &r) {
        const int rh = px(33), x = withDot ? px(18) : px(4);
        r.row = plain(c, -px(4), px(18) + i * rh, px(268), rh - px(2));
        lv_obj_set_style_radius(r.row, px(6), 0);
        lv_obj_set_style_border_width(r.row, b, LV_STATE_CHECKED);
        lv_obj_set_style_border_color(r.row, CYAN, LV_STATE_CHECKED);
        if (withDot)
            r.dot = dot(r.row), lv_obj_set_pos(r.dot, px(4), px(5));
        r.name = mk(r.row, fBody, TEXT, x, 0, px(264) - x);
        r.sub = mk(r.row, fSmall, MUTED, x, px(16), withDot ? px(264) - x : px(194));
        if (!withDot) {
            r.at = mk(r.row, fSmall, MUTED, px(200), px(16), px(64));
            lv_obj_set_style_text_align(r.at, LV_TEXT_ALIGN_RIGHT, 0);
        }
    };
    auto more = [&](lv_obj_t *c) {
        lv_obj_t *l = mk(c, fSmall, MUTED, px(180), px(1), px(80));
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
        return l;
    };
    rLogCard = card(rBody, 672, 50, 276, 200, "SENT BY THIS RADIO", CYAN);
    for (int i = 0; i < kReachRows; i++) {
        row(rLogCard, i, false, rLog[(size_t)i]);
        act(rLog[(size_t)i].row, P, [this, i] {
            if (reach && (size_t)(rLog0 + i) < reach->log().size())
                reachPick(reach->log()[(size_t)(rLog0 + i)].no);
        });
    }
    rLogMore = more(rLogCard);
    rLogNote = mk(rLogCard, fBody, MUTED, 0, px(26), px(258), 6);
    set(rLogNote, "Nothing sent yet since Hoptics started. Send a message or an advert, or test this radio, and its trip shows here.");
    // who got the chosen one
    rStopCard = card(rBody, 672, 258, 276, 272, "", GREEN);
    rStopT = lv_obj_get_child(rStopCard, 1);
    for (int i = 0; i < kReachStops; i++) {
        row(rStopCard, i, true, rStops[(size_t)i]);
        act(rStops[(size_t)i].row, P, [this, i] { reachStop(rStop0 + i); });
    }
    rStopMore = more(rStopCard);
    rStopNote = mk(rStopCard, fSmall, MUTED, 0, px(222), px(258), 3);

    // the test takes both cards' place
    rTestCard = card(rBody, 672, 50, 276, 480, "DOES THE MESH HEAR THIS RADIO?", CYAN);
    lv_obj_t *col = plain(rTestCard, 0, px(20), px(260), px(480 - 16 - 20 - 40));
    lv_obj_remove_flag(col, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(col, px(7), 0);
    for (int i = 0; i < 4; i++) { // the heading, the figures, the last time, the tips
        lv_obj_t *l = rTestL[i] = mk(col, i < 2 ? fBody : fSmall, TEXT, 0, 0, LV_PCT(100));
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_height(l, LV_SIZE_CONTENT);
    }
    lv_obj_t *tb = plain(rTestCard, 0, px(480 - 16 - 32), px(260), px(32));
    lv_obj_set_flex_flow(tb, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(tb, px(6), 0);
    lv_obj_remove_flag(tb, LV_OBJ_FLAG_CLICKABLE);
    rTestB[0] = button(tb, "", CYAN, P, [this] {
        if (!reach)
            return;
        if (running(reach->test()))
            reach->stopTest(), reachTestOpen(false);
        else if (!(reach->test().state == Reach::Test::DONE && !reach->test().self ? reach->startTest(reach->test().key, reach->test().name) : reach->startTest()))
            reachSay("The radio isn't connected", true);
        renderReach(true);
    });
    rTestB[1] = button(tb, "Close", TEXT, P, [this] { reachTestOpen(false); });
    for (lv_obj_t *o : {rTestB[0], rTestB[1]}) {
        lv_obj_set_flex_grow(o, o == rTestB[0] ? 2 : 1);
        lv_obj_set_height(o, px(30));
        lv_obj_center(lv_obj_get_child(o, 0));
    }
    // what an action came to, across the map for a few seconds
    rNote = mk(rBody, fBody, TEXT, px(20), px(82), px(588)); // (clear of the zoom buttons)
    lv_obj_set_style_text_align(rNote, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_bg_color(rNote, lv_color_hex(0x16222E), 0);
    lv_obj_set_style_bg_opa(rNote, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_ver(rNote, px(3), 0);
    dashLines(rNote);
    see(rNote, false), see(rCard, false);
}

// a stop's mark, as the map draws it: round a repeater, square an observer, hollow a guess
void Dashboard::mark(lv_obj_t *o, lv_color_t c, bool square, bool hollow)
{
    lv_obj_set_style_radius(o, square ? 2 : LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, hollow ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(o, c, 0);
    lv_obj_set_style_border_width(o, std::max(2, px(2)), 0);
}

void Dashboard::reachSay(const std::string &t, bool warn)
{
    if (!rNote)
        return;
    set(rNote, t);
    colour(rNote, warn ? AMBER : TEXT);
    see(rNote, true);
    rNoteAt = lv_tick_get() | 1;
}

const Reach::Sent *Dashboard::reachSent() const
{
    if (!reach)
        return nullptr;
    const Reach::Sent *s = rNo ? reach->byNo(rNo) : nullptr; // (an old one leaves the log)
    return s || reach->log().empty() ? s : &reach->log().front();
}

void Dashboard::reachPick(uint32_t no)
{
    rNo = no, rShown = 0;
    renderReach(true);
}

void Dashboard::reachStop(int i)
{
    if (!rMap)
        return;
    if (i >= 0 && i < rMap->stops()) {
        rFit = false;
        rMap->show(i);
        double la, lo;
        if (rMap->at((int)lv_obj_get_width(rMap->obj()) / 2, (int)lv_obj_get_height(rMap->obj()) / 2 + px(22), la, lo))
            rMap->centre(la, lo); // a little up, clear of its card
        rStop0 = std::max(i - kReachStops + 1, std::min(rStop0, i)); // its row in view
        if (!rMap->stopAt(i).ok)
            reachSay("Its position isn't known, so it isn't on the map");
    } else {
        rFit = true;
        rMap->select(-1), rMap->fit();
    }
    renderReach(true);
}

void Dashboard::reachMapClick()
{
    lv_area_t a;
    lv_obj_get_coords(rMap->obj(), &a);
    const int x = ptX - a.x1, y = ptY - a.y1;
    double la, lo, la2, lo2;
    if (!rMap->at(x, y, la, lo) || !rMap->at(x + px(11), y, la2, lo2))
        return;
    const Spot here = Spot::of(la, lo);
    double best = kmApart(here, Spot::of(la2, lo2)); // a finger's width round the point
    int hit = -1;
    for (int i = 0; i < rMap->stops(); i++) {
        const double km = kmApart(here, rMap->stopAt(i));
        if (km >= 0 && km <= best)
            best = km, hit = i;
    }
    rMap->select(hit); // (the view stays where the hand put it)
    if (hit >= 0)
        rFit = false, rStop0 = std::max(hit - kReachStops + 1, std::min(rStop0, hit));
    renderReach(true);
}

void Dashboard::reachTestOpen(bool on)
{
    rTest = on;
    renderReach(true);
    if (keys && page == P_REACH)
        focus(on ? rTestB[0] : rLog[0].row && lv_obj_is_visible(rLog[0].row) ? rLog[0].row : rMap ? rMap->obj() : nullptr);
}

bool Dashboard::reachKey(Key k)
{
    if (!reach || !rMap)
        return false;
    if (!rMapKeys || focused != rMap->obj()) {
        rMapKeys = false;
        const auto on = [&](const auto &rows) { return focused && std::any_of(rows.begin(), rows.end(), [&](const ReachRow &r) { return r.row == focused; }); };
        const bool stops = on(rStops);
        switch (k) {
        case K_UP:
        case K_DOWN:
            if (const int d = listEdge(k, rLog[0].row, rLog[kReachRows - 1].row, rLog0, kReachRows, (int)reach->log().size())) {
                rLog0 += d;
                break;
            }
            if (const int d = listEdge(k, rStops[0].row, rStops[kReachStops - 1].row, rStop0, kReachStops, rMap->stops())) {
                rStop0 += d;
                break;
            }
            return false;
        case K_PGUP:
        case K_PGDN: // (renderReach keeps them in range)
            (stops ? rStop0 : rLog0) += (k == K_PGDN ? 1 : -1) * (stops ? kReachStops : kReachRows);
            break;
        case K_BACK:
            if (rTest)
                return reachTestOpen(false), true;
            if (rMap->selected() < 0)
                return false;
            return reachStop(-1), true;
        default: return false;
        }
        renderReach(true);
        return true;
    }
    const int s = px(40);
    rFit = rFit && (k == K_TAB || k == K_BACK || k == K_OK);
    switch (k) {
    case K_LEFT: rMap->pan(-s, 0); return true;
    case K_RIGHT: rMap->pan(s, 0); return true;
    case K_UP: rMap->pan(0, -s); return true;
    case K_DOWN: rMap->pan(0, s); return true;
    case K_PGUP: rMap->zoom(1); return true;
    case K_PGDN: rMap->zoom(-1); return true;
    case K_TAB:
        if (rMap->stops())
            reachStop((rMap->selected() + 1) % rMap->stops());
        return true;
    case K_BACK:
        rMapKeys = false;
        renderReach(true);
        return true;
    default: return false;
    }
}

void Dashboard::reachWheel(int clicks)
{
    if (!rMap || !rMap->obj())
        return;
    lv_area_t a;
    lv_obj_get_coords(rMap->obj(), &a);
    if (ptX >= a.x1 && ptX <= a.x2 && ptY >= a.y1 && ptY <= a.y2) {
        rFit = false;
        return rMap->zoom(clicks > 0 ? 1 : -1, ptX - a.x1, ptY - a.y1);
    }
    (ptY < px(254) ? rLog0 : rStop0) -= clicks;
    renderReach(true);
}

void Dashboard::reachTick(uint32_t ms)
{
    const uint32_t t = lv_tick_get();
    if (rNoteAt && (int32_t)(t - rNoteAt) > 4000) {
        rNoteAt = 0;
        see(rNote, false);
    }
    if (page != P_REACH || !reach || !rMap)
        return;
    rMap->tick(ms);
    const Reach::Sent *s = reachSent();
    const bool testing = running(reach->test());
    // the server is asked for the packet on the map: once, and again while it is still travelling. One question at a time,
    // and none of ours while a test is asking its own
    if (s && s->known && !testing && !reach->asking() && !reach->server().empty()) {
        const bool young = model.now() >= s->t && model.now() - s->t < 120;
        const bool first = !s->asked && s->error.empty();
        if (first || (young && t - rAskAt > 15000)) {
            rAskNo = s->no, rAskAt = t;
            reach->ask(s->no, true);
        }
    }
    const uint32_t since = t - rAt;
    if ((since >= 300 && reach->version() != rVer) || since >= (testing ? 1000u : 10000u)) // (the ages, and a test's countdown)
        renderReach(true);
}

std::string Dashboard::reachSummary(const Reach::Sent &s, const Trip &t) const
{
    std::string r = join(t.hops.empty() ? "" : count(t.hops.size(), "repeater"), t.watchers.empty() ? "" : count(t.watchers.size(), "observer"));
    if (r.empty())
        return !s.flood ? "sent by a set route" : model.now() >= s.t && model.now() - s.t < 15 ? "listening..." : "nobody heard yet";
    return t.farKm >= 0 ? r + ", " + hx::App::dist(t.farKm) : r;
}

void Dashboard::renderReach(bool force)
{
    if (!force || !rBody)
        return;
    see(rEmpty, !reach), see(rBody, reach != nullptr);
    if (!reach || !rMap)
        return;
    const bool fresh = rVer != reach->version();
    rVer = reach->version(), rAt = lv_tick_get();
    const Reach::Test &test = reach->test();
    // a test, whichever screen started it: its card opens, and its advert goes on the map
    if (running(test) && !rTesting)
        rTest = true, rTestNo = 0;
    if (!running(test) && rTesting && test.state == Reach::Test::IDLE)
        rTest = false; // stopped
    rTesting = running(test);
    const Reach::Sent *ts = reach->testSent();
    if (rTest && ts && ts->no != rTestNo)
        rTestNo = rNo = ts->no;

    // ---- the map ----
    const Reach::Sent *s = reachSent();
    if (s && rNo && s->no != rNo)
        rNo = 0; // it left the log
    const uint32_t no = s ? s->no : 0;
    const bool other = s && s == ts && !test.self; // another radio's advert
    const Spot from = other ? s->info.origin.at : reach->here();
    if (fresh || no != rShown || !rMap->fitted()) {
        rMap->set(s ? reach->trip(*s) : Trip(), from, other ? ins::screenName(test.name, 31) : "You");
        if (no != rShown) {
            rMap->select(-1);
            rFit = true, rStop0 = 0;
            if (!rNo)
                rLog0 = 0; // the newest: at the top
            if (s)
                rMap->play();
        }
        if (rFit)
            rMap->fit();
        rShown = no;
    }
    const Trip &t = rMap->shown();
    const int nw = (int)t.watchers.size(), stops = rMap->stops(), sel = rMap->selected();
    const Spot here = reach->here();
    auto stopName = [&](int i) { return i < nw ? ins::screenName(t.watchers[(size_t)i].name, 40) : hopTitle(t.hops[(size_t)(i - nw)]); };
    auto stopText = [&](int i) {
        if (i < nw) {
            const Watcher &w = t.watchers[(size_t)i];
            std::string r = w.direct ? "heard you directly" : count(w.path.size(), "hop");
            char b[24];
            snprintf(b, sizeof(b), "SNR %.1f dB", w.snr);
            return join(join(r, w.hasSnr ? b : ""), w.at.ok && here.ok ? reachWhere(here, w.at) : w.at.ok ? "" : "no position");
        }
        const Hop &h = t.hops[(size_t)(i - nw)];
        return join(join(h.guess ? "maybe" : "", "hop " + std::to_string(h.d)), h.at.ok && here.ok ? reachWhere(here, h.at) : h.at.ok ? "" : "no position");
    };
    lv_obj_set_style_border_color(rFrame, rMapKeys && focused == rMap->obj() ? CYAN : lv_color_mix(CYAN, LINE, 110), 0);

    // ---- the log ----
    const int n = (int)reach->log().size();
    rLog0 = std::max(0, std::min(rLog0, n - kReachRows));
    rStop0 = std::max(0, std::min(rStop0, stops - kReachStops));
    char b[96];
    for (int i = 0; i < kReachRows; i++) {
        ReachRow &r = rLog[(size_t)i];
        see(r.row, rLog0 + i < n);
        if (rLog0 + i >= n)
            continue;
        const Reach::Sent &x = reach->log()[(size_t)(rLog0 + i)];
        const Trip xt = x.no == no ? t : reach->trip(x);
        set(r.name, sentName(x));
        set(r.sub, reachSummary(x, xt));
        colour(r.sub, xt.hops.size() >= 3 ? GREEN : xt.hops.empty() && xt.watchers.empty() ? MUTED : TEXT);
        set(r.at, ago(model.now(), x.t));
        state(r.row, LV_STATE_CHECKED, x.no == no);
    }
    snprintf(b, sizeof(b), n > kReachRows ? "%d-%d of %d" : "", rLog0 + 1, rLog0 + kReachRows, n);
    set(rLogMore, b);
    see(rLogNote, !n);
    see(rLogCard, !rTest), see(rStopCard, !rTest), see(rTestCard, rTest);

    // ---- who got it ----
    set(rStopT, !s ? "WHO GOT IT" : stops ? "WHO GOT IT: " + std::to_string(stops) : "WHO GOT IT: NOBODY YET");
    for (int i = 0; i < kReachStops; i++) {
        ReachRow &r = rStops[(size_t)i];
        const int k = rStop0 + i;
        see(r.row, k < stops);
        if (k >= stops)
            continue;
        const bool w = k < nw;
        mark(r.dot, w ? PINK : hopColor(t.hops[(size_t)(k - nw)].d), w, !w && t.hops[(size_t)(k - nw)].guess);
        set(r.name, stopName(k));
        set(r.sub, stopText(k));
        state(r.row, LV_STATE_CHECKED, k == sel);
    }
    snprintf(b, sizeof(b), stops > kReachStops ? "%d-%d of %d" : "", rStop0 + 1, rStop0 + kReachStops, stops);
    set(rStopMore, b);
    std::string note;
    if (!s)
        note = "The repeaters and observers that get what you send show here.";
    else if (reach->askingFor(no))
        note = "Asking " + reach->serverName() + "...";
    else if (!s->error.empty())
        note = s->error;
    else if (!stops)
        note = !s->flood ? "It went along a set route, so nobody it passed is named." : "Nobody was heard passing it on yet.";
    else if (s->copies)
        note = "This radio heard it passed on " + count(s->copies, "time") + ".";
    if (s && stops && s->error.empty() && !reach->askingFor(no)) { // how deep it went, and the farthest that is sure to have it
        std::string who;
        double far = 0;
        Spot farAt;
        for (int i = 0; i < stops; i++)
            if (i < nw || !t.hops[(size_t)(i - nw)].guess)
                if (const double km = kmApart(from, rMap->stopAt(i)); km > far)
                    far = km, farAt = rMap->stopAt(i), who = stopName(i);
        note += (note.empty() ? "" : " ") + std::string("It went ") + count((size_t)std::max(1, t.depth), "hop") + " deep" +
                (who.empty() ? "." : ", farthest to " + who + ", " + reachWhere(from, farAt) + ".");
    }
    if (s && !here.ok)
        note += (note.empty() ? "" : " ") + std::string("This radio's position isn't known, so there are no distances.");
    set(rStopNote, note);
    colour(rStopNote, s && !s->error.empty() && !reach->askingFor(no) ? AMBER : MUTED);
    lv_obj_set_y(rStopNote, stops ? px(222) : px(26));

    // ---- the stop chosen ----
    see(rCard, sel >= 0);
    if (sel >= 0) {
        set(rCardT, stopName(sel));
        colour(rCardT, sel < nw ? PINK : hopColor(t.hops[(size_t)(sel - nw)].d));
        // more of it than its row has room for: a repeater's code and how far the hop to it was, an observer's region and
        // how much weaker its copy could have been
        std::vector<int> way; // the hops there, in order
        if (sel < nw) {
            for (const std::string &c : t.watchers[(size_t)sel].path)
                way.push_back(t.hop(c));
        } else
            for (int h = sel - nw; h >= 0 && way.size() < 64; h = t.hops[(size_t)h].up)
                way.insert(way.begin(), h);
        // how long the way is: only when every place on it is known
        double km = 0, leg = -1;
        Spot prev = from;
        for (size_t i = 0; i < way.size() + (sel < nw ? 1 : 0); i++) {
            const bool hop = i < way.size();
            const Spot at = !hop ? t.watchers[(size_t)sel].at : way[i] >= 0 && (size_t)way[i] < t.hops.size() ? t.hops[(size_t)way[i]].at : Spot();
            leg = kmApart(prev, at);
            km = leg < 0 || km < 0 ? -1 : km + leg;
            prev = at;
        }
        std::string more;
        if (sel < nw) {
            const Watcher &w = t.watchers[(size_t)sel];
            more = ins::screenName(w.region, 24);
            const double spare = w.snr - snrLimit(model.radio().sf);
            if (w.hasSnr) {
                snprintf(b, sizeof(b), spare >= 0 ? "%.0f dB to spare" : "at the very edge", spare);
                more = join(more, b);
            }
        } else if (const Hop &h = t.hops[(size_t)(sel - nw)]; !h.name.empty())
            more = "code " + h.code;
        if (way.size() + (sel < nw ? 1 : 0) > 1 && leg >= 0)
            more = join(more, hx::App::dist(leg) + " from the one before");
        set(rCardS, join(stopText(sel), more));
        std::string r = "The way there" + (km > 0 ? ", " + hx::App::dist(km) : std::string()) + ": " + (other ? ins::screenName(test.name, 31) : "You"); // a long one keeps its ends
        for (size_t i = 0; i < way.size(); i++) {
            if (way.size() > 6 && i == 3)
                r += " > (" + std::to_string(way.size() - 6) + " more)", i = way.size() - 3;
            if (way[i] >= 0 && (size_t)way[i] < t.hops.size())
                r += " > " + hopTitle(t.hops[(size_t)way[i]]);
        }
        set(rCardR, sel < nw ? r + " > " + stopName(sel) : r);
    }

    // ---- the buttons, and the server ----
    const std::string server = reach->serverName();
    state(rAsk, LV_STATE_DISABLED, !s || server.empty());
    state(rPlay, LV_STATE_DISABLED, !stops);
    set(rServer, server.empty() ? "No server is set: only repeaters this radio can hear show here. Picking one: ctrl+E on the Zero, then V."
                                : "Server: " + ins::screenName(server, 60) + ". To change it, trace a route or test another radio: ctrl+E on the Zero.");

    if (rTest)
        renderReachTest();
    if (keys && page == P_REACH && focused && !lv_obj_is_visible(focused)) // what was highlighted is gone: never keys on nothing
        focus(rTest ? rTestB[0] : rMap->obj());
}

void Dashboard::renderReachTest()
{
    const Reach::Test &t = reach->test();
    const Reach::Sent *s = reach->testSent();
    const Trip tr = s ? reach->trip(*s) : Trip();
    std::string l[4];
    lv_color_t head = CYAN, last = MUTED;
    const auto figures = [&] {
        std::string r = "Heard it directly: " + std::to_string(tr.direct()) + "\nRepeaters: " + std::to_string(tr.hops.size());
        if (!tr.watchers.empty())
            r += "\nObservers: " + std::to_string(tr.watchers.size());
        return tr.farKm >= 0 ? r + "\nFarthest: " + hx::App::dist(tr.farKm) : r;
    };
    if (t.state == Reach::Test::IDLE) {
        l[0] = "Not tested yet";
        l[1] = "This sends one flood advert, which repeaters pass across the mesh. Then it follows it for up to two minutes: who heard this radio, how far it went, and what to try if it didn't.";
        if (!reach->past().empty()) {
            const Reach::Past &p = reach->past().front();
            l[0] = "Ready";
            l[2] = "Last test, " + ago(model.now(), p.t) + ": " + ins::screenName(p.name, 31) + ", heard directly by " + std::to_string(p.direct) + ", " + count((size_t)std::max(0, p.repeats), "repeater") + ".";
        }
    } else if (running(t)) {
        const bool heard = t.state == Reach::Test::HEARD;
        l[0] = t.state == Reach::Test::READY ? "Getting ready..." : heard ? "Heard! Collecting the rest..." : t.self ? "Advert sent. Listening..." : "Now make it send a flood advert.";
        head = heard ? GREEN : CYAN;
        const int left = (int)std::max<int32_t>(0, (int32_t)(t.until - lv_tick_get())) / 1000;
        l[1] = "Testing " + ins::screenName(t.name, 31) + "\n" + (tr.hops.empty() && tr.watchers.empty() ? "Nobody yet." : figures());
        l[2] = "Up to " + std::to_string(left) + " s more";
        l[3] = t.note;
    } else {
        const Verdict v = reach->verdict(model.radio().sf);
        head = v.tone == Verdict::GOOD ? GREEN : v.tone == Verdict::WARN ? AMBER : RED;
        l[0] = v.title;
        l[1] = "Tested " + ins::screenName(t.name, 31) + (v.tested ? "\n" + figures() : "");
        if (const Reach::Past *b = v.tested ? reach->before() : nullptr) {
            const int d = tr.direct() - b->direct;
            last = d > 0 ? GREEN : d < 0 ? AMBER : MUTED;
            l[2] = "The test before (" + ago(model.now(), b->t) + "): " + std::to_string(b->direct) + " heard it directly" + (d > 0 ? ", so this is better." : d < 0 ? ", so this is worse." : ", the same.");
        }
        for (const std::string &tip : v.tips)
            l[3] += (l[3].empty() ? "" : "\n\n") + onZero(tip);
    }
    for (int i = 0; i < 4; i++)
        set(rTestL[i], l[i]), see(rTestL[i], !l[i].empty());
    colour(rTestL[0], head), colour(rTestL[2], last);
    set(lv_obj_get_child(rTestB[0], 0), running(t) ? "Stop" : t.state == Reach::Test::DONE ? "Test again" : "Start the test");
}

std::string Dashboard::reachTextForTest() const
{
    std::string t;
    auto add = [&](lv_obj_t *l) {
        if (l && lv_obj_is_visible(l))
            t += std::string(lv_label_get_text(l)) + "\n";
    };
    for (lv_obj_t *l : {rEmpty, rLogNote, rLogMore, rStopT, rStopMore, rStopNote, rCardT, rCardS, rCardR, rServer, rNote, rTestL[0], rTestL[1], rTestL[2], rTestL[3]})
        add(l);
    for (const ReachRow &r : rLog)
        add(r.name), add(r.sub);
    for (const ReachRow &r : rStops)
        add(r.name), add(r.sub);
    return t;
}
} // namespace hz
