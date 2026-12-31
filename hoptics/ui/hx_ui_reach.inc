// Hoptics-MC screens: Reach, where your packets go. Included at the end of hx_ui.cpp, so it shares that file's helpers.
// MIT licence, see LICENSE.
//
// Four pages: Packets (what this radio sent and heard; one opens on a map that replays its trip), Test (one advert out,
// and a plain answer), Hears (who hears this node, both ways) and Trace (the signal at every step of a route). The same
// tool as the web page's Reach tab, sized for a small screen. The full trip comes from the CoreScope server set for the
// live feed (Model::reachPacket); with none set the pages show what this radio heard itself. Nothing is sent and nothing
// is asked until something is tapped.

struct App::Reach {
    enum Page { P_PACKETS, P_TEST, P_HEARS, P_TRACE, P_COUNT };
    int page = P_PACKETS;
    // a packet open on the map
    bool view = false;
    bool direct = false; // opened straight onto this packet (a message's "Where it went"): Back leaves Reach
    uint8_t hash[8] = {};
    PktType type = PktType::Other;
    uint32_t at = 0;
    hxr::Trip trip;
    int pick = 0;        // the observer whose route is lit
    uint32_t play = 0;   // lv tick the replay started at, 0: shown whole
    uint32_t drawn = 0, testLook = 0, listed = 0; // lv ticks: the replay's last frame, the test's last look, the list's last draw
    bool asked = false; // the open packet went to the server
    // the rows of the list, as built
    struct Row {
        uint8_t hash[8];
        PktType type;
        uint32_t t;
    };
    std::vector<Row> rows;
    // the test
    uint32_t testFrom = 0, testFirst = 0, testAsk = 0; // lv ticks; testFrom 0: not running
    bool testHash = false, tested = false, testAsked = false;
    hxr::Verdict v;
    hxr::Trip testTrip; // the best look at it so far
    // the test before (was) and the one just done (last), which the next is compared with: direct, repeaters, observers,
    // km * 10, and whether a server was asked
    int was[5] = {}, last[5] = {};
    bool haveWas = false, haveLast = false;
    bool hearsAsked = false; // the question went to the server
    // the route to trace
    std::vector<Contact> way, near;
    bool tracing = false, traced = false;
    Model::Trace tr;
    std::vector<std::string> trNames;
    // what the role's answer was when last drawn
    uint32_t seq = 0;
    lv_obj_t *map = nullptr, *line1 = nullptr, *line2 = nullptr, *prog = nullptr, *say = nullptr;
};

