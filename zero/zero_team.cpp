// Hoptics Zero: the Chasqui team page (zero_team.h). MIT licence, see LICENSE.
#include "zero_team.h"
#include "zero_page.h"
#include "zero_insights.h"
#include "zero_model.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace hz
{
using namespace page;
namespace
{
constexpr int32_t kHoldMs = 1500;
constexpr int kAllMarks = 1000; // a menu line: every marker
constexpr lv_opa_t kBarOpa = LV_OPA_50; // streets show through, the words still read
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
        root = box(app.root(), 0, 0, W, H, BG);
        lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb( // it goes with the screens when they are built again (another theme)
            root, [](lv_event_t *e) { ((TeamPage *)lv_event_get_user_data(e))->root = nullptr; }, LV_EVENT_DELETE, this);
        // the map is the whole screen; what the bars say lies over it
        TeamMap::Look k;
        k.name = F10, k.small = F10, k.r = 5, k.hint = "zoom: I in, U out", k.top = kTop, k.foot = kFoot;
        map.create(root, &app, W, H, k);
        lv_obj_t *t = box(root, 0, 0, W, kTop, BAR);
        lv_obj_set_style_bg_opa(t, kBarOpa, 0);
        top = words(t, F12, TEXT, 8, 4, W / 2, "");
        topR = words(t, F12, MUTED, W / 2, 4, W / 2 - 8, "", true);
        lv_obj_t *f = box(root, 0, H - kFoot, W, kFoot, BAR);
        lv_obj_set_style_bg_opa(f, kBarOpa, 0);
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
        words(hold, F14, lv_color_white(), 0, 12, W, "Keep holding: NEED HELP", false);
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
    helpAt = 0, helpHeld = false; // H may be let go after the page is gone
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
                add(c->stName(st), st == c->myStatus() ? "now" : "", ink(teamColor(st)), st);
        break;
    case REPORT:
        for (int i = 0; i < c->quickCount(); i++)
            add(c->quickAt(i).text, "", MINT, i);
        break;
    case MARK:
        for (int i = 0; i < MK_N; i++)
            add(teamMarkWord(i), "", VIOLET, i);
        add("All markers", std::to_string(c->markCount()), CYAN, kAllMarks);
        break;
    case LIST:
        for (int i = 0; i < c->runnerCount(); i++) {
            const auto &u = c->runner(i);
            const std::string wh = u.hasPos ? teamWhere(app, u.lat, u.lon) : "no position", role = hx::Chasqui::roleName(u.role);
            add(u.name + (role.empty() ? "" : " (" + role + ")"),
                std::string(c->stName(u.st)) + "  " + (wh.empty() ? "" : wh + "  ") + teamAge(u.seenMs) + (c->oldPos(u) ? "  (place: " + teamAge(u.posMs) + ")" : "") + (c->answered(u) ? "  " LV_SYMBOL_OK : ""), ink(teamColor(u.st)), i);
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
        if (c->markCount())
            add("Clear all markers", "", RED, kAllMarks);
        break;
    case LOG:
        for (int i = 0; i < c->logCount(); i++) {
            const auto &l = c->logAt(i);
            add(std::string(l.who) + ": " + l.text, teamAge(l.ms), l.kind == hx::Chasqui::LG_HELP ? RED : c->markFor(l.owner, l.id) ? VIOLET : TEXT, i); // violet: a marker still on the map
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
        add("Markers", std::to_string(c->markCount()), VIOLET, 6);
        break;
    }
    case NAMES:
        for (int i = 0; i < CHQ_LABELS; i++)
            add(CHQ_ST[CHQ_LABEL_ST[i]], names[i][0] ? names[i] : (i < 4 ? "as it is" : "hidden"), ink(teamColor(CHQ_LABEL_ST[i])), i);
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
    case MARKS: menu("Markers   Enter: show   Del: remove", VIOLET, 1, false); break;
    case LOG: menu("Team log   Del: remove a marker", CYAN, 1, false); break;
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
        put(line1, std::string(u->name) + "  " + c->stName(u->st), ink(teamColor(u->st)));
        std::string r = u->hasPos ? teamWhere(app, u->lat, u->lon) : "no position";
        if (u->help && u->going)
            r += "  you're going";
        else if (u->help)
            r += "  Enter: go";
        else
            r += c->oldPos(*u) ? "  " + teamAge(u->posMs) + " ago" : "  " + teamAge(u->seenMs);
        put(line1R, r, u->help ? TEXT : MUTED);
    } else {
        put(line1, std::string("You  ") + c->stName(c->myStatus()), ink(teamColor(c->myStatus())));
        double la, lo;
        put(line1R, app.teamPos(la, lo) ? "Tab: next teammate" : "No GPS fix", MUTED);
    }
    lv_label_set_text(line2, hintText(c->post() ? "#22D3EE S#tatus #22D3EE R#eport #22D3EE M#ark #22D3EE L#ist #FBBF24 O#ps #F87171 H#elp"
                                       : "#22D3EE S#tatus  #22D3EE R#eport  #22D3EE M#ark  #22D3EE P#osition  #22D3EE L#ist  #F87171 H#elp").c_str());
}

void TeamPage::menu(const char *t, lv_color_t c, int cols, bool numbers)
{
    list(panel, W, H, t, c, items, at, cols, numbers, mode == LIST ? "No teammates heard yet. They show as they arrive." : "Nothing here yet.");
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
    const std::string armedWas = armed; // Delete is also "back", and a marker goes for the whole team: it takes two presses
    armed.clear();
    const bool jump = k < 0x80 && k && strchr("sSrRmMlLkKgGoO", (int)k);
    if (mode != MAP && !jump) {
        const int cols = mode == STATUS || mode == REPORT || mode == MARK ? 2 : 1, n = (int)items.size();
        if (const hx::Chasqui::Mark *m = k == K_BKSP || ((k == 'x' || k == 'X') && mode == LOG) ? listed() : nullptr) {
            const std::string id = std::string(m->owner) + "/" + m->id;
            if (id != armedWas) {
                armed = id;
                const std::string what = m->label[0] ? m->label : teamMarkWord(m->kind);
                say(true, (m->mine ? "Delete again: remove " + what + " for the whole team" : "Delete again: hide " + what + " on this Zero").c_str(), "");
            } else
                unmark(*m);
            draw();
        } else if (k == K_BACK || k == K_BKSP) {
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
        } else if (k == K_ENTER && mode == MARKS && at < n && items[(size_t)at].id == kAllMarks) {
            if (armedWas != "all")
                armed = "all", say(true, "Enter again: clear them all. Yours go for the whole team, the others only here", "");
            else {
                const int mine = c->clearMarks();
                say(true, mine ? ("Cleared. Yours are coming off the team's maps: " + std::to_string(mine)).c_str() : "All markers hidden on this Zero", "");
            }
            draw();
        } else if (k == K_ENTER) {
            if (at < n)
                pick(items[(size_t)at].id);
        } else if (k >= '1' && k <= '9' && (int)(k - '1') < n && (mode == STATUS || mode == REPORT || mode == MARK || mode == WHO || mode == POST)) {
            at = (int)(k - '1');
            pick(items[(size_t)at].id);
        } else if ((k == 'x' || k == 'X') && mode == MARKS && at < n) {
            char err[96] = "";
            if (items[(size_t)at].id >= c->markCount())
                return draw(), true; // gone since it was listed
            unmark(c->markAt(items[(size_t)at].id));
            draw();
        }
        return true;
    }
    const int step = std::max(12, (H - kTop - kFoot) / 5);
    char err[96];
    switch (k) {
    case K_UP: map.pan(0, -step); break;
    case K_DOWN: map.pan(0, step); break;
    case K_LEFT: map.pan(-step, 0); break;
    case K_RIGHT: map.pan(step, 0); break;
    case 'i': // + and - need the Zero's sym key: I and U don't
    case 'I':
    case '+':
    case '=': map.zoom(1); break;
    case 'u':
    case 'U':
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
    case 'A':
        if (!map.fit())
            say(false, "", "Nobody and no markers on the map yet, so there's nothing to centre on");
        break;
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

// the marker the highlighted line is about, in the markers list or the log: none if it's gone or the line isn't one
const hx::Chasqui::Mark *TeamPage::listed()
{
    hx::Chasqui *c = app.team();
    if ((mode != MARKS && mode != LOG) || at < 0 || at >= (int)items.size())
        return nullptr;
    const int id = items[(size_t)at].id;
    if (mode == MARKS)
        return id < c->markCount() ? &c->markAt(id) : nullptr;
    return id < c->logCount() ? c->markFor(c->logAt(id).owner, c->logAt(id).id) : nullptr;
}

void TeamPage::unmark(const hx::Chasqui::Mark m) // a copy: the list it came from changes
{
    hx::Chasqui *c = app.team();
    char err[96] = "";
    if (m.mine)
        say(c->unmark(m.id, err, sizeof(err)), "Marker removed for the whole team", err);
    else
        say(c->hideMark(m.owner, m.id), "Hidden on this Zero. Only its owner can remove it for everyone", "That marker is gone");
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
        if (id == kAllMarks)
            return go(MARKS);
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
            return go(id == 6 ? MARKS : LOG);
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
    hx::Chasqui *c = app.team();
    if (!c || !c->on()) {
        helpUntil = 0;
        return close();
    }
    // held means sent: a gap between messages only delays it, by a second or so, whether or not this page stays open
    if (helpUntil && (int32_t)(ms - helpNext) >= 0) {
        char err[96] = "";
        helpNext = ms + 500;
        const bool late = (int32_t)(ms - helpUntil) >= 0; // too old to send: a call for help is about now
        if (!late && (c->help("", err, sizeof(err)) || c->calling())) { // too busy: the engine keeps trying until it goes
            helpUntil = 0;
            say(true, c->callSent() ? LV_SYMBOL_WARNING " NEED HELP sent. Set OK when you're safe." : LV_SYMBOL_WARNING " NEED HELP goes as soon as the radio can", err);
            draw();
        } else if (late) {
            helpUntil = 0;
            say(false, "", "NEED HELP could not be sent. Hold H to try again.");
        } else
            say(true, std::string(LV_SYMBOL_WARNING " NEED HELP goes in a moment. ") + err, err);
    }
    if (!root)
        return;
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
