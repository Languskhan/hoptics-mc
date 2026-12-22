// Hoptics Zero: the Chasqui team page (zero_team.h). MIT licence, see LICENSE.
#include "zero_team.h"
#include "zero_insights.h"
#include "zero_model.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

LV_FONT_DECLARE(hx_emoji_12)
LV_FONT_DECLARE(hx_emoji_14)

namespace hz
{
namespace
{
const lv_color_t BG = lv_color_hex(0x0A0F14), BAR = lv_color_hex(0x0E151C), CARD = lv_color_hex(0x131B24), LINE = lv_color_hex(0x243141),
                 TEXT = lv_color_hex(0xE6EDF3), MUTED = lv_color_hex(0x9AA8B6), CYAN = lv_color_hex(0x22D3EE), RED = lv_color_hex(0xF87171),
                 AMBER = lv_color_hex(0xFBBF24), GREEN = lv_color_hex(0x34D399), VIOLET = lv_color_hex(0xA78BFA), MINT = lv_color_hex(0x6EE7B7);
constexpr int kTop = 22, kFoot = 44;
constexpr int32_t kHoldMs = 1500;
const lv_font_t *const F10 = &lv_font_montserrat_10, *const F12 = &hx_emoji_12, *const F14 = &hx_emoji_14;

lv_obj_t *box(lv_obj_t *p, int x, int y, int w, int h, lv_color_t c)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}
// a line of text, cut with "..." where it doesn't fit; text a font can't draw becomes a plain look-alike
lv_obj_t *words(lv_obj_t *p, const lv_font_t *f, lv_color_t c, int x, int y, int w, const std::string &t, bool right = false)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_size(l, w, lv_font_get_line_height(f));
    if (right)
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text(l, ins::tvText(t.c_str(), f).c_str());
    return l;
}
void put(lv_obj_t *l, const std::string &t, lv_color_t c)
{
    const std::string v = ins::tvText(t.c_str(), lv_obj_get_style_text_font(l, LV_PART_MAIN));
    if (v != lv_label_get_text(l))
        lv_label_set_text(l, v.c_str());
    lv_obj_set_style_text_color(l, c, 0);
}
} // namespace