namespace
{
constexpr uint32_t RC_HOP_MS = 700; // the replay: this long for each hop
const char *rcName(PktType t)
{
    switch (t) {
    case PktType::Advert:
        return "Advert";
    case PktType::GroupText:
        return "Channel message";
    case PktType::Text:
        return "Direct message";
    case PktType::GroupData:
        return "Channel data";
    case PktType::Path:
        return "Path";
    case PktType::Ack:
        return "Ack";
    case PktType::Req:
    case PktType::AnonReq:
        return "Request";
    case PktType::Resp:
        return "Reply";
    default:
        return "Packet";
    }
}
std::string rcDist(double km) { return km < 0 ? std::string("-") : distText(km); }
lv_color_t rcTone(int t) { return t == 2 ? C_GREEN : t == 1 ? C_AMBER : C_RED; }
std::string rcCode(const uint8_t *c, int n)
{
    char b[8] = "";
    for (int i = 0; i < n && i < 3; i++)
        snprintf(b + 2 * i, sizeof(b) - 2 * (size_t)i, "%02X", c[i]);
    return b;
}
// a name as font f can draw it (hx_text.h): styled letters made plain, no empty boxes. or: what to show when nothing is left
std::string rcShown(const char *s, const lv_font_t *f, const std::string &or_ = "?")
{
    std::string o = hxtext::drawable(s, [f](uint32_t cp) {
        lv_font_glyph_dsc_t d;
        return lv_font_get_glyph_dsc(f, &d, cp, 0) && !d.is_placeholder;
    });
    return o.empty() ? or_ : o;
}
std::string rcStop(const hxr::Stop &p, const lv_font_t *f) // a repeater on a route: its name, else its code
{
    const std::string code = rcCode(p.code, p.size);
    return p.at.name[0] ? rcShown(p.at.name, f, code) + (p.guess ? "?" : "") : code;
}
lv_obj_t *rcRow(lv_obj_t *parent, int32_t h) // a list row to tap
{
    lv_obj_t *r = plain(parent);
    lv_obj_set_size(r, LV_PCT(100), h);
    lv_obj_set_style_bg_color(r, C_CARD, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(r, C_CARD2, LV_STATE_PRESSED);
    lv_obj_set_style_radius(r, 8, 0);
    rowEdge(r);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    stop(r);
    return r;
}
void rcSection(lv_obj_t *parent, const char *t)
{
    lv_obj_t *l = label(parent, F10, C_MUTED, t);
    lv_obj_set_style_pad_left(l, 4, 0);
}
} // namespace

// ------------------------------------------------------------------ what this radio sent, and who was heard passing it on
void App::rcPacket(const Packet &pk)
{
    if (!m.reachSupported() || !pk.hasHash || pk.direct || pk.type == PktType::Trace)
        return;
    const int hs = std::min<int>(3, std::max<int>(1, pk.hashSize));
    if (pk.mine) {
        if (pk.pathLen) // someone else's, repeated
            return;
        for (const RcSent &s : rcSent)
            if (s.t && !memcmp(s.hash, pk.hash, 8))
                return; // sent again
        RcSent &s = rcSent[rcSentAt];
        rcSentAt = (rcSentAt + 1) % kRcSent;
        s = RcSent();
        memcpy(s.hash, pk.hash, 8);
        s.t = pk.time ? pk.time : 1;
        s.type = pk.type;
        rcDirty = true;
        return;
    }
    for (RcSent &s : rcSent)
        if (s.t && !memcmp(s.hash, pk.hash, 8)) {
            if (s.heard < 255)
                s.heard++;
            rcDirty = true;
            const int n = std::min<int>(pk.pathLen, (int)sizeof(pk.path) / hs);
            if (n && s.nBy < (int)(sizeof(s.by) / sizeof(s.by[0]))) {
                hxr::Heard &h = s.by[s.nBy];
                h.n = (uint8_t)n, h.size = (uint8_t)hs;
                memcpy(h.path, pk.path, (size_t)(n * hs));
                for (int i = 0; i < s.nBy; i++)
                    if (s.by[i].n == h.n && s.by[i].size == h.size && !memcmp(s.by[i].path, h.path, (size_t)(n * hs)))
                        return; // the same route again
                s.nBy++;
            }
            return;
        }
}

const App::RcSent *App::rcSentFor(const Line &l, bool dm) const
{
    const RcSent *best = nullptr;
    uint32_t d0 = 10; // seconds between the message and its packet going out
    for (const RcSent &s : rcSent) {
        if (!s.t || s.type != (dm ? PktType::Text : PktType::GroupText))
            continue;
        const uint32_t d = s.t > l.time ? s.t - l.time : l.time - s.t;
        if (d < d0)
            best = &s, d0 = d;
    }
    return best;
}

// ------------------------------------------------------------------ open, close
void App::buildReach(void)
{
    if (!m.reachSupported())
        return;
    rcOv = overlay("Reach", &rcTitle, [](lv_event_t *) { self->goBack(); });
    lv_obj_set_size(rcOv, W(), H() - STATUS_H); // the whole screen under the status bar: the menu comes back with Back
    lv_obj_set_pos(rcOv, 0, STATUS_H);
    rcTabs = plain(rcOv);
    lv_obj_set_size(rcTabs, LV_PCT(100), 34);
    lv_obj_set_style_pad_hor(rcTabs, PAD, 0);
    lv_obj_set_style_pad_top(rcTabs, 4, 0);
    row(rcTabs, 4);
    rcBody = plain(rcOv);
    lv_obj_set_width(rcBody, LV_PCT(100));
    lv_obj_set_flex_grow(rcBody, 1);
    lv_obj_set_scroll_dir(rcBody, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(rcBody, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_set_style_width(rcBody, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(rcBody, C_CYAN, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(rcBody, LV_OPA_50, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_all(rcBody, PAD, 0);
    column(rcBody, PAD);
    if (rc) { // the theme changed with it open
        rc->map = rc->line1 = rc->line2 = rc->prog = rc->say = nullptr;
        rcRender();
        lv_obj_remove_flag(rcOv, LV_OBJ_FLAG_HIDDEN);
    }
}

void App::openReach(const RcSent *s)
{
    if (!rcOv)
        return;
    rcFromChat = chatOpen;
    if (chatOpen) {
        rcChat = chatKey;
        closeChat();
    }
    if (!rc) {
        rc = new Reach;
        std::string d;
        int v = 0, a = 0, b = 0, c = 0, km = 0, asked = 0;
        if (m.loadData("reach_test", d) && d.size() < 80 && sscanf(d.c_str(), "%d %d %d %d %d %d", &v, &a, &b, &c, &km, &asked) == 6 && v == 1)
            rc->last[0] = a, rc->last[1] = b, rc->last[2] = c, rc->last[3] = km, rc->last[4] = asked, rc->haveLast = true;
    }
    if (s) {
        rcOpen(s->hash, s->type, s->t);
        rc->direct = rc->view;
    }
    lv_obj_remove_flag(rcOv, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(rcOv);
    lv_obj_move_foreground(toastBox);
    if (!s)
        rcRender();
}

void App::closeReach(void)
{
    if (!rc)
        return;
    m.reachDrop();
    lv_obj_add_flag(rcOv, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clean(rcBody);
    lv_obj_clean(rcTabs);
    delete rc;
    rc = nullptr;
    rcFromChat = false;
    refocus();
}

bool App::rcBack(void) // a packet's map goes back to the list; false: close
{
    if (!rc || !rc->view || rc->direct)
        return false;
    rc->view = false;
    m.reachDrop();
    rcRender();
    return true;
}

hxr::Place App::rcMe(void)
{
    hxr::Place p;
    int32_t la, lo;
    snprintf(p.name, sizeof(p.name), "%s", m.nodeName());
    if (m.gpsFix(la, lo)) {
        p.lat = la / 1e6f, p.lon = lo / 1e6f;
        p.placed = hxr::placedAt(p.lat, p.lon);
    }
    return p;
}

// a packet's trip from the server's answer (when it is this packet's) and the copies this radio heard
void App::rcBuild(const uint8_t hash[8], hxr::Trip &t)
{
    const hxr::Result *r = m.reach();
    const hxr::Packet *pk = r && r->kind == hxr::Result::PACKET && !memcmp(r->pk.hash, hash, 8) && r->pk.nr ? &r->pk : nullptr;
    std::vector<hxr::Heard> mine;
    bool own = false;
    for (const RcSent &s : rcSent)
        if (s.t && !memcmp(s.hash, hash, 8)) {
            own = true;
            mine.assign(s.by, s.by + s.nBy);
        }
    if (!own)
        for (int i = 0; i < liveCount && mine.size() < 6; i++) {
            const Packet &p = live[i];
            const int hs = std::min<int>(3, std::max<int>(1, p.hashSize));
            if (!p.hasHash || p.mine || p.direct || memcmp(p.hash, hash, 8))
                continue;
            hxr::Heard h;
            h.n = (uint8_t)std::min<int>(p.pathLen, (int)sizeof(h.path) / hs), h.size = (uint8_t)hs;
            memcpy(h.path, p.path, sizeof(h.path));
            mine.push_back(h);
        }
    const hxr::Place me = rcMe();
    uint8_t key[32];
    m.pubKey(key);
    char k12[13];
    for (int i = 0; i < 6; i++)
        snprintf(k12 + 2 * i, 3, "%02X", key[i]);
    hxr::follow(pk, mine, own ? me : pk ? pk->from : hxr::Place(), me, k12,
                [this](const uint8_t *c, int n, hxr::Place &o) {
                    Contact ct;
                    int found = 0;
                    for (size_t i = 0; i < m.contactCount(); i++)
                        if (m.contactAt(i, ct) && (ct.type == NodeType::Repeater || ct.type == NodeType::Room) && !memcmp(ct.key, c, (size_t)n) && !found++) {
                            snprintf(o.name, sizeof(o.name), "%s", ct.name);
                            o.placed = ct.hasPos && hxr::placedAt(ct.lat / 1e6, ct.lon / 1e6);
                            o.lat = ct.lat / 1e6f, o.lon = ct.lon / 1e6f;
                        }
                    return found == 1; // two with this code: no telling which
                },
                t);
    std::sort(t.seers.begin(), t.seers.end(), [](const hxr::Seer &a, const hxr::Seer &b) { return a.km > b.km; });
}

void App::rcOpen(const uint8_t hash[8], PktType type, uint32_t at)
{
    if (rc->testFrom)
        return toast("Let the test finish first");
    m.reachDrop();
    rc->view = true;
    memcpy(rc->hash, hash, 8);
    rc->type = type, rc->at = at;
    rc->pick = 0;
    rc->asked = m.reachPacket(hash); // no server set, or Wi-Fi off: only what this radio heard shows
    if (const hxr::Result *r = m.reach())
        rc->seq = r->seq;
    rcBuild(rc->hash, rc->trip);
    rc->play = lv_tick_get() | 1;
    rcRender();
}

// ------------------------------------------------------------------ the map
void App::rcDraw(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(rc->map, &a);
    const int32_t ox = a.x1, oy = a.y1, w = lv_area_get_width(&a), h = lv_area_get_height(&a);
    const hxr::Trip &t = rc->trip;
    const hxr::Place me = rcMe();
    // what has to fit, and a flat projection around its middle
    double la0 = 90, la1 = -90, lo0 = 180, lo1 = -180;
    auto fit = [&](const hxr::Place &p) {
        if (p.placed)
            la0 = std::min<double>(la0, p.lat), la1 = std::max<double>(la1, p.lat), lo0 = std::min<double>(lo0, p.lon), lo1 = std::max<double>(lo1, p.lon);
    };
    fit(me);
    for (auto &s : t.stops)
        fit(s.at);
    for (auto &s : t.seers)
        fit(s.at);
    if (la0 > la1)
        return;
    const double cla = (la0 + la1) / 2, clo = (lo0 + lo1) / 2, k = std::cos(cla * M_PI / 180) * 111.32;
    const double kmPx = std::max({(la1 - la0) * 110.57 / std::max<int32_t>(20, h - 40), (lo1 - lo0) * k / std::max<int32_t>(20, w - 110), 0.01});
    auto X = [&](const hxr::Place &p) { return ox + w / 2 + (int32_t)((p.lon - clo) * k / kmPx); };
    auto Y = [&](const hxr::Place &p) { return oy + h / 2 + 8 - (int32_t)((p.lat - cla) * 110.57 / kmPx); };
    // names go where there is room
    std::vector<lv_area_t> used;
    used.push_back({ox, oy, ox + w, oy + 17}); // the counts
    auto name = [&](const char *raw, int32_t x, int32_t y, lv_color_t c) {
        const std::string shown = rcShown(raw, F10, "");
        const char *s = shown.c_str();
        if (!s[0])
            return;
        lv_point_t z;
        lv_text_get_size(&z, s, F10, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        const int32_t tries[4][2] = {{7, -6}, {-z.x - 7, -6}, {-z.x / 2, -18}, {-z.x / 2, 6}};
        for (auto &o : tries) {
            const lv_area_t r = {x + o[0], y + o[1], x + o[0] + z.x, y + o[1] + 11};
            bool ok = r.x1 >= ox + 2 && r.x2 <= ox + w - 2 && r.y1 >= oy + 1 && r.y2 <= oy + h - 1;
            for (auto &u : used)
                ok = ok && (r.x2 < u.x1 || r.x1 > u.x2 || r.y2 < u.y1 || r.y1 > u.y2);
            if (!ok)
                continue;
            used.push_back(r);
            text(layer, s, r.x1, r.y1, F10, c, LV_OPA_COVER);
            return;
        }
    };
    const hxr::Place base = me; // rings and the first hop start here
    const float step = niceDist((float)(kmPx * std::min(w, h) / 2 / 2));
    const int32_t rpx = (int32_t)(step / kmPx);
    std::vector<std::pair<int32_t, float>> rings; // their distances are written last, where no name is
    if (base.placed && rpx >= 14 && lo1 > lo0)
        for (int i = 1; i <= 6 && rpx * i < w + h; i++) {
            ring(layer, X(base), Y(base), rpx * i, 1, C_LINE, LV_OPA_70);
            rings.push_back({Y(base) + rpx * i - 12, step * i});
        }
    // how far the replay is, in hops
    const double at = rc->play ? (lv_tick_get() - rc->play) / (double)RC_HOP_MS : 999;
    auto from = [&](int up) -> const hxr::Place * { // the nearest stop before it with a place
        for (int g = 0; up >= 0 && g < 64; up = t.stops[(size_t)up].up, g++)
            if (t.stops[(size_t)up].at.placed)
                return &t.stops[(size_t)up].at;
        return rcMineOpen() && me.placed ? &me : nullptr;
    };
    const hxr::Seer *sel = rc->pick < (int)t.seers.size() ? &t.seers[(size_t)rc->pick] : nullptr;
    for (auto &s : t.stops) {
        const hxr::Place *p = from(s.up);
        const double f = at - s.depth + 1;
        if (!p || !s.at.placed || f <= 0)
            continue;
        const int32_t x1 = X(*p), y1 = Y(*p), x2 = X(s.at), y2 = Y(s.at);
        const double g = f < 1 ? f : 1;
        line(layer, x1, y1, x1 + (int32_t)((x2 - x1) * g), y1 + (int32_t)((y2 - y1) * g), 1, C_CYAN, s.guess ? LV_OPA_40 : LV_OPA_80);
        if (f < 1) // the packet itself
            dot(layer, x1 + (int32_t)((x2 - x1) * g), y1 + (int32_t)((y2 - y1) * g), 3, C_TEXT, LV_OPA_COVER);
    }
    for (auto &s : t.seers) {
        const hxr::Place *p = from(s.path.empty() ? -1 : s.path.back());
        if (p && s.at.placed && at >= (double)s.path.size() + 0.4 && &s != sel)
            line(layer, X(*p), Y(*p), X(s.at), Y(s.at), 1, C_GREEN, LV_OPA_40);
    }
    if (sel) { // the lit route
        const hxr::Place *p = from(-1);
        for (size_t i = 0; i < sel->path.size(); i++) {
            const hxr::Stop &s = t.stops[(size_t)sel->path[i]];
            if (!s.at.placed || at < (double)i + 1)
                continue;
            if (p)
                line(layer, X(*p), Y(*p), X(s.at), Y(s.at), 2, C_AMBER, LV_OPA_COVER);
            p = &s.at;
        }
        if (p && sel->at.placed && at >= (double)sel->path.size() + 0.4)
            line(layer, X(*p), Y(*p), X(sel->at), Y(sel->at), 2, C_AMBER, LV_OPA_COVER);
    }
    if (me.placed) {
        dot(layer, X(me), Y(me), 4, C_TEXT, LV_OPA_COVER);
        ring(layer, X(me), Y(me), 8, 1, C_TEXT, LV_OPA_COVER);
        name(rcMineOpen() ? me.name : "You", X(me) + 2, Y(me), C_TEXT);
    }
    int nStop = 0, nSeer = 0;
    auto seer = [&](const hxr::Seer &s, bool lit) {
        if (at < (double)s.path.size() + 0.9)
            return;
        nSeer++;
        if (!s.at.placed)
            return;
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = lit ? C_AMBER : C_GREEN;
        const int32_t r = lit ? 4 : 3;
        lv_area_t b = {X(s.at) - r, Y(s.at) - r, X(s.at) + r, Y(s.at) + r};
        lv_draw_rect(layer, &d, &b);
        name(s.at.name, X(s.at), Y(s.at), lit ? C_AMBER : C_TEXT);
    };
    if (sel)
        seer(*sel, true); // its name first
    for (auto &s : t.seers)
        if (&s != sel)
            seer(s, false);
    for (auto &s : t.stops) {
        if (at < s.depth)
            continue;
        nStop++;
        if (!s.at.placed)
            continue;
        dot(layer, X(s.at), Y(s.at), 3, C_CYAN, LV_OPA_COVER);
        bool seen = false; // an observer there already has the name
        for (auto &o : t.seers)
            seen = seen || (o.at.placed && !strcmp(o.at.name, s.at.name));
        if (!seen && s.at.name[0])
            name((std::string(s.at.name) + (s.guess ? " ?" : "")).c_str(), X(s.at), Y(s.at), C_MUTED);
    }
    for (auto &r : rings) {
        const std::string s = kmText(r.second);
        const int32_t x = X(base) + 3;
        bool ok = r.first + 11 < oy + h;
        for (auto &u : used)
            ok = ok && (x + 34 < u.x1 || x > u.x2 || r.first + 11 < u.y1 || r.first > u.y2);
        if (ok)
            text(layer, s.c_str(), x, r.first, F10, C_DIM, LV_OPA_70);
    }
    char b[96];
    snprintf(b, sizeof(b), "%d repeater%s   %d observer%s   %s", nStop, nStop == 1 ? "" : "s", nSeer, nSeer == 1 ? "" : "s",
             t.farKm > 0 ? rcDist(t.farKm).c_str() : "");
    text(layer, b, ox + 6, oy + 4, F12, C_TEXT, LV_OPA_COVER);
}

bool App::rcMineOpen(void) const
{
    for (const RcSent &s : rcSent)
        if (s.t && !memcmp(s.hash, rc->hash, 8))
            return true;
    return false;
}

// the two lines under the map: the observer whose route is lit
void App::rcCaption(void)
{
    if (!rc->line1)
        return;
    const hxr::Trip &t = rc->trip;
    const hxr::Result *r = m.reach();
    const bool busyNow = r && r->state == hxr::Result::BUSY;
    if (rc->pick >= (int)t.seers.size()) {
        const std::string srv = m.feed().server;
        setText(rc->line1, busyNow                                        ? "Asking the server..."
                           : srv.empty() || !rc->asked                   ? "Only what this radio heard"
                           : r && r->state == hxr::Result::FAILED        ? "The server didn't help"
                                                                         : "No observer has it");
        setText(rc->line2, busyNow          ? "A busy server can take a while."
                           : srv.empty()    ? "Set a server in More > Connect > Live feed."
                           : !rc->asked     ? "Wi-Fi is off. Turn it on in More to ask the server."
                           : r && r->err[0] ? r->err
                                            : "That is normal. It doesn't mean it was lost.");
        return;
    }
    const hxr::Seer &s = t.seers[(size_t)rc->pick];
    char b[120];
    snprintf(b, sizeof(b), "%d/%d  %s", rc->pick + 1, (int)t.seers.size(), rcShown(s.at.name, F12).c_str());
    std::string one = b;
    if (s.km >= 0)
        one += "  " + rcDist(s.km);
    if (s.hasSnr) {
        snprintf(b, sizeof(b), "  %.1f dB", s.snr4 / 4.0);
        one += b;
    }
    setText(rc->line1, one.c_str());
    std::string via;
    for (int i : s.path) {
        const hxr::Stop &p = t.stops[(size_t)i];
        via += (via.empty() ? "" : " > ") + rcStop(p, F10);
    }
    setText(rc->line2, via.empty() ? "heard it directly" : via.c_str());
}

// ------------------------------------------------------------------ the pages
void App::rcRender(void)
{
    if (!rc)
        return;
    busy = "reach";
    rcDirty = false;
    const int32_t sy = lv_obj_get_scroll_y(rcBody);
    int focusAt = -1; // the keys stay on the row they were on
    {
        std::vector<lv_obj_t *> stops;
        collect(rcOv, stops);
        for (size_t i = 0; i < stops.size(); i++)
            if (stops[i] == lv_group_get_focused(group))
                focusAt = (int)i;
    }
    lv_obj_clean(rcBody);
    lv_obj_clean(rcTabs);
    rc->map = rc->line1 = rc->line2 = rc->prog = rc->say = nullptr;
    lv_obj_t *prefer = nullptr;
    if (rc->view) {
        lv_obj_add_flag(rcTabs, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(rcBody, LV_OBJ_FLAG_SCROLLABLE);
        const std::string when = ago(m.now(), rc->at);
        setText(rcTitle, (std::string(rcName(rc->type)) + (when == "-" ? "" : ", " + when + (LAND ? " ago" : ""))).c_str());
        prefer = rcViewPage();
    } else {
        lv_obj_remove_flag(rcTabs, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(rcBody, LV_OBJ_FLAG_SCROLLABLE);
        setText(rcTitle, "Reach");
        static const char *names[Reach::P_COUNT] = {"Packets", "Test", "Hears", "Trace"};
        const int32_t tw = (W() - 2 * PAD - 3 * 4) / 4;
        for (int i = 0; i < Reach::P_COUNT; i++) {
            lv_obj_t *b = smallButton(rcTabs, names[i], i == rc->page ? C_CYAN : C_MUTED, tw);
            if (i == rc->page) {
                lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
                lv_obj_set_style_text_color(lv_obj_get_child(b, 0), C_ON_ACCENT, 0);
                if (focusAt < 0)
                    prefer = b;
            }
            lv_obj_add_event_cb(b, [](lv_event_t *e) { self->rcShow((int)(intptr_t)lv_event_get_user_data(e)); }, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        }
        if (rc->page == Reach::P_PACKETS)
            rcPacketsPage();
        else if (rc->page == Reach::P_TEST)
            rcTestPage();
        else if (rc->page == Reach::P_HEARS)
            rcHearsPage();
        else
            rcTracePage();
    }
    lv_obj_update_layout(rcOv);
    lv_obj_scroll_to_y(rcBody, sy, LV_ANIM_OFF);
    if (focusAt >= 0 && !prefer) {
        std::vector<lv_obj_t *> stops;
        collect(rcOv, stops);
        if (!stops.empty())
            prefer = stops[std::min<size_t>((size_t)focusAt, stops.size() - 1)];
    }
    if (!lv_obj_has_flag(rcOv, LV_OBJ_FLAG_HIDDEN))
        refocus(prefer);
}

void App::rcShow(int p)
{
    if (rc->testFrom && p == Reach::P_HEARS) // one question to the server at a time
        return toast("Let the test finish first");
    if (rc->page != p) {
        rc->page = p;
        lv_obj_scroll_to_y(rcBody, 0, LV_ANIM_OFF);
        if (!rc->testFrom)
            m.reachDrop();
        if (p == Reach::P_HEARS)
            rc->hearsAsked = m.reachLinks();
        if (p == Reach::P_TRACE && !rc->tracing)
            rc->near.clear(); // repeaters heard since it was last open
    }
    rcRender();
}

lv_obj_t *App::rcViewPage(void)
{
    rc->map = plain(rcBody);
    lv_obj_set_width(rc->map, LV_PCT(100));
    lv_obj_set_flex_grow(rc->map, 1);
    lv_obj_set_style_bg_color(rc->map, C_CARD, 0);
    lv_obj_set_style_bg_opa(rc->map, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(rc->map, 8, 0);
    lv_obj_add_flag(rc->map, LV_OBJ_FLAG_CLICKABLE); // a tap: the next observer
    lv_obj_add_event_cb(rc->map, [](lv_event_t *e) { if (self->rc && self->rc->map) self->rcDraw(e); }, LV_EVENT_DRAW_MAIN_END, nullptr);
    lv_obj_add_event_cb(rc->map, [](lv_event_t *) { self->rcPick(1); }, LV_EVENT_CLICKED, nullptr);
    // on a narrow screen the text has a row of its own above the buttons
    lv_obj_t *mid = LAND ? nullptr : plain(rcBody);
    lv_obj_t *r = plain(rcBody);
    lv_obj_set_size(r, LV_PCT(100), 32);
    row(r, 4);
    auto small = [&](const char *t, lv_event_cb_t f) {
        lv_obj_t *b = button(r, t, C_CYAN, 34, 30);
        if (!LAND)
            lv_obj_set_flex_grow(b, 1);
        lv_obj_add_event_cb(b, f, LV_EVENT_CLICKED, nullptr);
        return b;
    };
    small(LV_SYMBOL_LEFT, [](lv_event_t *) { self->rcPick(-1); });
    if (!mid) {
        mid = plain(r);
        lv_obj_set_flex_grow(mid, 1);
    } else
        lv_obj_set_width(mid, LV_PCT(100));
    lv_obj_set_height(mid, 30);
    rc->line1 = label(mid, F12, C_TEXT, "");
    lv_obj_set_width(rc->line1, LV_PCT(100));
    oneLine(rc->line1);
    rc->line2 = label(mid, F10, C_MUTED, "");
    lv_obj_set_width(rc->line2, LV_PCT(100));
    oneLine(rc->line2);
    lv_obj_align(rc->line2, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_t *nx = small(LV_SYMBOL_RIGHT, [](lv_event_t *) { self->rcPick(1); });
    small(LV_SYMBOL_PLAY, [](lv_event_t *) { self->rc->play = lv_tick_get() | 1; });
    rcCaption();
    return nx;
}

void App::rcPick(int by)
{
    const int n = (int)rc->trip.seers.size();
    if (n)
        rc->pick = (rc->pick + by + n) % n;
    rcCaption();
    lv_obj_invalidate(rc->map);
}

void App::rcPacketsPage(void)
{
    rc->rows.clear();
    const uint32_t now = m.now();
    auto add = [&](const uint8_t hash[8], PktType type, uint32_t t, const std::string &right, lv_color_t rc1, const std::string &sub) {
        Reach::Row w;
        memcpy(w.hash, hash, 8);
        w.type = type, w.t = t;
        rc->rows.push_back(w);
        lv_obj_t *r = rcRow(rcBody, 38);
        lv_obj_t *nm = label(r, F14, C_TEXT, rcName(type));
        lv_obj_set_pos(nm, 8, 3);
        lv_obj_t *rt = label(r, F12, rc1, right.c_str());
        lv_obj_align(rt, LV_ALIGN_TOP_RIGHT, -8, 4);
        const std::string a = ago(now, t);
        lv_obj_t *s = label(r, F10, C_MUTED, ((a == "-" ? std::string() : a + " ago") + (sub.empty() ? "" : "  " + sub)).c_str());
        lv_obj_set_pos(s, 8, 22);
        lv_obj_set_width(s, W() - 2 * PAD - 16);
        oneLine(s);
        lv_obj_set_user_data(r, (void *)(intptr_t)(rc->rows.size() - 1));
        lv_obj_add_event_cb(
            r,
            [](lv_event_t *e) {
                const size_t i = (size_t)(intptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_current_target(e));
                if (i < self->rc->rows.size()) {
                    const Reach::Row w = self->rc->rows[i];
                    self->rcOpen(w.hash, w.type, w.t);
                }
            },
            LV_EVENT_CLICKED, nullptr);
    };
    rcSection(rcBody, "SENT BY THIS RADIO");
    int n = 0;
    for (int i = 0; i < kRcSent; i++) {
        const RcSent &s = rcSent[(rcSentAt + kRcSent - 1 - i) % kRcSent];
        if (!s.t)
            continue;
        n++;
        std::string by;
        hxr::Trip t;
        rcBuild(s.hash, t);
        for (auto &p : t.stops)
            if (p.depth == 1)
                by += (by.empty() ? "" : ", ") + rcStop(p, F10);
        char b[24];
        snprintf(b, sizeof(b), s.heard == 1 ? "%u echo" : "%u echoes", s.heard);
        add(s.hash, s.type, s.t, s.heard ? b : "no echo", s.heard ? C_GREEN : C_DIM, by.empty() ? "" : "by " + by);
    }
    if (!n)
        wrap(label(rcBody, F12, C_MUTED, "Nothing sent to the whole mesh since the radio started. Send a channel message, or use Test."));
    rcSection(rcBody, "HEARD");
    n = 0;
    for (int i = 0; i < liveCount && n < 12; i++) {
        const Packet &p = live[(liveHead + kLive - 1 - i) % kLive];
        if (p.mine || p.direct || !p.hasHash || p.type == PktType::Trace)
            continue;
        bool had = false;
        for (auto &w : rc->rows)
            had = had || !memcmp(w.hash, p.hash, 8);
        if (had)
            continue;
        n++;
        char b[16];
        snprintf(b, sizeof(b), p.pathLen == 1 ? "%u hop" : "%u hops", p.pathLen);
        add(p.hash, p.type, p.time, p.pathLen ? b : "direct", C_MUTED, rcShown(p.from, F10, ""));
    }
    if (!n)
        wrap(label(rcBody, F12, C_MUTED, "Nothing heard yet."));
}

void App::rcTestPage(void)
{
    const bool on = rc->testFrom != 0;
    lv_obj_t *ans = rc->tested ? card(rcBody, "THE ANSWER") : nullptr; // on top once there is one
    lv_obj_t *c = card(rcBody, "DOES THIS RADIO GET OUT?");
    rc->say = label(c, F12, C_MUTED, on ? "" : "Sends one advert to the whole mesh, then counts who picks it up. Move the antenna and test again to compare.");
    wrap(rc->say);
    rc->prog = lv_bar_create(c);
    lv_obj_set_size(rc->prog, LV_PCT(100), 6);
    lv_obj_set_style_bg_color(rc->prog, C_CARD2, 0);
    lv_obj_set_style_bg_opa(rc->prog, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(rc->prog, C_CYAN, LV_PART_INDICATOR);
    if (!on)
        lv_obj_add_flag(rc->prog, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *b = button(c, on ? "Stop" : LV_SYMBOL_UPLOAD " Send one advert", on ? C_MUTED : C_CYAN, LV_PCT(100), 30);
    lv_obj_add_event_cb(b, [](lv_event_t *) { self->rcTestStart(); }, LV_EVENT_CLICKED, nullptr);
    if (!ans)
        return;
    const hxr::Verdict &v = rc->v;
    c = ans;
    wrap(label(c, F20, rcTone(v.tone), v.title));
    lv_obj_t *g = plain(c);
    lv_obj_set_size(g, LV_PCT(100), LV_SIZE_CONTENT);
    row(g, 4);
    const int now[4] = {v.direct, v.repeaters, v.observers, v.km < 0 ? -1 : (int)(v.km * 10)};
    static const char *names[4] = {"direct", "repeaters", "observers", "farthest"};
    const bool cmp = rc->haveWas && (rc->was[4] != 0) == rc->testAsked;
    for (int i = 0; i < 4; i++) {
        lv_obj_t *t = plain(g);
        lv_obj_set_height(t, 48);
        lv_obj_set_flex_grow(t, 1);
        char s[24];
        snprintf(s, sizeof(s), "%d", now[i]);
        std::string val = i == 3 ? (now[3] < 0 ? "-" : rcDist(v.km)) : s;
        lv_obj_set_pos(label(t, i == 3 ? F12 : F20, C_TEXT, val.c_str()), 0, i == 3 ? 7 : 0);
        lv_obj_set_pos(label(t, F10, C_MUTED, names[i]), 0, 24);
        if (cmp && now[i] >= 0 && rc->was[i] >= 0) {
            const int d = now[i] - rc->was[i];
            snprintf(s, sizeof(s), "%+d", d);
            lv_obj_set_pos(label(t, F10, d > 0 ? C_GREEN : d < 0 ? C_RED : C_DIM, !d ? "same" : i == 3 ? ((d > 0 ? "+" : "-") + rcDist(std::abs(d) / 10.0)).c_str() : s), 0, 36);
        }
    }
    if (cmp)
        label(c, F10, C_DIM, "The last line compares with your last test.");
    if (!v.tip.empty())
        wrap(label(c, F12, C_TEXT, v.tip.c_str()));
    if (v.repeaters + v.observers > 0) {
        b = button(c, LV_SYMBOL_GPS " See its trip", C_CYAN, LV_PCT(100), 30);
        lv_obj_add_event_cb(
            b,
            [](lv_event_t *) {
                Reach &r = *self->rc;
                r.view = true, r.type = PktType::Advert, r.pick = 0, r.asked = r.testAsked;
                r.trip = r.testTrip;
                r.play = lv_tick_get() | 1;
                self->rcRender();
            },
            LV_EVENT_CLICKED, nullptr);
    }
}

void App::rcTestStart(void)
{
    if (rc->testFrom) { // Stop
        rc->testFrom = 0;
        m.reachDrop();
        return rcRender();
    }
    const std::string a = webAdvert(true); // the same spacing as the web page's
    if (a.find("\"ok\"") == std::string::npos) {
        const size_t i = a.find(":\""), j = a.rfind('"');
        return toast(i != std::string::npos && j > i + 2 ? a.substr(i + 2, j - i - 2).c_str() : "Couldn't send: try again");
    }
    m.reachDrop();
    rc->testTrip = hxr::Trip();
    memcpy(rc->was, rc->last, sizeof(rc->was));
    rc->haveWas = rc->haveLast;
    rc->testFrom = lv_tick_get() | 1;
    rc->testFirst = 0;
    rc->testAsk = rc->testFrom;
    rc->testHash = false;
    rc->tested = false;
    rc->testAsked = m.feed().server[0] != 0 && m.wifi().state != WifiStatus::OFF; // else only what this radio hears counts
    rcRender();
}

void App::rcTestTick(uint32_t t)
{
    if (!rc->testFrom)
        return;
    const uint32_t s = (t - rc->testFrom) / 1000, full = rc->testAsked ? 120 : 30, end = rc->testFirst ? std::min<uint32_t>(full, (rc->testFirst - rc->testFrom) / 1000 + 45) : full;
    if (!rc->testHash) // our advert, once it has gone out
        for (int i = 0; i < kRcSent; i++) {
            const RcSent &x = rcSent[(rcSentAt + kRcSent - 1 - i) % kRcSent];
            if (x.t && x.type == PktType::Advert && (!m.now() || m.now() - x.t <= s + 3)) {
                memcpy(rc->hash, x.hash, 8);
                rc->testHash = true;
                break;
            }
        }
    const hxr::Result *r = m.reach();
    if (rc->testHash && rc->testAsked && (int32_t)(t - rc->testAsk) >= 0 && (!r || r->state != hxr::Result::BUSY)) {
        rc->testAsk = t + 6000;
        m.reachPacket(rc->hash);
    }
    hxr::Trip trip;
    if (rc->testHash)
        rcBuild(rc->hash, trip);
    if (!rc->testFirst && !trip.seers.empty())
        rc->testFirst = t;
    if (trip.seers.size() + trip.stops.size() >= rc->testTrip.seers.size() + rc->testTrip.stops.size())
        rc->testTrip = trip; // the best look so far: while a later question runs there is less to see
    if (s < end) {
        if (rc->say && !rc->view && rc->page == Reach::P_TEST) {
            setTextFmt(rc->say, "%s  %d repeaters, %d observers so far. %u s left.", rc->testHash ? "It's out." : "Sending...", (int)rc->testTrip.stops.size(), (int)rc->testTrip.seers.size(), (unsigned)(end - s));
            lv_bar_set_range(rc->prog, 0, (int32_t)end);
            lv_bar_set_value(rc->prog, (int32_t)s, LV_ANIM_OFF);
        }
        return;
    }
    rc->testFrom = 0;
    if (!rc->testHash) {
        toast("The advert didn't go out: check the radio");
        return rcRender();
    }
    const hxr::Verdict &v = rc->v = hxr::verdict(rc->testTrip, m.radio().sf, rc->testAsked);
    rc->tested = true;
    rc->last[0] = v.direct, rc->last[1] = v.repeaters, rc->last[2] = v.observers, rc->last[3] = v.km < 0 ? -1 : (int)(v.km * 10), rc->last[4] = rc->testAsked;
    rc->haveLast = true;
    char b[80];
    snprintf(b, sizeof(b), "1 %d %d %d %d %d", rc->last[0], rc->last[1], rc->last[2], rc->last[3], rc->last[4]);
    m.saveData("reach_test", b);
    if (rc->page == Reach::P_TEST)
        rcRender();
    else
        toast((std::string("Test done: ") + v.title).c_str());
}

void App::rcHearsPage(void)
{
    const hxr::Result *r = m.reach();
    const bool mine = r && r->kind == hxr::Result::LINKS;
    auto say = [&](const char *t) { wrap(label(rcBody, F12, C_MUTED, t)); };
    auto again = [&]() {
        lv_obj_t *b = button(rcBody, LV_SYMBOL_REFRESH " Try again", C_CYAN, LV_PCT(100), 30);
        lv_obj_add_event_cb(b, [](lv_event_t *) { self->rc->hearsAsked = self->m.reachLinks(); self->rcRender(); }, LV_EVENT_CLICKED, nullptr);
    };
    if (!m.feed().server[0])
        return say("This needs a CoreScope server for your area. Set one in More > Connect > Live feed, then come back.");
    if (!mine && !rc->hearsAsked) {
        say("Wi-Fi is off. Turn it on in More, then try again.");
        return again();
    }
    if (!mine || r->state == hxr::Result::BUSY)
        return say("Adding up the last 3 days. A busy server can take up to a minute.");
    if (r->state != hxr::Result::DONE) {
        say(r->err[0] ? r->err : "No answer");
        return again();
    }
    const hxr::Links &L = r->links;
    if (!L.n)
        return say("No links in that time.");
    char b[96];
    snprintf(b, sizeof(b), "WHO HEARS YOU, LAST %s", L.days == 1 ? "DAY" : "3 DAYS");
    rcSection(rcBody, b);
    const hxr::Place me = rcMe();
    uint32_t top = 1;
    for (int i = 0; i < L.n; i++)
        top = std::max({top, L.link[i].we, L.link[i].they});
    for (int i = 0; i < L.n; i++) {
        const hxr::Link &l = L.link[i];
        lv_obj_t *w = rcRow(rcBody, 46);
        lv_obj_t *nm = label(w, F14, C_TEXT, rcShown(l.who.name, F14, l.key[0] ? l.key : "?").c_str());
        lv_obj_set_pos(nm, 8, 3);
        lv_obj_set_width(nm, W() - 2 * PAD - 84);
        oneLine(nm);
        lv_obj_align(label(w, F12, C_MUTED, rcDist(hxr::kmApart(me, l.who)).c_str()), LV_ALIGN_TOP_RIGHT, -8, 4);
        snprintf(b, sizeof(b), "heard you %lu, you heard it %lu", (unsigned long)l.they, (unsigned long)l.we);
        lv_obj_t *s = label(w, F10, !l.they ? C_AMBER : C_MUTED, !l.they ? "one-way: it doesn't hear you" : !l.we ? "it hears you, you don't hear it" : b);
        lv_obj_set_pos(s, 8, 21);
        const int32_t full = W() - 2 * PAD - 16;
        for (int k = 0; k < 2; k++) { // it heard you, you heard it
            lv_obj_t *q = plain(w);
            lv_obj_set_size(q, std::max<int32_t>(k ? (l.we ? 2 : 0) : (l.they ? 2 : 0), (int32_t)((uint64_t)(k ? l.we : l.they) * (uint32_t)full / top)), 3);
            lv_obj_set_pos(q, 8, 35 + k * 4);
            lv_obj_set_style_bg_color(q, k ? C_GREEN : C_CYAN, 0);
            lv_obj_set_style_bg_opa(q, LV_OPA_COVER, 0);
        }
    }
    if (L.more) {
        snprintf(b, sizeof(b), "%u weaker links not shown.", L.more);
        say(b);
    }
}

void App::rcTracePage(void)
{
    const int sf = m.radio().sf;
    if (rc->near.empty()) { // repeaters this radio knows, nearest first, then the ones with no place by when they were heard
        const hxr::Place me = rcMe();
        Contact c;
        for (size_t i = 0; i < m.contactCount(); i++)
            if (m.contactAt(i, c) && (c.type == NodeType::Repeater || c.type == NodeType::Room))
                rc->near.push_back(c);
        auto far = [&me](const Contact &k) {
            hxr::Place p;
            p.lat = k.lat / 1e6f, p.lon = k.lon / 1e6f;
            p.placed = k.hasPos && hxr::placedAt(p.lat, p.lon);
            const double d = hxr::kmApart(me, p);
            return d < 0 ? 1e9 : d;
        };
        std::stable_sort(rc->near.begin(), rc->near.end(), [&](const Contact &a, const Contact &b) {
            const double x = far(a), y = far(b);
            return x != y ? x < y : a.lastHeard > b.lastHeard;
        });
        if (rc->near.size() > 30)
            rc->near.resize(30);
    }
    lv_obj_t *c = card(rcBody, "TRACE A ROUTE");
    std::string way = "You";
    for (auto &k : rc->way)
        way += " > " + rcShown(k.name, F12, rcCode(k.key, 2));
    wrap(label(c, F12, C_MUTED, rc->way.empty() ? "Pick up to 6 repeaters in order. One small packet goes out along them and back." : (way + ", and back").c_str()));
    lv_obj_t *r = plain(c);
    lv_obj_set_size(r, LV_PCT(100), 30);
    row(r, 6);
    lv_obj_t *go = button(r, rc->tracing ? "Waiting for it..." : LV_SYMBOL_UPLOAD " Send trace", rc->way.empty() || rc->tracing ? C_DIM : C_CYAN, 100, 30);
    lv_obj_set_flex_grow(go, 1);
    lv_obj_add_event_cb(go, [](lv_event_t *) { self->rcTraceSend(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *cl = button(r, "Clear", C_MUTED, 70, 30);
    lv_obj_add_event_cb(cl, [](lv_event_t *) { if (!self->rc->tracing) { self->rc->way.clear(); self->rc->traced = false; self->rcRender(); } }, LV_EVENT_CLICKED, nullptr);
    if (rc->traced) {
        const Model::Trace &t = rc->tr;
        lv_obj_t *k = card(rcBody, t.done ? "SIGNAL AT EVERY STEP" : "NO ANSWER");
        if (!t.done)
            wrap(label(k, F12, C_TEXT, "It didn't come back. A step may be too weak, or a repeater on the way too old to pass traces on."));
        for (int i = 0; t.done && i <= t.n && i + 1 < (int)rc->trNames.size(); i++) {
            const double s = (i < t.n ? t.snr4[i] : t.back4) / 4.0;
            lv_obj_t *w = plain(k);
            lv_obj_set_size(w, LV_PCT(100), 26);
            lv_obj_t *nm = label(w, F12, C_TEXT, (rc->trNames[(size_t)i] + " > " + rc->trNames[(size_t)i + 1]).c_str());
            lv_obj_set_width(nm, W() - 2 * PAD - 16 - 66);
            oneLine(nm);
            char b[24];
            snprintf(b, sizeof(b), "%.2f dB", s);
            lv_obj_align(label(w, F12, rcTone(hxr::tone(s, sf)), b), LV_ALIGN_TOP_RIGHT, 0, 0);
            const int32_t full = W() - 2 * PAD - 16;
            lv_obj_t *q = plain(w);
            lv_obj_set_size(q, std::max<int32_t>(6, std::min<int32_t>(full, (int32_t)((s - hxr::snrLimit(sf)) / 25 * full))), 4);
            lv_obj_set_pos(q, 0, 18);
            lv_obj_set_style_radius(q, 2, 0);
            lv_obj_set_style_bg_color(q, rcTone(hxr::tone(s, sf)), 0);
            lv_obj_set_style_bg_opa(q, LV_OPA_COVER, 0);
        }
    }
    if (rc->near.empty())
        return wrap(label(rcBody, F12, C_MUTED, "No repeater has been heard yet."));
    for (size_t i = 0; i < rc->near.size(); i++) {
        const Contact &k = rc->near[i];
        int at = 0;
        for (size_t j = 0; j < rc->way.size(); j++)
            if (!memcmp(rc->way[j].key, k.key, 6))
                at = (int)j + 1;
        lv_obj_t *w = rcRow(rcBody, 30);
        char b[8];
        snprintf(b, sizeof(b), "%d", at);
        lv_obj_align(label(w, F14, at ? C_CYAN : C_DIM, at ? b : "+"), LV_ALIGN_LEFT_MID, 8, 0);
        lv_obj_t *nm = label(w, F14, at ? C_CYAN : C_TEXT, rcShown(k.name, F14, rcCode(k.key, 2)).c_str());
        lv_obj_set_width(nm, W() - 2 * PAD - 24 - 74);
        oneLine(nm);
        lv_obj_align(nm, LV_ALIGN_LEFT_MID, 24, 0);
        hxr::Place p;
        p.lat = k.lat / 1e6f, p.lon = k.lon / 1e6f, p.placed = k.hasPos && hxr::placedAt(p.lat, p.lon);
        const double d = hxr::kmApart(rcMe(), p);
        lv_obj_align(label(w, F10, C_MUTED, d < 0 ? (ago(m.now(), k.lastHeard) + " ago").c_str() : rcDist(d).c_str()), LV_ALIGN_RIGHT_MID, -8, 0);
        lv_obj_set_user_data(w, (void *)(intptr_t)i);
        lv_obj_add_event_cb(
            w,
            [](lv_event_t *e) {
                self->rcWay((size_t)(intptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_current_target(e)));
            },
            LV_EVENT_CLICKED, nullptr);
    }
}

void App::rcWay(size_t i)
{
    if (!rc || rc->tracing || i >= rc->near.size())
        return;
    const Contact c = rc->near[i];
    auto had = std::find_if(rc->way.begin(), rc->way.end(), [&](const Contact &x) { return !memcmp(x.key, c.key, 6); });
    if (had != rc->way.end())
        rc->way.erase(had);
    else if (rc->way.size() < 6)
        rc->way.push_back(c);
    else
        toast("Six at most");
    rc->traced = false;
    rcRender();
}
bool App::rcView(void) const { return rc && rc->view; }
const char *App::rcVerdict(void) const { return rc && rc->tested ? rc->v.title : ""; }

void App::rcTraceSend(void)
{
    if (rc->tracing || rc->way.empty())
        return;
    std::vector<Contact> all = rc->way;
    for (size_t i = rc->way.size() - 1; i-- > 0;)
        all.push_back(rc->way[i]);
    uint8_t codes[16];
    rc->trNames.assign(1, "You");
    for (size_t i = 0; i < all.size() && i < sizeof(codes); i++) {
        codes[i] = all[i].key[0];
        rc->trNames.push_back(rcShown(all[i].name, F12, rcCode(all[i].key, 2)));
    }
    rc->trNames.push_back("You");
    if (!m.sendTrace(codes, (int)all.size()))
        return toast("Couldn't send: try again in a moment");
    rc->tracing = true;
    rc->traced = false;
    rcRender();
}

// every pass while Reach is open
void App::rcTick(uint32_t t)
{
    if (!rc)
        return;
    if (awake && (rc->testFrom || rc->tracing))
        lastInput = t; // the screen stays on for the answer
    if (rc->tracing) {
        const Model::Trace tr = m.trace();
        if (!tr.busy) {
            rc->tracing = false;
            rc->traced = true;
            rc->tr = tr;
            if (!rc->view && rc->page == Reach::P_TRACE)
                rcRender();
        }
    }
    if (rc->testFrom && t - rc->testLook >= 500) {
        rc->testLook = t;
        rcTestTick(t);
        if (!rc)
            return;
    }
    const hxr::Result *r = m.reach();
    if (r && r->seq != rc->seq) {
        rc->seq = r->seq;
        if (rc->view && r->state != hxr::Result::BUSY && !rc->testFrom) {
            std::string was; // the observer picked stays picked when more of the answer comes in
            if (rc->pick < (int)rc->trip.seers.size())
                was = rc->trip.seers[(size_t)rc->pick].at.name;
            rcBuild(rc->hash, rc->trip);
            rc->pick = 0;
            for (size_t i = 0; !was.empty() && i < rc->trip.seers.size(); i++)
                if (was == rc->trip.seers[i].at.name)
                    rc->pick = (int)i;
            rc->play = t | 1;
            rcCaption();
        } else if (!rc->view && rc->page == Reach::P_HEARS)
            rcRender();
    }
    if (rcDirty && !rc->view && rc->page == Reach::P_PACKETS && t - rc->listed >= 1000) {
        rc->listed = t;
        rcRender();
    }
    if (rc->view && rc->play && rc->map && t - rc->drawn >= 40) { // the replay
        rc->drawn = t;
        lv_obj_invalidate(rc->map);
        if ((t - rc->play) / RC_HOP_MS > (uint32_t)rc->trip.hops + 2)
            rc->play = 0; // over: drawn whole, then still
    }
}
