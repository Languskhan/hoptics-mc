// Hoptics Zero: the Reach page (zero_reachpage.h). MIT licence, see LICENSE.
#include "zero_reachpage.h"
#include "zero_model.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace hz
{
using namespace page;
namespace
{
const lv_color_t PINK = lv_color_hex(0xF472B6);
std::string count(int n, const char *what) { return std::to_string(n) + " " + what + (n == 1 ? "" : "s"); }
std::string ago(uint32_t now, uint32_t then)
{
    const uint32_t s = now > then ? now - then : 0;
    return s < 60 ? "now" : s < 3600 ? std::to_string(s / 60) + " min" : s < 86400 ? std::to_string(s / 3600) + " h" : std::to_string(s / 86400) + " d";
}
std::string db(double v)
{
    char b[24];
    snprintf(b, sizeof(b), "%.1f dB", v);
    return b;
}
std::string hexKey(const uint8_t *k, size_t n, bool up)
{
    std::string s;
    char b[3];
    for (size_t i = 0; i < n; i++)
        snprintf(b, sizeof(b), up ? "%02X" : "%02x", k[i]), s += b;
    return s;
}
bool isMc(const hx::Contact &c) { return !(c.key[0] == 'M' && c.key[1] == 'T'); }
} // namespace

const Reach::Sent *ReachPage::sent() const { return ofTest ? reach.testSent() : reach.byNo(no); }

void ReachPage::show()
{
    if (root)
        return;
    app.selectTab(hx::App::T_HOME); // the page behind it draws nothing, and the Map tab lets go of the tiles
    W = lv_display_get_horizontal_resolution(lv_obj_get_display(app.root()));
    H = lv_display_get_vertical_resolution(lv_obj_get_display(app.root()));
    mapH = H - kTop - kFoot;
    root = box(app.root(), 0, 0, W, H, BG);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb( // it goes with the screens when they are built again (another theme)
        root, [](lv_event_t *e) { ((ReachPage *)lv_event_get_user_data(e))->root = nullptr; }, LV_EVENT_DELETE, this);
    lv_obj_t *t = box(root, 0, 0, W, kTop, BAR);
    top = words(t, F12, TEXT, 8, 4, W * 6 / 10 - 8, "");
    topR = words(t, F12, MUTED, W * 6 / 10, 4, W * 4 / 10 - 8, "", true);
    MapPane::Look k;
    k.name = F10, k.small = F10, k.r = 4, k.hint = "zoom: I in, U out";
    lv_obj_set_pos(map.create(root, &app, W, mapH, k), 0, kTop);
    panel = box(root, 0, kTop, W, mapH, BG);
    lv_obj_t *f = bar = box(root, 0, H - kFoot, W, kFoot, BAR);
    lv_obj_set_style_border_side(f, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(f, 1, 0);
    lv_obj_set_style_border_color(f, LINE, 0);
    line1 = words(f, F12, TEXT, 8, 5, W / 2, "");
    line1R = words(f, F12, MUTED, W / 2, 5, W / 2 - 8, "", true);
    line2 = words(f, F12, MUTED, 8, 24, W - 12, "");
    lv_label_set_recolor(line2, true);
}

void ReachPage::open()
{
    show();
    at = 0;
    go(LOG);
}

bool ReachPage::openChat(uint32_t id)
{
    const Reach::Sent *s = reach.byChatId(id);
    if (!s)
        return false;
    const uint32_t n = s->no;
    show();
    ofTest = false;
    openTrip(n);
    return true;
}

void ReachPage::close()
{
    if (root)
        lv_obj_delete(root); // its delete event clears root
    items.clear(), input.clear();
    map.set(Trip(), Spot(), "");
}

void ReachPage::go(Mode m)
{
    if (m != mode)
        at = 0;
    mode = m;
    draw();
}

void ReachPage::openTrip(uint32_t n)
{
    no = n;
    map.select(-1);
    fitAgain = true;
    askAt = lv_tick_get();
    if (!ofTest)
        reach.ask(no);
    refresh();
    go(TRIP);
    map.play();
}

void ReachPage::refresh()
{
    const Reach::Sent *s = sent();
    if (!s)
        return;
    const bool mine = !(ofTest && !reach.test().self);
    Spot from = reach.here();
    if (!mine)
        from = s->info.origin.at;
    map.set(reach.trip(*s), from, mine ? "You" : reach.test().name);
    if (fitAgain)
        map.fit();
}

std::string ReachPage::summary(const Reach::Sent &s, const Trip &t) const
{
    std::string r;
    if (!t.hops.empty())
        r = count((int)t.hops.size(), "repeater");
    if (!t.watchers.empty())
        r += (r.empty() ? "" : ", ") + count((int)t.watchers.size(), "observer");
    if (r.empty())
        return !s.flood ? "sent by a set route" : model.now() - s.t < 15 && model.now() >= s.t ? "listening..." : "nobody heard yet";
    if (t.farKm >= 0)
        r += ", " + hx::App::dist(t.farKm);
    return r;
}

std::string ReachPage::stopText(int i) const
{
    const Trip &t = map.shown();
    const int n = (int)t.watchers.size();
    if (i < 0 || i >= map.stops())
        return "";
    if (i < n) {
        const Watcher &w = t.watchers[(size_t)i];
        std::string r = w.direct ? "direct" : count((int)w.path.size(), "hop");
        if (w.hasSnr)
            r += "  " + db(w.snr);
        if (w.km >= 0)
            r += "  " + hx::App::dist(w.km);
        return r;
    }
    const Hop &h = t.hops[(size_t)(i - n)];
    const std::string wh = h.at.ok && reach.here().ok ? reachWhere(reach.here(), h.at) : "no position";
    return std::string(h.guess ? "maybe  " : "") + "hop " + std::to_string(h.d) + "  " + wh;
}

void ReachPage::layout(int fh)
{
    lv_obj_set_pos(bar, 0, H - fh);
    lv_obj_set_height(bar, fh);
    lv_obj_set_y(line2, fh == kFoot ? 24 : 3);
    lv_obj_set_flag(line1, LV_OBJ_FLAG_HIDDEN, fh != kFoot);
    lv_obj_set_flag(line1R, LV_OBJ_FLAG_HIDDEN, fh != kFoot);
    listH = H - kTop - fh;
    lv_obj_set_height(panel, listH);
}

void ReachPage::foot(const std::string &l, lv_color_t lc, const std::string &r, const char *k)
{
    const int rw = std::min(W * 2 / 3, width(F12, r) + 4), lw = W - 16 - rw - (r.empty() ? 0 : 6); // the right side is the figures: never cut first
    lv_obj_set_width(line1, lw);
    lv_obj_set_pos(line1R, W - 8 - rw, 5);
    lv_obj_set_width(line1R, rw);
    put(line1, l, lc);
    put(line1R, r, MUTED);
    lv_label_set_text(line2, k);
}

void ReachPage::draw()
{
    if (!root)
        return;
    drawnVer = reach.version(), drawnAt = lv_tick_get();
    items.clear(), keys.clear();
    lv_obj_clean(panel);
    const Reach::Sent *shown = mode == STOPS ? sent() : nullptr;
    const bool one = mode == LOG || mode == WHO || mode == LINKS || mode == SERVER || (mode == STOPS && !(shown && !shown->error.empty()));
    layout(one ? 21 : kFoot);
    lv_obj_set_flag(panel, LV_OBJ_FLAG_HIDDEN, mode == TRIP);
    auto add = [&](const std::string &t, const std::string &r, lv_color_t c, int id) { items.push_back({t, r, c, id}); };
    auto menu = [&](const char *title, lv_color_t c, const char *empty) {
        at = std::max(0, std::min(at, (int)items.size() - 1));
        list(panel, W, listH + kTop, title, c, items, at, 1, false, empty);
    };
    put(topR, reach.asking() ? "asking " + reach.serverName() + "..." : reach.server().empty() ? "this radio only" : reach.serverName(), reach.asking() ? CYAN : MUTED);
    switch (mode) {
    case LOG: {
        put(top, "Reach: where your packets go", TEXT);
        for (const Reach::Sent &s : reach.log()) {
            const Trip t = reach.trip(s);
            const int n = (int)(t.hops.size() + t.watchers.size());
            std::string what = s.kind == Reach::ADVERT ? "Advert" : (s.what.empty() ? "?" : s.what) + ": " + s.text;
            add(what, (n ? count((int)t.hops.size(), "rptr") : !s.flood ? "set route" : "-") + "  " + ago(model.now(), s.t),
                n ? (t.hops.size() >= 3 ? GREEN : TEXT) : MUTED, (int)s.no);
        }
        menu("Sent since Hoptics started, the last 60", CYAN, "Send a message or an advert and it shows here, with every repeater heard passing it on. T tests this radio now.");
        foot("", TEXT, "", "#22D3EE Enter# trip  #22D3EE T#est  #22D3EE W#ho hears me  Tra#22D3EE c#e  Ser#22D3EE v#er");
        break;
    }
    case TRIP: {
        const Reach::Sent *s = sent();
        if (!s) {
            mode = LOG;
            return draw();
        }
        put(top, s->kind == Reach::ADVERT ? (ofTest && !reach.test().self ? reach.test().name + "'s advert" : "Your advert") : s->what + ": " + s->text, TEXT);
        const Trip &t = map.shown();
        const int i = map.selected(), n = (int)t.watchers.size();
        if (i >= 0)
            foot(i < n ? t.watchers[(size_t)i].name : t.hops[(size_t)(i - n)].name.empty() ? t.hops[(size_t)(i - n)].code : t.hops[(size_t)(i - n)].name,
                 i < n ? PINK : hopColor(t.hops[(size_t)(i - n)].d), stopText(i), "#22D3EE Tab# next  #22D3EE P#lay  #22D3EE L#ist  #22D3EE A#ll  Esc: back");
        else {
            const bool ask = reach.askingFor(s->no);
            foot(summary(*s, t), t.hops.empty() && t.watchers.empty() ? AMBER : GREEN,
                 ask ? "asking..." : !s->error.empty() ? "no answer: R" : s->copies ? "heard back " + std::to_string(s->copies) + "x" : "",
                 reach.server().empty() ? "#22D3EE Tab# stops  #22D3EE P#lay  #22D3EE L#ist  #22D3EE V#: see farther" : "#22D3EE Tab# stops  #22D3EE P#lay  #22D3EE L#ist  #22D3EE R#efresh");
        }
        break;
    }
    case STOPS: {
        const Trip &t = map.shown();
        const int n = (int)t.watchers.size();
        put(top, "Who got it", TEXT);
        for (int i = 0; i < map.stops(); i++) {
            const bool w = i < n;
            const std::string nm = w ? t.watchers[(size_t)i].name : t.hops[(size_t)(i - n)].name.empty() ? "Unknown " + t.hops[(size_t)(i - n)].code : t.hops[(size_t)(i - n)].name;
            add(nm, stopText(i), w ? PINK : hopColor(t.hops[(size_t)(i - n)].d), i);
        }
        menu(n ? "Observers, then repeaters" : "Repeaters", CYAN, "Nobody was heard passing it on yet.");
        foot(shown ? shown->error : "", AMBER, "", "#22D3EE Enter# on the map    maybe = codes shared");
        break;
    }
    case TEST:
        put(top, "Reach test", TEXT);
        drawTest();
        break;
    case WHO: {
        put(top, "Test another radio", TEXT);
        hx::Contact c;
        for (size_t i = 0; i < model.contactCount(); i++) {
            if (!model.contactAt(i, c) || !isMc(c))
                continue;
            std::array<uint8_t, 6> k;
            memcpy(k.data(), c.key, 6);
            keys.push_back(k);
            add(c.name, c.type == hx::NodeType::Repeater ? "repeater" : c.type == hx::NodeType::Room ? "room" : "", TEXT, (int)keys.size() - 1);
        }
        menu("Pick it, then make it send a flood advert", CYAN, "No contacts yet: they arrive with their adverts.");
        foot("", TEXT, "", "#22D3EE Enter# start    Esc: back");
        break;
    }
    case LINKS: {
        put(top, "Who hears you", TEXT);
        const ReachAnswer &a = reach.links();
        if (reach.linksReady())
            for (size_t i = 0; i < a.links.size(); i++) {
                const auto &l = a.links[i];
                const double km = kmApart(reach.here(), l.who.at);
                add(l.who.name.empty() ? l.who.key : l.who.name, std::to_string(l.they) + " / " + std::to_string(l.we) + (km >= 0 ? "  " + hx::App::dist(km) : ""),
                    l.they ? GREEN : MUTED, (int)i);
            }
        menu(a.days ? ("It heard you / you heard it, " + std::to_string(a.days) + " days").c_str() : "From the server", CYAN,
             reach.server().empty() ? "This one needs a server: V picks one near you. (A reach test works without.)"
             : !reach.linksReady()  ? "Asking..."
             : !a.error.empty()     ? a.error.c_str()
                                    : "The server hasn't seen anybody hear this radio directly in that time.");
        foot("", TEXT, "", "#22D3EE R#efresh  Ser#22D3EE v#er  Esc: back");
        break;
    }
    case ROUTE: {
        put(top, "Trace a route", TEXT);
        const int n = reach.traceBytes();
        hx::Contact c;
        for (size_t i = 0; i < model.contactCount(); i++) {
            if (!model.contactAt(i, c) || !isMc(c) || c.type != hx::NodeType::Repeater)
                continue;
            std::array<uint8_t, 6> k;
            memcpy(k.data(), c.key, 6);
            keys.push_back(k);
            const std::string code = hexKey(c.key, (size_t)n, true);
            const auto it = std::find(route.begin(), route.end(), code);
            const std::string wh = reachWhere(reach.here(), Spot::of(c.lat / 1e6, c.lon / 1e6));
            add(c.name, it != route.end() ? "#" + std::to_string(it - route.begin() + 1) : wh, it != route.end() ? CYAN : TEXT, (int)keys.size() - 1);
        }
        menu("Repeaters in order, nearest to you first", CYAN, "No repeaters in the contacts yet.");
        std::string r = "You";
        for (const std::string &x : routeNames)
            r += " > " + x;
        foot(route.empty() ? "Enter adds one, up to 6" : r, route.empty() ? MUTED : CYAN, "", "#22D3EE T#race it  #22D3EE X#: start over  Esc: back");
        break;
    }
    case TRACE:
        put(top, "Trace", TEXT);
        drawTrace();
        break;
    case SERVER:
        put(top, "Reach server", TEXT);
        add("None: this radio only", reach.server().empty() ? "now" : "", TEXT, -1);
        for (int i = 0; i < kReachServerCount; i++)
            add(kReachServers[i].area, std::string(kReachServers[i].name) + (reach.server() == kReachServers[i].host ? "  now" : ""), CYAN, i);
        add("Another CoreScope server", !reach.server().empty() && reach.serverName() == reach.server() ? reach.server() + "  now" : "", VIOLET, 100);
        menu("Its observers show far more of the trip", CYAN, "");
        foot("", TEXT, "", "It sees your address and what you look up");
        break;
    case HOST: {
        put(top, "Reach server", TEXT);
        words(panel, F14, CYAN, 10, 8, W - 20, "The server's name");
        lv_obj_t *f = box(panel, 10, 32, W - 20, 30, CARD);
        lv_obj_set_style_border_width(f, 1, 0);
        lv_obj_set_style_border_color(f, CYAN, 0);
        lv_obj_set_style_radius(f, 6, 0);
        // the end of a long name stays in view
        std::string v = input + "_";
        while (v.size() > 1 && width(F14, v) > W - 44)
            v.erase(0, 1);
        words(f, F14, TEXT, 8, 6, W - 38, v);
        words(panel, F12, MUTED, 10, 70, W - 20, "like corescope.example.org");
        foot("Enter: use it", TEXT, "", "Esc: back");
        break;
    }
    }
}

void ReachPage::drawTest()
{
    const Reach::Test &t = reach.test();
    auto wrap = [&](int y, const lv_font_t *f, lv_color_t c, const std::string &s) {
        lv_obj_t *l = words(panel, f, c, 8, y, W - 16, s);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_height(l, LV_SIZE_CONTENT);
        lv_obj_update_layout(l);
        return y + lv_obj_get_height(l) + 3;
    };
    if (t.state == Reach::Test::IDLE) {
        int y = wrap(8, F14, CYAN, "Is the mesh hearing you?");
        wrap(y + 2, F12, TEXT, "Sends one flood advert and follows it: who heard this radio, how far it went, and what to try if it didn't.");
        const Reach::Past *b = reach.past().empty() ? nullptr : &reach.past().front();
        foot(b ? "Last: " + b->name : "Enter: test this radio", b ? MUTED : TEXT, b ? count(b->direct, "direct") + "  " + ago(model.now(), b->t) : "",
             "#22D3EE Enter# this radio  #22D3EE O#ther radio  Ser#22D3EE v#er");
        return;
    }
    const Reach::Sent *s = reach.testSent();
    const Trip tr = s ? reach.trip(*s) : Trip();
    if (t.state != Reach::Test::DONE) {
        const char *w = t.state == Reach::Test::READY ? "Getting ready..." : t.state == Reach::Test::HEARD ? "Heard! Collecting the rest..."
                        : t.self                      ? "Advert sent. Listening..." : "Now make it send a flood advert.";
        int y = wrap(8, F14, t.state == Reach::Test::HEARD ? GREEN : CYAN, w);
        y = wrap(y, F12, TEXT, "Testing " + t.name);
        const int32_t left = std::max<int32_t>(0, (int32_t)(t.until - lv_tick_get())) / 1000;
        y = wrap(y, F12, MUTED, tr.hops.empty() && tr.watchers.empty() ? "Nobody yet. Up to " + std::to_string(left) + " s more." : (s ? summary(*s, tr) : ""));
        if (!t.note.empty())
            wrap(y, F12, AMBER, t.note);
        foot(std::to_string(left) + " s left", MUTED, "", "#22D3EE M#ap  Esc: stop");
        return;
    }
    if (!s || (!s->known && !t.note.empty())) { // it never went, or the server couldn't be asked which one it was
        const int y = wrap(5, F14, AMBER, s ? "No result" : "The advert wasn't sent");
        wrap(y, F12, TEXT, t.note.empty() ? "The radio didn't take it. Is it connected?" : t.note);
        return foot("Tested " + t.name, MUTED, "", "#22D3EE Enter# again  #22D3EE O#ther radio");
    }
    const Verdict v = judge(tr, model.radio().sf, !reach.server().empty());
    int y = wrap(5, F14, v.tone == Verdict::GOOD ? GREEN : v.tone == Verdict::WARN ? AMBER : RED, v.title);
    std::string g = "Direct: " + std::to_string(tr.direct()) + "   Repeaters: " + std::to_string(tr.hops.size()) + (tr.watchers.empty() ? "" : "   Observers: " + std::to_string(tr.watchers.size())) +
                    (tr.farKm >= 0 ? "   " + hx::App::dist(tr.farKm) : "");
    y = wrap(y, F12, TEXT, g);
    if (const Reach::Past *b = reach.before()) {
        const int d = tr.direct() - b->direct;
        y = wrap(y, F12, d > 0 ? GREEN : d < 0 ? AMBER : MUTED, "Last time (" + ago(model.now(), b->t) + "): " + count(b->direct, "direct") + (d ? d > 0 ? ", so better" : ", so worse" : ", the same"));
    }
    if (!v.tips.empty())
        wrap(y, F12, MUTED, v.tips[(size_t)at % v.tips.size()]);
    foot("Tested " + t.name, MUTED, v.tips.size() > 1 ? "tip " + std::to_string((size_t)at % v.tips.size() + 1) + "/" + std::to_string(v.tips.size()) : "",
         v.tips.size() > 1 ? "#22D3EE M#ap  #22D3EE Tab# next tip  #22D3EE Enter# again  #22D3EE O#ther" : "#22D3EE M#ap  #22D3EE Enter# again  #22D3EE O#ther radio");
}

void ReachPage::drawTrace()
{
    const Reach::Trace &t = reach.trace();
    auto name = [&](const std::string &code) {
        if (code.empty())
            return std::string("You");
        const Places p = reach.look(nullptr, code);
        return p.list.empty() ? code : p.list.front().name;
    };
    if (t.state == Reach::Trace::DONE) {
        double worst = 99;
        size_t wi = 0;
        for (size_t i = 0; i < t.legs.size(); i++) {
            const auto &l = t.legs[i];
            if (l.snr < worst)
                worst = l.snr, wi = i;
        }
        const double lim = snrLimit(model.radio().sf);
        for (size_t i = 0; i < t.legs.size(); i++) {
            const double m = t.legs[i].snr - lim; // how much is left over the weakest it can read
            items.push_back({name(t.legs[i].from) + " > " + name(t.legs[i].to), db(t.legs[i].snr), m > 10 ? GREEN : m > 4 ? AMBER : RED, (int)i});
        }
        at = std::max(0, std::min(at, (int)items.size() - 1));
        list(panel, W, listH + kTop, "How strongly each hop was heard", CYAN, items, at, 1, false, "");
        foot("Weakest: " + name(t.legs[wi].from) + " > " + name(t.legs[wi].to), TEXT, db(worst), "#22D3EE T#race again  Esc: back");
        return;
    }
    std::string r = "You";
    for (const std::string &c : t.codes)
        r += " > " + name(c);
    lv_obj_t *l = words(panel, F12, TEXT, 8, 32, W - 16, r + " and back");
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_height(l, LV_SIZE_CONTENT);
    if (t.state == Reach::Trace::LOST) {
        words(panel, F14, AMBER, 8, 8, W - 16, "It didn't come back");
        foot("A hop didn't hear the one before it", MUTED, "", "#22D3EE T#race again  Esc: change the route");
    } else {
        words(panel, F14, CYAN, 8, 8, W - 16, "On its way...");
        foot("Waiting for it to come back", MUTED, "", "Esc: back");
    }
}

void ReachPage::stop(int dir)
{
    const int n = map.stops();
    if (!n)
        return;
    const int i = map.selected() < 0 ? (dir > 0 ? 0 : n - 1) : (map.selected() + dir + n) % n;
    fitAgain = false;
    map.show(i);
}

void ReachPage::pick(int id)
{
    std::string err;
    switch (mode) {
    case LOG:
        ofTest = false;
        openTrip((uint32_t)id);
        break;
    case STOPS:
        mode = TRIP;
        fitAgain = false;
        map.show(id);
        if (!map.stopAt(id).ok)
            app.toast("Its position isn't known");
        draw();
        break;
    case WHO:
        if (id >= 0 && id < (int)keys.size()) {
            hx::Contact c;
            char hex[65] = "";
            if (model.findContact(keys[(size_t)id].data(), c) && model.contactKeyHex(keys[(size_t)id].data(), hex) && reach.startTest(hex, c.name))
                go(TEST);
            else
                app.toast("The radio isn't connected");
        }
        break;
    case ROUTE: {
        if (id < 0 || id >= (int)keys.size())
            break;
        const std::string code = hexKey(keys[(size_t)id].data(), (size_t)reach.traceBytes(), true);
        const auto it = std::find(route.begin(), route.end(), code);
        hx::Contact c;
        if (it != route.end()) {
            routeNames.erase(routeNames.begin() + (it - route.begin()));
            route.erase(it);
        } else if (route.size() < 6 && model.findContact(keys[(size_t)id].data(), c)) {
            route.push_back(code);
            routeNames.push_back(c.name);
        }
        draw();
        break;
    }
    case SERVER:
        if (id == 100) {
            input = reach.serverName() == reach.server() ? reach.server() : "";
            return go(HOST);
        }
        if (!reach.setServer(id < 0 || id >= kReachServerCount ? "" : kReachServers[id].host))
            app.toast("Couldn't save that");
        else
            app.toast(id < 0 ? "Reach uses this radio only" : LV_SYMBOL_OK " Server set");
        go(LOG);
        break;
    default: break;
    }
}

bool ReachPage::key(uint32_t k)
{
    using namespace hx;
    if (!root)
        return false;
    if ((k >= K_GOTO && k < K_GOTO + App::T_COUNT) || k == K_QUICK || k == K_HOME) {
        close();
        return k == K_HOME;
    }
    if (k == K_ADVERT || k == K_ADVERT_FLOOD)
        return false;
    app.stayAwake();
    if (k == '\r' || k == '\n')
        k = K_ENTER;
    if (k == 0x08)
        k = K_BKSP;
    if (mode == HOST) {
        if (k == K_BACK)
            go(SERVER);
        else if (k == K_BKSP) {
            if (!input.empty())
                input.pop_back();
            draw();
        } else if (k == K_ENTER) {
            if (!input.empty() && reach.setServer(input))
                app.toast(LV_SYMBOL_OK " Server set"), go(LOG);
            else
                app.toast("Only its name, like corescope.example.org");
        } else if (k > 0x20 && k < 0x7F && input.size() < 80) {
            input += k >= 'A' && k <= 'Z' ? (char)(k + 32) : (char)k;
            draw();
        }
        return true;
    }
    const uint32_t c = k >= 'A' && k <= 'Z' ? k + 32 : k;
    const bool back = k == K_BACK || k == K_BKSP;
    if (c == 'v' && mode != SERVER) {
        go(SERVER);
        return true;
    }
    if (mode == TRIP) {
        const int step = std::max(12, mapH / 5);
        auto pan = [&](int x, int y) { fitAgain = false, map.pan(x * step, y * step); };
        if (back) {
            if (map.selected() >= 0) {
                map.select(-1), map.fit(), draw();
            } else
                go(ofTest ? TEST : LOG);
        } else if (k == K_UP || c == 'f')
            pan(0, -1);
        else if (k == K_DOWN || c == 'x')
            pan(0, 1);
        else if (k == K_LEFT || c == 'z')
            pan(-1, 0);
        else if (k == K_RIGHT || c == 'c')
            pan(1, 0);
        else if (c == 'i' || k == '+' || k == '=')
            fitAgain = false, map.zoom(1);
        else if (c == 'u' || k == '-' || k == '_')
            fitAgain = false, map.zoom(-1);
        else if (c == 'a')
            map.select(-1), fitAgain = true, map.fit(), draw();
        else if (k == K_TAB)
            stop(1), draw();
        else if (c == 'p' || k == ' ')
            map.play();
        else if (c == 'l' || k == K_ENTER)
            go(STOPS);
        else if (c == 'r') {
            if (reach.server().empty())
                app.toast("No server is picked: V picks one");
            else if (!ofTest)
                reach.ask(no, true);
            draw();
        }
        return true;
    }
    const int n = (int)items.size();
    if (back) {
        switch (mode) {
        case LOG: close(); break;
        case STOPS: go(TRIP); break;
        case WHO: go(TEST); break;
        case TRACE: go(ROUTE); break;
        case TEST:
            if (reach.test().state == Reach::Test::IDLE)
                go(LOG);
            else
                reach.stopTest(), draw();
            break;
        default: go(LOG); break;
        }
        return true;
    }
    if (mode == TEST) {
        const Reach::Test::State s = reach.test().state;
        if (k == K_ENTER && (s == Reach::Test::IDLE || s == Reach::Test::DONE)) {
            at = 0;
            if (reach.test().self || s == Reach::Test::IDLE ? !reach.startTest() : !reach.startTest(reach.test().key, reach.test().name))
                app.toast("The radio isn't connected");
            draw();
        } else if (c == 'o' && (s == Reach::Test::IDLE || s == Reach::Test::DONE))
            go(WHO);
        else if (c == 'm' && reach.testSent())
            ofTest = true, openTrip(reach.testSent()->no);
        else if (k == K_TAB)
            at++, draw();
        return true;
    }
    if (k == K_UP || k == K_DOWN || k == K_TAB || k == K_LEFT || k == K_RIGHT) {
        if (n)
            at = (at + (k == K_UP || k == K_LEFT ? n - 1 : 1)) % n;
        draw();
    } else if (k == K_ENTER) {
        if (at < n && mode != LINKS && mode != TRACE)
            pick(items[(size_t)at].id);
    } else if (mode == LOG && c == 't')
        go(TEST);
    else if (mode == LOG && c == 'w') {
        reach.askLinks();
        go(LINKS);
    } else if (mode == LOG && c == 'c')
        go(ROUTE);
    else if (mode == LINKS && c == 'r')
        reach.askLinks(), draw();
    else if (mode == ROUTE && c == 'x')
        route.clear(), routeNames.clear(), draw();
    else if ((mode == ROUTE || mode == TRACE) && c == 't') {
        std::string err;
        const std::vector<std::string> r = mode == TRACE ? reach.trace().codes : route; // a copy: startTrace replaces it
        if (reach.startTrace(r, err))
            go(TRACE);
        else
            app.toast(err.c_str());
    }
    return true;
}

void ReachPage::tick(uint32_t ms)
{
    if (!root || !app.ready())
        return;
    if (mode == TRIP)
        map.tick(ms);
    const uint32_t t = lv_tick_get();
    // a packet just sent is still travelling: ask again a few times
    if (mode == TRIP && !ofTest && t - askAt > 15000) {
        askAt = t;
        const Reach::Sent *s = reach.byNo(no);
        if (s && model.now() >= s->t && model.now() - s->t < 120)
            reach.ask(no, true);
    }
    const bool counting = mode == TEST && reach.test().state != Reach::Test::IDLE && reach.test().state != Reach::Test::DONE;
    if (mode == LINKS && !reach.linksReady() && !reach.asking())
        reach.askLinks(); // something else was being asked when the page opened
    const uint32_t since = t - drawnAt;
    if (since < 500 || mode == HOST || (reach.version() == drawnVer && since < (counting ? 1000u : 15000u)))
        return;
    if (mode == TRIP && reach.version() != drawnVer)
        refresh();
    draw();
}
} // namespace hz