void TeamPage::open()
{
    hx::Chasqui *c = app.team();
    if (!c || !c->on())
        return;
    if (!root) {
        app.selectTab(hx::App::T_HOME); // the page behind it draws nothing, and the Map tab lets go of the tiles
        W = lv_display_get_horizontal_resolution(lv_obj_get_display(app.root()));
        H = lv_display_get_vertical_resolution(lv_obj_get_display(app.root()));
        mapH = H - kTop - kFoot;
        root = box(app.root(), 0, 0, W, H, BG);
        lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb( // it goes with the screens when they are built again (another theme)
            root, [](lv_event_t *e) { ((TeamPage *)lv_event_get_user_data(e))->root = nullptr; }, LV_EVENT_DELETE, this);
        lv_obj_t *t = box(root, 0, 0, W, kTop, BAR);
        top = words(t, F12, TEXT, 8, 4, W / 2, "");
        topR = words(t, F12, MUTED, W / 2, 4, W / 2 - 8, "", true);
        TeamMap::Look k;
        k.name = F10, k.small = F10, k.r = 5;
        lv_obj_set_pos(map.create(root, &app, W, mapH, k), 0, kTop);
        lv_obj_t *f = box(root, 0, H - kFoot, W, kFoot, BAR);
        lv_obj_set_style_border_side(f, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_width(f, 1, 0);
        lv_obj_set_style_border_color(f, LINE, 0);
        line1 = words(f, F14, TEXT, 8, 4, W * 45 / 100, "");
        line1R = words(f, F12, MUTED, 8 + W * 45 / 100, 5, W * 55 / 100 - 16, "", true);
        line2 = words(f, F12, MUTED, 8, 24, W - 12, "");
        lv_label_set_recolor(line2, true);
        panel = box(root, 0, kTop, W, H - kTop, BG);
        hold = box(root, 0, H - kFoot, W, kFoot, lv_color_hex(0x7F1D1D));
        holdBar = box(hold, 0, 0, 0, kFoot, RED);
        words(hold, F14, TEXT, 0, 12, W, "Keep holding: NEED HELP", false);
        lv_obj_set_style_text_align(lv_obj_get_child(hold, 1), LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_flag(hold, LV_OBJ_FLAG_HIDDEN);
        map.fit();
    }
    // straight to whoever needs help
    if (c->runnerCount() && c->runner(0).help) {
        map.select(c->runner(0).name);
        if (c->runner(0).hasPos)
            map.centre(c->runner(0).lat, c->runner(0).lon, 14);
    }
    go(MAP);
}

void TeamPage::close()
{
    helpAt = 0;
    if (root)
        lv_obj_delete(root); // its delete event clears root
    items.clear();
    input.clear();
}

const hx::Chasqui::Runner *TeamPage::chosen() const
{
    hx::Chasqui *c = app.team();
    for (int i = 0; c && !map.selected().empty() && i < c->runnerCount(); i++)
        if (map.selected() == c->runner(i).name)
            return &c->runner(i);
    return nullptr;
}

void TeamPage::say(bool ok, const std::string &okText, const char *err) { app.teamSay(ok, okText.c_str(), err); }

void TeamPage::go(Mode m)
{
    if (m != mode)
        at = 0;
    mode = m;
    map.cross(m == MAP || m == MARK || m == LABEL);
    draw();
}

// what the menu lists now
void TeamPage::draw()
{
    hx::Chasqui *c = app.team();
    if (!root || !c)
        return;
    if (!c->on())
        return close();
    drawnVer = c->version(), drawnAt = lv_tick_get();
    items.clear();
    auto add = [&](const std::string &t, const std::string &r, lv_color_t col, int id) { items.push_back({t, r, col, id}); };
    char b[96];
    switch (mode) {
    case MAP:
    case LABEL:
    case EDIT:
        break;
    case STATUS:
        for (int st : CHQ_LABEL_ST)
            if (c->stOffered(st))
                add(c->stName(st), st == c->myStatus() ? "now" : "", teamColor(st), st);
        break;
    case REPORT:
        for (int i = 0; i < c->quickCount(); i++)
            add(c->quickAt(i).text, "", MINT, i);
        break;
    case MARK:
        for (int i = 0; i < MK_N; i++)
            add(teamMarkWord(i), "", VIOLET, i);
        break;
    case LIST:
        for (int i = 0; i < c->runnerCount(); i++) {
            const auto &u = c->runner(i);
            const std::string wh = u.hasPos ? teamWhere(app, u.lat, u.lon) : "no position", role = hx::Chasqui::roleName(u.role);
            add(u.name + (role.empty() ? "" : " (" + role + ")"),
                std::string(c->stName(u.st)) + "  " + (wh.empty() ? "" : wh + "  ") + teamAge(u.seenMs) + (c->answered(u) ? "  " LV_SYMBOL_OK : ""), teamColor(u.st), i);
        }
        break;
    case WHO:
        if (const auto *u = chosen()) {
            if (u->help && !u->going)
                add("I'm on my way", "", CYAN, 1);
            if (u->help && !u->acked && c->post())
                add("Answer: we have your call", "", GREEN, 2);
            if (u->hasPos)
                add("Show on the map", teamWhere(app, u->lat, u->lon), TEXT, 3);
            if (c->post())
                add("Role", u->role ? hx::Chasqui::roleName(u->role) : "none", VIOLET, 4);
        }
        break;
    case MARKS:
        for (int i = 0; i < c->markCount(); i++) {
            const auto &k = c->markAt(i);
            add(std::string(teamMarkWord(k.kind)) + (k.label[0] ? ": " + std::string(k.label) : ""),
                teamWhere(app, k.lat, k.lon) + "  " + (k.mine ? "you" : k.owner), k.kind == MK_HAZ ? AMBER : VIOLET, i);
        }
        break;
    case LOG:
        for (int i = 0; i < c->logCount(); i++) {
            const auto &l = c->logAt(i);
            add(std::string(l.who) + ": " + l.text, teamAge(l.ms), l.kind == hx::Chasqui::LG_HELP ? RED : TEXT, i);
        }
        break;
    case POST: {
        snprintf(b, sizeof(b), "%d of %d answered", c->rollTotal() - c->rollMissing(), c->rollTotal());
        add("Call the roll", c->rollSeq() ? "last: #" + std::to_string(c->rollSeq()) : "", AMBER, 1);
        if (c->rollSeq())
            add("Ask again: who hasn't answered", b, AMBER, 2);
        if (c->owns()) {
            add("Status button names", "", CYAN, 3);
            add("Quick reports", std::to_string(c->quickCount()), CYAN, 4);
        }
        add("Team log", "", TEXT, 5);
        break;
    }
    case NAMES:
        for (int i = 0; i < CHQ_LABELS; i++)
            add(CHQ_ST[CHQ_LABEL_ST[i]], names[i][0] ? names[i] : (i < 4 ? "as it is" : "hidden"), teamColor(CHQ_LABEL_ST[i]), i);
        add("Send to the team", edited ? "changed" : "", GREEN, 100);
        break;
    case QUICKS:
        for (int i = 0; i < CHQ_QUICKS; i++)
            add(quicks[i].empty() ? "(empty)" : quicks[i], "", quicks[i].empty() ? MUTED : MINT, i);
        add("Send to the team", edited ? "changed" : "", GREEN, 100);
        break;
    }
    at = std::max(0, std::min(at, (int)items.size() - 1));
    lv_obj_clean(panel);
    switch (mode) {
    case STATUS: menu("Your status", CYAN, 2, true); break;
    case REPORT: menu("Quick report, with your position", MINT, 2, true); break;
    case MARK: menu("Marker, at the cross on the map", VIOLET, 2, true); break;
    case LIST: menu("Teammates", CYAN, 1, false); break;
    case WHO: menu(map.selected().c_str(), CYAN, 1, true); break;
    case MARKS: menu("Markers   Enter: show   X: remove yours", VIOLET, 1, false); break;
    case LOG: menu("Team log", CYAN, 1, false); break;
    case POST: menu("Command post", AMBER, 1, true); break;
    case NAMES: menu("Status names   Enter: change", CYAN, 1, false); break;
    case QUICKS: menu("Quick reports   Enter: change", MINT, 1, false); break;
    case LABEL:
    case EDIT: {
        words(panel, F14, CYAN, 10, 10, W - 20, title);
        lv_obj_t *f = box(panel, 10, 36, W - 20, 30, CARD);
        lv_obj_set_style_border_width(f, 1, 0);
        lv_obj_set_style_border_color(f, CYAN, 0);
        lv_obj_set_style_radius(f, 6, 0);
        words(f, F14, TEXT, 8, 6, W - 40, input + "_");
        words(panel, F12, MUTED, 10, 76, W - 20, mode == LABEL ? "Enter: send the marker    Esc: back" : "Enter: keep    Esc: back");
        break;
    }
    default: break;
    }
    lv_obj_set_flag(panel, LV_OBJ_FLAG_HIDDEN, mode == MAP);
    snprintf(b, sizeof(b), "%s%s", c->team(), c->post() ? "  " LV_SYMBOL_HOME : "");
    put(top, b, TEXT);
    if (c->channel() < 0)
        put(topR, LV_SYMBOL_WARNING " channel missing: join again", RED);
    else {
        if (c->post() && c->rollSeq())
            snprintf(b, sizeof(b), "Roll #%u: %d of %d", c->rollSeq(), c->rollTotal() - c->rollMissing(), c->rollTotal());
        else
            snprintf(b, sizeof(b), "%d teammate%s", c->runnerCount(), c->runnerCount() == 1 ? "" : "s");
        put(topR, b, MUTED);
    }
    bottom();
}

void TeamPage::bottom()
{
    hx::Chasqui *c = app.team();
    const auto *u = chosen();
    if (c->myStatus() == ST_HELP) {
        put(line1, "You: NEED HELP", RED);
        put(line1R, c->helpAnswers() ? c->helpAnswer(c->helpAnswers() - 1) : "no answer yet", c->helpAnswers() ? GREEN : MUTED);
    } else if (u) {
        put(line1, std::string(u->name) + "  " + c->stName(u->st), teamColor(u->st));
        std::string r = u->hasPos ? teamWhere(app, u->lat, u->lon) : "no position";
        if (u->help && u->going)
            r += "  you're going";
        else if (u->help)
            r += "  Enter: go";
        else
            r += "  " + teamAge(u->seenMs);
        put(line1R, r, u->help ? TEXT : MUTED);
    } else {
        put(line1, std::string("You  ") + c->stName(c->myStatus()), teamColor(c->myStatus()));
        double la, lo;
        put(line1R, app.teamPos(la, lo) ? "Tab: next teammate" : "No GPS fix", MUTED);
    }
    lv_label_set_text(line2, c->post() ? "#22D3EE S#tatus #22D3EE R#eport #22D3EE M#ark #22D3EE L#ist #FBBF24 O#ps #F87171 H#elp"
                                       : "#22D3EE S#tatus  #22D3EE R#eport  #22D3EE M#ark  #22D3EE P#osition  #22D3EE L#ist  #F87171 H#elp");
}

// the list over the map, the chosen line always in view
void TeamPage::menu(const char *t, lv_color_t c, int cols, bool numbers)
{
    words(panel, F12, c, 8, 4, W - 16, t);
    const int y0 = 23, room = H - kTop - y0 - 3;
    if (items.empty()) {
        words(panel, F12, MUTED, 8, y0 + 8, W - 16, mode == LIST ? "No teammates heard yet. They show as they arrive." : "Nothing here yet.");
        return;
    }
    const int lines = ((int)items.size() + cols - 1) / cols, rh = cols > 1 ? std::max(24, std::min(30, room / lines)) : 24, fit = std::max(1, room / rh);
    const int first = std::max(0, std::min(at / cols - fit / 2, lines - fit));
    const int cw = (W - 12 - (cols - 1) * 4) / cols;
    for (int i = first * cols; i < (int)items.size() && i / cols < first + fit; i++) {
        const Item &it = items[(size_t)i];
        const bool on = i == at;
        lv_obj_t *r = box(panel, 6 + i % cols * (cw + 4), y0 + (i / cols - first) * rh, cw, rh - 3, on ? lv_color_mix(it.c, CARD, 60) : CARD);
        lv_obj_set_style_radius(r, 5, 0);
        lv_obj_set_style_border_width(r, on ? 2 : 1, 0);
        lv_obj_set_style_border_color(r, on ? it.c : LINE, 0);
        const int bw = on ? 2 : 1, ty = (rh - 3 - lv_font_get_line_height(F12)) / 2 - bw;
        int x = 8 - bw;
        if (numbers && i < 9) {
            words(r, F12, MUTED, x, ty, 12, std::to_string(i + 1));
            x += 14;
        }
        lv_point_t s = {0, 0};
        if (!it.right.empty()) {
            const std::string rt = ins::tvText(it.right.c_str(), F12);
            lv_text_get_size(&s, rt.c_str(), F12, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            s.x = std::min(s.x + 2, (cw - x) * 3 / 5);
            words(r, F12, MUTED, cw - 8 - s.x - bw, ty, s.x, it.right, true);
            s.x += 6;
        }
        words(r, F12, it.c, x, ty, cw - x - 8 - s.x - bw, it.text);
    }
    if (lines > fit) { // more above or below
        lv_obj_t *l = words(panel, F10, MUTED, W - 60, 5, 52, std::to_string(at + 1) + "/" + std::to_string(items.size()), true);
        (void)l;
    }
}

void TeamPage::next(int dir)
{
    hx::Chasqui *c = app.team();
    const int n = c->runnerCount();
    if (!n)
        return;
    int i = -1;
    for (int k = 0; k < n; k++)
        if (map.selected() == c->runner(k).name)
            i = k;
    i = i < 0 ? 0 : (i + dir + n) % n;
    map.select(c->runner(i).name);
    if (c->runner(i).hasPos)
        map.centre(c->runner(i).lat, c->runner(i).lon);
}

bool TeamPage::wantsHelpKey() const { return isOpen() && mode != LABEL && mode != EDIT; }

void TeamPage::helpDown(uint32_t ms)
{
    if (!root || helpAt || helpHeld)
        return;
    helpAt = ms | 1;
    lv_obj_set_width(holdBar, 0);
    lv_obj_remove_flag(hold, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(hold);
}

void TeamPage::helpUp()
{
    const bool ask = helpAt != 0;
    helpAt = 0, helpHeld = false;
    if (!root)
        return;
    lv_obj_add_flag(hold, LV_OBJ_FLAG_HIDDEN);
    if (ask) // let go early: the shared box asks, on Cancel
        app.teamAskHelp();
}

bool TeamPage::key(uint32_t k)
{
    using namespace hx;
    hx::Chasqui *c = app.team();
    if (!root || !c || !c->on())
        return false;
    if (helpAt) // another key while H is held: it was a slip
        helpAt = 0, helpHeld = true, lv_obj_add_flag(hold, LV_OBJ_FLAG_HIDDEN);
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
    if (mode == LABEL || mode == EDIT) {
        const size_t max = mode == LABEL ? 24 : editFrom == NAMES ? CHQ_LABEL : CHQ_QKEY + 1 + CHQ_QTEXT;
        if (k == K_BACK) {
            go(mode == LABEL ? MARK : editFrom);
        } else if (k == K_BKSP) {
            if (!input.empty())
                input.pop_back();
            draw();
        } else if (k == K_ENTER && mode == LABEL) {
            double la, lo;
            char err[96] = "Move the map to where it goes";
            const bool ok = map.middle(la, lo) && c->mark(kind, la, lo, input.c_str(), err, sizeof(err));
            say(ok, LV_SYMBOL_OK " Marker sent to the team", err);
            if (ok)
                go(MAP);
        } else if (k == K_ENTER) {
            if (editFrom == NAMES)
                snprintf(names[editing], sizeof(names[0]), "%s", input.c_str());
            else
                quicks[editing] = input;
            edited = true;
            const Mode back = editFrom;
            go(back);
            at = editing;
            draw();
        } else if (k >= 0x20 && k < 0x7F && input.size() < max) {
            input += (char)k;
            draw();
        }
        return true;
    }
    // a menu's letters open the others straight from it (X takes a marker away)
    const bool jump = k < 0x80 && k && strchr("sSrRmMlLkKgGoO", (int)k);
    if (mode != MAP && !jump) {
        const int cols = mode == STATUS || mode == REPORT || mode == MARK ? 2 : 1, n = (int)items.size();
        if (k == K_BACK || k == K_BKSP) {
            go(mode == LOG && c->post() ? POST : mode == NAMES || mode == QUICKS ? POST : MAP);
        } else if (k == K_UP || k == K_DOWN) {
            const int to = at + (k == K_UP ? -cols : cols);
            if (to >= 0 && to < n)
                at = to;
            draw();
        } else if (k == K_LEFT || k == K_RIGHT || k == K_TAB) {
            if (n)
                at = (at + (k == K_LEFT ? n - 1 : 1)) % n;
            draw();
        } else if (k == K_ENTER) {
            if (at < n)
                pick(items[(size_t)at].id);
        } else if (k >= '1' && k <= '9' && (int)(k - '1') < n && (mode == STATUS || mode == REPORT || mode == MARK || mode == WHO || mode == POST)) {
            at = (int)(k - '1');
            pick(items[(size_t)at].id);
        } else if ((k == 'x' || k == 'X') && mode == MARKS && at < n) {
            char err[96] = "";
            const std::string id = c->markAt(items[(size_t)at].id).id;
            const bool mine = c->markAt(items[(size_t)at].id).mine;
            say(mine && c->unmark(id.c_str(), err, sizeof(err)), "Marker removed", mine ? err : "Only markers you placed can be removed");
            draw();
        }
        return true;
    }
    const int step = std::max(12, mapH / 5);
    char err[96];
    switch (k) {
    case K_UP: map.pan(0, -step); break;
    case K_DOWN: map.pan(0, step); break;
    case K_LEFT: map.pan(-step, 0); break;
    case K_RIGHT: map.pan(step, 0); break;
    case '+':
    case '=': map.zoom(1); break;
    case '-':
    case '_': map.zoom(-1); break;
    case K_TAB:
        next(1);
        bottom();
        break;
    case K_ENTER:
        if (chosen())
            go(WHO);
        else
            next(1), bottom();
        break;
    case K_BACK:
    case K_BKSP:
        if (!map.selected().empty()) {
            map.select("");
            map.fit();
            bottom();
        } else
            close();
        break;
    // the keys with the Zero's arrows on them, as on the Map tab
    case 'f':
    case 'F': map.pan(0, -step); break;
    case 'x':
    case 'X': map.pan(0, step); break;
    case 'z':
    case 'Z': map.pan(-step, 0); break;
    case 'c':
    case 'C': map.pan(step, 0); break;
    case 'a':
    case 'A': map.fit(); break;
    case 's':
    case 'S': go(STATUS); break;
    case 'r':
    case 'R': go(REPORT); break;
    case 'm':
    case 'M': go(MARK); break;
    case 'l':
    case 'L': go(LIST); break;
    case 'k':
    case 'K': go(MARKS); break;
    case 'g':
    case 'G': go(LOG); break;
    case 'p':
    case 'P': say(c->sharePos(err, sizeof(err)), LV_SYMBOL_GPS " Position sent to the team", err); break;
    case 'o':
    case 'O':
        if (c->post())
            go(POST);
        else
            say(false, "", "Command post is off: More > Messages > CHASQUI TEAM");
        break;
    default: break;
    }
    return true;
}

void TeamPage::pick(int id)
{
    hx::Chasqui *c = app.team();
    char err[96] = "";
    bool ok = false;
    const auto *u = chosen();
    const std::string who = u ? u->name : "";
    switch (mode) {
    case STATUS:
        ok = c->setStatus(id, err, sizeof(err));
        say(ok, std::string(LV_SYMBOL_OK " Status ") + c->stName(id) + " sent", err);
        break;
    case REPORT:
        ok = c->quick(id, err, sizeof(err));
        say(ok, std::string(LV_SYMBOL_OK " Sent: ") + c->quickAt(id).text, err);
        break;
    case MARK:
        kind = id;
        input.clear();
        title = std::string(teamMarkWord(id)) + ": a label, if you like";
        return go(LABEL);
    case LIST:
        if (id < c->runnerCount()) {
            map.select(c->runner(id).name);
            if (c->runner(id).hasPos)
                map.centre(c->runner(id).lat, c->runner(id).lon);
        }
        ok = true;
        break;
    case WHO:
        if (id == 1)
            ok = c->onMyWay(who.c_str(), err, sizeof(err)), say(ok, LV_SYMBOL_OK " " + who + " sees that you're on the way", err);
        else if (id == 2)
            ok = c->answerHelp(who.c_str(), err, sizeof(err)), say(ok, LV_SYMBOL_OK " " + who + " sees that you have the call", err);
        else if (id == 3 && u) {
            map.centre(u->lat, u->lon, 15);
            ok = true;
        } else if (id == 4 && u) {
            c->setRole(who.c_str(), (uint8_t)((u->role + 1) % hx::Chasqui::RL_N));
            return draw();
        }
        break;
    case MARKS:
        if (id < c->markCount())
            map.centre(c->markAt(id).lat, c->markAt(id).lon, 14);
        ok = true;
        break;
    case POST:
        if (id == 1)
            ok = c->rollCall(err, sizeof(err)), say(ok, LV_SYMBOL_BELL " Roll call sent", err);
        else if (id == 2)
            ok = c->askAgain(err, sizeof(err)), say(ok, LV_SYMBOL_BELL " Asked again: only those who haven't answered", err);
        else if (id == 3) {
            for (int i = 0; i < CHQ_LABELS; i++)
                snprintf(names[i], sizeof(names[0]), "%s", c->label(i));
            edited = false;
            return go(NAMES);
        } else if (id == 4) {
            for (int i = 0; i < CHQ_QUICKS; i++)
                quicks[i] = i < c->quickCount() ? std::string(c->quickAt(i).key) + "=" + c->quickAt(i).text : "";
            edited = false;
            return go(QUICKS);
        } else
            return go(LOG);
        break;
    case NAMES:
        if (id < CHQ_LABELS) {
            editing = id, editFrom = NAMES, input = names[id];
            title = std::string("The team's name for ") + CHQ_ST[CHQ_LABEL_ST[id]];
            return go(EDIT);
        }
        ok = c->setLabels(names, err, sizeof(err));
        say(ok, LV_SYMBOL_OK " Status names on their way to the team", err);
        break;
    case QUICKS: {
        if (id < CHQ_QUICKS) {
            editing = id, editFrom = QUICKS, input = quicks[id];
            title = "WORD=text, like FUEL=Need fuel. Empty: none";
            return go(EDIT);
        }
        chq_quick_t q[CHQ_QUICKS] = {};
        int n = 0;
        for (const std::string &l : quicks) {
            if (l.empty())
                continue;
            const size_t eq = l.find('=');
            if (eq == std::string::npos || eq > CHQ_QKEY || l.size() - eq - 1 > CHQ_QTEXT) {
                n = -1;
                break;
            }
            for (size_t i = 0; i < eq; i++) // typed in small letters: the word goes out in capitals
                q[n].key[i] = l[i] >= 'a' && l[i] <= 'z' ? (char)(l[i] - 32) : l[i];
            memcpy(q[n].text, l.c_str() + eq + 1, l.size() - eq - 1);
            n++;
        }
        ok = n > 0 && c->setQuicks(q, n, err, sizeof(err));
        say(ok, LV_SYMBOL_OK " Quick reports on their way to the team", n < 0 ? "Each one: a word, = and its text, like FUEL=Need fuel" : n ? err : "One to eight quick reports");
        break;
    }
    default: break;
    }
    if (ok)
        go(mode == POST || mode == NAMES || mode == QUICKS ? POST : MAP);
    else
        draw();
}

void TeamPage::tick(uint32_t ms)
{
    if (!root)
        return;
    hx::Chasqui *c = app.team();
    if (!c || !c->on())
        return close();
    if (helpAt) {
        // signed: the stamp (made odd, as 0 means "not held") can be a millisecond ahead of the clock, which must read
        // as "just pressed", never as held for weeks
        const int32_t held = std::max<int32_t>(0, (int32_t)(ms - helpAt));
        lv_obj_set_width(holdBar, (int)(std::min(held, kHoldMs) * W / kHoldMs));
        if (!app.ready()) {
            helpAt = 0; // the screen went off or locked under the finger
        } else if (held >= kHoldMs) {
            helpAt = 0, helpHeld = true;
            lv_obj_add_flag(hold, LV_OBJ_FLAG_HIDDEN);
            helpUntil = ms + 65000, helpNext = ms; // the longest gap there is (ten messages a minute), and a little
            if (!helpUntil)
                helpUntil = 1;
            go(MAP);
        }
    }
    // held means sent: a gap between messages only delays it, by a second or so
    if (helpUntil && (int32_t)(ms - helpNext) >= 0) {
        char err[96] = "";
        helpNext = ms + 500;
        if (c->help("", err, sizeof(err))) {
            helpUntil = 0;
            say(true, LV_SYMBOL_WARNING " NEED HELP sent. Set OK when you're safe.", err);
            draw();
        } else if ((int32_t)(ms - helpUntil) >= 0) {
            helpUntil = 0;
            say(false, "", err);
        } else
            say(true, std::string(LV_SYMBOL_WARNING " NEED HELP goes in a moment. ") + err, err);
    }
    if (!app.ready())
        return;
    map.tick(ms);
    const uint32_t t = lv_tick_get(), since = t - drawnAt;
    if (since < 1000 || (c->version() == drawnVer && since < 15000))
        return;
    if (!map.fitted())
        map.fit();
    map.redraw();
    if (mode == LABEL || mode == EDIT) { // a line being typed isn't touched
        drawnVer = c->version(), drawnAt = t;
        return bottom();
    }
    draw();
}
} // namespace hz
