// Hoptics Zero: the TV's Team page: a Chasqui team on a big map. Drag it, zoom with the wheel, click a teammate; the
// list and the ops log beside it, and every action under it. The engine is the one the Zero's own page uses
// (hoptics/ui/hx_chasqui.h), so what is sent, when, and how often is the same whichever screen asked. NEED HELP
// always asks first here. MIT licence, see LICENSE.
#include "zero_dash.h"
#include "zero_theme.h"
#include "zero_model.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace hz
{
namespace
{
const lv_color_t &CARD = pal.panel, &LINE = pal.line, &TEXT = pal.text, &MUTED = pal.muted, &CYAN = pal.cyan,
                 &GREEN = pal.green, &AMBER = pal.amber, &RED = pal.red, &VIOLET = pal.violet;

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
lv_obj_t *mk(lv_obj_t *p, const lv_font_t *f, lv_color_t c, int x, int y, int w)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_size(l, w, lv_font_get_line_height(f));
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
} // namespace

void Dashboard::buildTeam()
{
    lv_obj_t *pg = pageObj[P_TEAM];
    const int P = P_TEAM;
    tVer = tAt = 0;
    tMapKeys = false, tPickWhat = TP_NONE, tBackTo = nullptr;
    if (!pg)
        return;
    tEmpty = mk(pg, fBody, MUTED, 0, 0, px(600));
    lv_obj_set_height(tEmpty, LV_SIZE_CONTENT);
    lv_label_set_long_mode(tEmpty, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(tEmpty, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(tEmpty, "Not on a Chasqui team yet.\n\nOn the Zero: More > Messages > CHASQUI TEAM. Create a team there "
                              "(the Zero becomes its command post), or join one with its name and code.");
    lv_obj_center(tEmpty);
    tBody = plain(pg, 0, 0, W, H);
    lv_obj_remove_flag(tBody, LV_OBJ_FLAG_CLICKABLE);

    // the map, in a frame of its own
    const int mw = px(648), mh = px(436), b = std::max(1, px(1));
    lv_obj_t *mf = plain(tBody, px(12), px(50), mw, mh);
    lv_obj_set_style_border_width(mf, b, 0);
    lv_obj_set_style_border_color(mf, lv_color_mix(CYAN, LINE, 110), 0);
    if (!tMap && trails)
        tMap.reset(new TeamMap(model, hoptics::TileMap::second(), *trails));
    frameRing(mf);
    if (tMap) {
        TeamMap::Look k;
        k.name = fBody, k.small = fSmall, k.r = px(6), k.big = true;
        lv_obj_t *m = tMap->create(mf, app, mw - 2 * b, mh - 2 * b, k);
        act(m, P, [this] {
            if (!lv_indev_active()) { // OK from the keys: the arrows move the map now
                double la, lo;
                if (tPickWhat == TP_PLACE && tMapKeys && tMap->middle(la, lo))
                    return teamPlace(la, lo);
                tMapKeys = true;
                tMap->cross(true);
                return teamDid(true, "Arrows move the map, PgUp and PgDn zoom, TAB the next teammate, ESC lets go", nullptr);
            }
            if (tMoved <= px(5))
                teamMapClick();
        });
        lv_obj_add_event_cb(
            m,
            [](lv_event_t *e) {
                Dashboard *d = (Dashboard *)lv_event_get_user_data(e);
                const lv_event_code_t code = lv_event_get_code(e);
                if (code == LV_EVENT_PRESSED)
                    d->tMoved = 0;
                if (code != LV_EVENT_PRESSING)
                    return;
                lv_indev_t *in = lv_indev_active();
                lv_point_t v = {0, 0};
                if (in)
                    lv_indev_get_vect(in, &v);
                d->tMoved = std::min(100000, d->tMoved + std::abs((int)v.x) + std::abs((int)v.y));
                if (d->tMoved > d->px(5))
                    d->tMap->pan(-v.x, -v.y);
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
    zbtn(LV_SYMBOL_PLUS, [this] { if (tMap) tMap->zoom(1); });
    zbtn(LV_SYMBOL_MINUS, [this] { if (tMap) tMap->zoom(-1); });
    zbtn("Fit", [this] { if (tMap) {
            teamSelect("", false);
            if (!tMap->fit())
                teamDid(false, "", "Nobody and no markers on the map yet, so there's nothing to fit");
        } });

    auto panel = [&](int x, int y, int w, int h, lv_color_t c) {
        lv_obj_t *o = plain(mf, px(x), px(y), px(w), px(h));
        lv_obj_set_style_bg_color(o, CARD, 0);
        lv_obj_set_style_bg_opa(o, 235, 0);
        lv_obj_set_style_radius(o, px(9), 0);
        lv_obj_set_style_border_width(o, b, 0);
        lv_obj_set_style_border_color(o, c, 0);
        lv_obj_set_style_pad_all(o, px(8), 0);
        return o;
    };
    auto buttons = [&](lv_obj_t *o, bool right) {
        lv_obj_t *r = plain(o, 0, 0, LV_PCT(100), px(26));
        lv_obj_align(r, right ? LV_ALIGN_RIGHT_MID : LV_ALIGN_BOTTOM_LEFT, 0, 0);
        if (right)
            lv_obj_set_width(r, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(r, right ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(r, px(6), 0);
        lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
        return r;
    };
    // a call for help, over the top of the map: the banner stays until someone deals with it
    tAlarm = panel(8, 8, 586, 48, RED);
    lv_obj_set_style_bg_color(tAlarm, Fixed{0x7F1D1D}, 0);
    tAlarmT = mk(tAlarm, fBody, Fixed{0xFFFFFF}, 0, -px(3), px(330));
    tAlarmS = mk(tAlarm, fSmall, Fixed{0xFFFFFF}, 0, px(16), px(330));
    lv_obj_t *ab = buttons(tAlarm, true);
    auto err = [] { static char e[96]; e[0] = 0; return e; }; // one page, one main loop
    tAlarmB[0] = button(ab, "Show", TEXT, P, [this] { teamSelect(tAlarmFor, true); });
    tAlarmB[1] = button(ab, "On my way", CYAN, P, [this, err] {
        char *e = err();
        teamDid(app->team()->onMyWay(tAlarmFor.c_str(), e, 96), tAlarmFor + " sees that you're on the way", e);
    });
    tAlarmB[2] = button(ab, "Answer", GREEN, P, [this, err] {
        char *e = err();
        if (tAlarmFor.empty()) // the banner is a roll call
            return teamDid(app->team()->answerRoll(e, 96), "Answered the roll call", e);
        teamDid(app->team()->answerHelp(tAlarmFor.c_str(), e, 96), tAlarmFor + " sees that you have the call", e);
    });
    tAlarmB[3] = button(ab, LV_SYMBOL_CLOSE, TEXT, P, [this] {
        tAlarmGone = app->team()->helpCount();
        renderTeam(true);
    });
    // the teammate chosen, bottom left
    tCard = panel(8, 350, 300, 78, LINE);
    tCardT = mk(tCard, fBody, TEXT, 0, -px(3), px(284));
    tCardS = mk(tCard, fSmall, MUTED, 0, px(16), px(284));
    lv_obj_t *cb = buttons(tCard, false);
    tCardB[0] = button(cb, "On my way", CYAN, P, [this, err] {
        char *e = err();
        const std::string n = tMap->selected();
        teamDid(app->team()->onMyWay(n.c_str(), e, 96), n + " sees that you're on the way", e);
    });
    tCardB[1] = button(cb, "Answer", GREEN, P, [this, err] {
        char *e = err();
        const std::string n = tMap->selected();
        teamDid(app->team()->answerHelp(n.c_str(), e, 96), n + " sees that you have the call", e);
    });
    tCardB[2] = button(cb, "Role", VIOLET, P, [this] {
        for (int i = 0; i < app->team()->runnerCount(); i++)
            if (tMap->selected() == app->team()->runner(i).name) {
                app->team()->setRole(tMap->selected().c_str(), (uint8_t)((app->team()->runner(i).role + 1) % hx::Chasqui::RL_N));
                break;
            }
        renderTeam(true);
    });
    tCardB[4] = button(cb, "", RED, P, [this] { teamAskDelete(); });
    tCardB[3] = button(cb, LV_SYMBOL_CLOSE, MUTED, P, [this] { teamSelect("", false); });
    // what a button under the map asks: a status, a report, a marker, or NEED HELP?
    tPick = panel(8, 330, 630, 98, CYAN);
    tPickT = mk(tPick, fBody, TEXT, 0, -px(3), px(610));
    lv_obj_t *pr = plain(tPick, 0, px(20), LV_PCT(100), px(64));
    lv_obj_set_flex_flow(pr, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(pr, px(6), 0);
    lv_obj_set_style_pad_row(pr, px(5), 0);
    lv_obj_remove_flag(pr, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < 9; i++) {
        tPickB[i] = button(pr, i == 8 ? "Cancel" : "", i == 8 ? MUTED : TEXT, P, [this, i] { teamPicked(i); });
        lv_obj_set_size(tPickB[i], px(117), px(27)); // five in a row: all nine fit the panel
        lv_obj_center(lv_obj_get_child(tPickB[i], 0));
    }

    // the actions
    lv_obj_t *bar = plain(tBody, px(12), px(492), px(648), px(38));
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar, px(6), 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    auto abtn = [&](const char *t, lv_color_t c, std::function<void()> f) {
        lv_obj_t *o = button(bar, t, c, P, std::move(f));
        lv_obj_set_height(o, px(32));
        lv_obj_set_flex_grow(o, 1);
        lv_obj_set_style_pad_hor(o, px(2), 0);
        lv_obj_center(lv_obj_get_child(o, 0));
        return o;
    };
    abtn("Status", TEXT, [this] { teamOpenPick(TP_STATUS); });
    abtn("Report", TEXT, [this] { teamOpenPick(TP_REPORT); });
    abtn("Marker", TEXT, [this] { teamOpenPick(TP_MARK); });
    abtn("Position", TEXT, [this, err] {
        char *e = err();
        teamDid(app->team()->sharePos(e, 96), "Position sent to the team", e);
    });
    tRoll = abtn("Roll call", AMBER, [this, err] {
        char *e = err();
        teamDid(app->team()->rollCall(e, 96), "Roll call sent", e);
    });
    tAgain = abtn("Ask again", AMBER, [this, err] {
        char *e = err();
        teamDid(app->team()->askAgain(e, 96), "Asked again: only those who haven't answered", e);
    });
    tHelp = abtn("NEED HELP", RED, [this] { teamOpenPick(TP_HELP); });
    lv_obj_set_style_border_color(tHelp, RED, 0);

    // the team
    lv_obj_t *tc = card(tBody, 672, 50, 276, 270, "", GREEN);
    tTitle = lv_obj_get_child(tc, 1);
    const int rh = px(33);
    for (int i = 0; i < kTeamRows; i++) {
        TeamRow &r = tRows[(size_t)i];
        r.row = plain(tc, -px(4), px(18) + i * rh, px(268), rh - px(2));
        lv_obj_set_style_radius(r.row, px(6), 0);
        lv_obj_set_style_border_width(r.row, b, LV_STATE_CHECKED);
        lv_obj_set_style_border_color(r.row, CYAN, LV_STATE_CHECKED);
        r.dot = plain(r.row, px(4), px(5), px(9), px(9));
        lv_obj_set_style_bg_opa(r.dot, LV_OPA_COVER, 0);
        lv_obj_remove_flag(r.dot, LV_OBJ_FLAG_CLICKABLE);
        r.name = mk(r.row, fBody, TEXT, px(18), 0, px(160));
        r.st = mk(r.row, fSmall, TEXT, px(180), px(2), px(84));
        lv_obj_set_style_text_align(r.st, LV_TEXT_ALIGN_RIGHT, 0);
        r.sub = mk(r.row, fSmall, MUTED, px(18), px(16), px(246));
        act(r.row, P, [this, i] {
            if ((size_t)i < tNames.size())
                teamSelect(tNames[(size_t)i], true);
        });
    }
    tMore = mk(tc, fSmall, MUTED, px(120), px(1), px(140));
    lv_obj_set_style_text_align(tMore, LV_TEXT_ALIGN_RIGHT, 0);
    // the ops log
    lv_obj_t *lc = card(tBody, 672, 328, 276, 202, "TEAM LOG", VIOLET);
    for (int i = 0; i < kTeamLog; i++) {
        lv_obj_t *r = tLogRow[(size_t)i] = plain(lc, -px(4), px(18 + i * 20), px(268), px(19));
        lv_obj_set_style_radius(r, px(4), 0);
        tLogAt[(size_t)i] = mk(r, fSmall, MUTED, px(4), px(1), px(42));
        tLog[(size_t)i] = mk(r, fSmall, TEXT, px(48), px(1), px(216));
        act(r, P, [this, i] { teamLogPick(i); });
    }
    tLogMore = mk(lc, fSmall, MUTED, px(120), px(1), px(140));
    lv_obj_set_style_text_align(tLogMore, LV_TEXT_ALIGN_RIGHT, 0);
    // what an action came to, over the actions for a few seconds
    tNote = mk(tBody, fBody, TEXT, px(12), px(466), px(648));
    lv_obj_set_style_text_align(tNote, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_bg_color(tNote, pal.note, 0);
    lv_obj_set_style_bg_opa(tNote, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_ver(tNote, px(3), 0);
    lv_obj_set_height(tNote, lv_font_get_line_height(fBody) + 2 * px(3));
    see(tNote, false), see(tAlarm, false), see(tCard, false), see(tPick, false);
}

void Dashboard::teamDid(bool ok, const std::string &okText, const char *err)
{
    if (!tNote)
        return;
    set(tNote, ok ? okText : err && err[0] ? err : "Couldn't send");
    colour(tNote, ok ? TEXT : AMBER);
    see(tNote, true);
    lv_obj_move_foreground(tNote);
    tNoteAt = lv_tick_get() | 1;
    renderTeam(true);
    lv_obj_set_y(tNote, px(tPickWhat == TP_NONE && lv_obj_has_flag(tCard, LV_OBJ_FLAG_HIDDEN) ? 466 : 350)); // clear of a menu or a card
}

void Dashboard::teamSelect(const std::string &name, bool centre)
{
    if (!tMap)
        return;
    tMap->select(name);
    hx::Chasqui *c = app ? app->team() : nullptr;
    for (int i = 0; centre && c && i < c->runnerCount(); i++)
        if (name == c->runner(i).name && c->runner(i).hasPos)
            tMap->centre(c->runner(i).lat, c->runner(i).lon);
    renderTeam(true);
}

void Dashboard::teamNext(int dir)
{
    hx::Chasqui *c = app ? app->team() : nullptr;
    const int nr = c ? c->runnerCount() : 0, n = nr + (c ? c->markCount() : 0); // the team, then the markers
    if (!n || !tMap)
        return;
    int i = -1;
    for (int k = 0; k < nr; k++)
        if (tMap->selected() == c->runner(k).name)
            i = k;
    const hx::Chasqui::Mark *was = teamMark();
    for (int k = 0; was && k < c->markCount(); k++)
        if (was == &c->markAt(k))
            i = nr + k;
    i = i < 0 ? 0 : (i + dir + n) % n;
    if (i < nr)
        teamSelect(c->runner(i).name, true);
    else
        teamPickMark(c->markAt(i - nr), true);
}

const hx::Chasqui::Mark *Dashboard::teamMark() const { return tMap ? tMap->mark() : nullptr; }

void Dashboard::teamPickMark(const hx::Chasqui::Mark &k, bool centre)
{
    if (!tMap)
        return;
    tMap->selectMark(k.owner, k.id);
    if (centre)
        tMap->centre(k.lat, k.lon);
    renderTeam(true);
}

void Dashboard::teamAskDelete()
{
    if (!teamMark())
        return teamDid(false, "", "Pick a marker first: on the map, or its line in the team log");
    if (tPickWhat != TP_DEL)
        teamOpenPick(TP_DEL);
}

// a line of the log: the marker it is about, or the teammate who sent it
void Dashboard::teamLogPick(int i)
{
    hx::Chasqui *c = app ? app->team() : nullptr;
    if (!c || !tMap || tLog0 + i >= c->logCount())
        return;
    if (tPickWhat != TP_NONE)
        teamOpenPick(TP_NONE);
    const hx::Chasqui::Log &l = c->logAt(tLog0 + i);
    if (l.id[0]) {
        if (const auto *k = c->markFor(l.owner, l.id))
            return teamPickMark(*k, true);
        return teamDid(false, "", "That marker is gone from the map");
    }
    for (int k = 0; k < c->runnerCount(); k++)
        if (!strncmp(l.who, c->runner(k).name, sizeof(l.who) - 1)) // (the log keeps the start of a long name)
            return teamSelect(c->runner(k).name, true);
}

void Dashboard::teamMapClick()
{
    lv_area_t a;
    lv_obj_get_coords(tMap->obj(), &a);
    const int x = ptX - a.x1, y = ptY - a.y1;
    double la, lo;
    if (tPickWhat == TP_PLACE) {
        if (tMap->at(x, y, la, lo))
            teamPlace(la, lo);
        return;
    }
    if (tPickWhat != TP_NONE) // a click away from a menu closes it, and does nothing else
        return teamOpenPick(TP_NONE);
    const TeamMap::Hit h = tMap->hit(x, y);
    if (h.mark)
        teamPickMark(*h.mark, false);
    else
        teamSelect(h.runner, false);
}

void Dashboard::teamPlace(double la, double lo)
{
    char e[96] = "";
    const bool ok = app->team()->mark(tKind, la, lo, tLabel.c_str(), e, sizeof(e));
    if (ok)
        teamOpenPick(TP_NONE);
    teamDid(ok, std::string(teamMarkWord(tKind)) + " marker sent to the team. Click it to remove it", e);
}

void Dashboard::teamPickTitle()
{
    static const char *const T[] = {"", "Your status", "Quick report, with your position", "What kind of marker?", "", "Send NEED HELP to the whole team?", ""};
    std::string title = T[tPickWhat];
    if (tPickWhat == TP_PLACE) {
        title = teamMarkWord(tKind);
        if (keys)
            title += tLabel.empty() ? ": type a name if you like. " : ": " + tLabel + "_   ";
        else
            title += ": ";
        title += keys ? "OK puts it at the cross" : "click the map where it goes";
    }
    if (tPickWhat == TP_HELP) {
        double la, lo;
        title += app->teamPos(la, lo) ? "  With your position." : "  Without a position: no GPS fix.";
    }
    if (const auto *k = tPickWhat == TP_DEL ? teamMark() : nullptr) {
        title = std::string(k->label[0] ? k->label : teamMarkWord(k->kind));
        title = k->mine ? "Remove \"" + title + "\" from everyone's map?" : "Hide \"" + title + "\" here? Only " + k->owner + " can remove it for everyone.";
    }
    set(tPickT, title);
}

void Dashboard::teamOpenPick(int what)
{
    hx::Chasqui *c = app ? app->team() : nullptr;
    if (!c)
        return;
    const int was = tPickWhat;
    tPickWhat = what == tPickWhat ? (int)TP_NONE : what; // the same button again closes it
    if (was == TP_NONE)
        tBackTo = focused;
    if (tPickWhat == TP_PLACE)
        tLabel.clear();
    if (tMap)
        tMap->cross(tMapKeys || tPickWhat == TP_PLACE);
    teamPickTitle();
    const bool low = tPickWhat == TP_PLACE || tPickWhat == TP_DEL || tPickWhat == TP_HELP; // one row: more of the map shows
    lv_obj_set_y(tPick, px(low ? 361 : 330));
    lv_obj_set_height(tPick, px(low ? 67 : 98));
    for (int i = 0; i < 8; i++) {
        const char *t = "";
        if (tPickWhat == TP_STATUS && i < CHQ_LABELS && c->stOffered(CHQ_LABEL_ST[i]))
            t = c->stName(CHQ_LABEL_ST[i]);
        else if (tPickWhat == TP_REPORT && i < c->quickCount())
            t = c->quickAt(i).text;
        else if (tPickWhat == TP_MARK && i < MK_N)
            t = teamMarkWord(i);
        else if (tPickWhat == TP_HELP && i == 0)
            t = "Send NEED HELP";
        else if (tPickWhat == TP_DEL && i == 0)
            t = teamMark() && teamMark()->mine ? "Remove" : "Hide here";
        set(lv_obj_get_child(tPickB[i], 0), t);
        lv_obj_set_style_text_color(tPickB[i], tPickWhat == TP_HELP || tPickWhat == TP_DEL ? RED : tPickWhat == TP_STATUS && i < CHQ_LABELS ? ink(teamColor(CHQ_LABEL_ST[i])) : TEXT, 0);
        see(tPickB[i], t[0] != 0);
    }
    const bool inMenu = std::find(tPickB, tPickB + 9, focused) != tPickB + 9;
    see(tPick, tPickWhat != TP_NONE);
    lv_obj_move_foreground(tPick);
    renderTeam(true);
    if (keys && tPickWhat == TP_PLACE && tMap) { // no mouse: the map takes the arrows, OK puts it at the cross
        tMapKeys = true;
        focus(tMap->obj());
    } else if (keys && tPickWhat != TP_NONE) { // NEED HELP starts on Cancel, so a stray OK sends nothing
        focus(tPickB[tPickWhat == TP_HELP ? 8 : 0]);
        for (int i = 0; i < 8 && tPickWhat == TP_STATUS; i++)
            if (!lv_obj_has_flag(tPickB[i], LV_OBJ_FLAG_HIDDEN)) {
                focus(tPickB[i]);
                break;
            }
    } else if (keys && tPickWhat == TP_NONE && inMenu) { // closed: back to where it was
        focus(tBackTo && lv_obj_is_visible(tBackTo) ? tBackTo : tMap ? tMap->obj() : nullptr);
    }
}

void Dashboard::teamPicked(int i)
{
    hx::Chasqui *c = app ? app->team() : nullptr;
    const int what = tPickWhat;
    if (!c || what == TP_NONE)
        return;
    if (i == 8)
        return teamOpenPick(TP_NONE);
    char e[96] = "";
    bool ok = false;
    std::string t;
    if (what == TP_STATUS && i < CHQ_LABELS)
        ok = c->setStatus(CHQ_LABEL_ST[i], e, sizeof(e)), t = std::string("Status ") + c->stName(CHQ_LABEL_ST[i]) + " sent";
    else if (what == TP_REPORT)
        ok = c->quick(i, e, sizeof(e)), t = std::string("Sent: ") + c->quickAt(i).text;
    else if (what == TP_MARK) {
        tKind = i;
        return teamOpenPick(TP_PLACE);
    } else if (what == TP_DEL) {
        const hx::Chasqui::Mark *k = teamMark();
        if (!k) {
            teamOpenPick(TP_NONE);
            return teamDid(false, "", "That marker is gone already");
        }
        t = std::string(k->label[0] ? k->label : teamMarkWord(k->kind)) + (k->mine ? " removed from everyone's map" : " hidden here");
        const hx::Chasqui::Mark m = *k;
        ok = m.mine ? c->unmark(m.id, e, sizeof(e)) : c->hideMark(m.owner, m.id);
    } else if (what == TP_HELP)
        ok = c->help("", e, sizeof(e)), t = "NEED HELP sent. Set OK when you're safe.";
    if (ok)
        teamOpenPick(TP_NONE);
    teamDid(ok, t, e);
}

bool Dashboard::teamKey(Key k)
{
    if (k == K_DEL) { // a marker away: the one its log line is highlighted for, else the one chosen
        hx::Chasqui *c = app ? app->team() : nullptr;
        if (!c || !c->on() || !tMap || (tPickWhat != TP_NONE && tPickWhat != TP_DEL))
            return true;
        for (int i = 0; tPickWhat == TP_NONE && i < kTeamLog && tLog0 + i < c->logCount(); i++)
            if (focused == tLogRow[(size_t)i])
                if (const auto *m = c->markFor(c->logAt(tLog0 + i).owner, c->logAt(tLog0 + i).id))
                    teamPickMark(*m, true);
        teamAskDelete();
        return true;
    }
    if (!tMap || !tMapKeys || focused != tMap->obj()) {
        if (tMapKeys) // the highlight went elsewhere: so do the keys
            tMapKeys = false, tMap->cross(tPickWhat == TP_PLACE);
        if (k == K_BACK && tPickWhat != TP_NONE) {
            teamOpenPick(TP_NONE);
            return true;
        }
        if (k == K_BACK && tMap && (teamMark() || !tMap->selected().empty())) { // then what was chosen
            teamSelect("", false);
            return true;
        }
        return false;
    }
    const int s = px(40);
    switch (k) {
    case K_LEFT: tMap->pan(-s, 0); return true;
    case K_RIGHT: tMap->pan(s, 0); return true;
    case K_UP: tMap->pan(0, -s); return true;
    case K_DOWN: tMap->pan(0, s); return true;
    case K_PGUP: tMap->zoom(1); return true;
    case K_PGDN: tMap->zoom(-1); return true;
    case K_TAB: teamNext(1); return true;
    case K_BACK:
        tMapKeys = false;
        tMap->cross(false);
        if (tPickWhat == TP_PLACE)
            teamOpenPick(TP_NONE);
        return true;
    default: return false;
    }
}

void Dashboard::teamTick(uint32_t ms)
{
    if (tNoteAt && (int32_t)(lv_tick_get() - tNoteAt) > 4000) {
        tNoteAt = 0;
        see(tNote, false);
    }
    if (page != P_TEAM || !tMap)
        return;
    tMap->tick(ms);
    hx::Chasqui *c = app ? app->team() : nullptr;
    const uint32_t since = lv_tick_get() - tAt;
    if (c && since >= 1000 && (c->version() != tVer || since >= 10000)) { // a burst of answers draws once
        tMap->redraw();
        renderTeam(true);
    }
}

void Dashboard::renderTeam(bool force)
{
    if (!force || !tBody)
        return;
    hx::Chasqui *c = app ? app->team() : nullptr;
    const bool on = c && c->on();
    see(tEmpty, !on), see(tBody, on);
    if (!on)
        return;
    tVer = c->version(), tAt = lv_tick_get();
    if (tMap && !tMap->fitted())
        tMap->fit();
    char b[128];
    const bool post = c->post();
    if (c->channel() < 0)
        snprintf(b, sizeof(b), "%s: CHANNEL MISSING", c->team());
    else if (post && c->rollSeq())
        snprintf(b, sizeof(b), "%s   ROLL #%u: %d OF %d", c->team(), c->rollSeq(), c->rollTotal() - c->rollMissing(), c->rollTotal());
    else
        snprintf(b, sizeof(b), "%s   YOU: %s%s", c->team(), c->myStatus() == ST_HELP ? "NEED HELP" : c->stName(c->myStatus()), post ? "   COMMAND POST" : "");
    set(tTitle, b);
    // the team, a row each
    const int n = c->runnerCount();
    tFirst = std::max(0, std::min(tFirst, n - kTeamRows));
    tNames.clear();
    for (int i = 0; i < kTeamRows; i++) {
        TeamRow &r = tRows[(size_t)i];
        see(r.row, tFirst + i < n);
        if (tFirst + i >= n)
            continue;
        const auto &u = c->runner(tFirst + i);
        tNames.push_back(u.name);
        const std::string role = hx::Chasqui::roleName(u.role);
        set(r.name, role.empty() ? std::string(u.name) : std::string(u.name) + "  " + role);
        set(r.st, std::string(c->stName(u.st)) + (post && c->rollSeq() && !u.post ? c->answered(u) ? " " LV_SYMBOL_OK : " ..." : ""));
        colour(r.st, ink(teamColor(u.st)));
        lv_obj_set_style_bg_color(r.dot, teamColor(u.st), 0);
        lv_obj_set_style_radius(r.dot, u.post ? 2 : LV_RADIUS_CIRCLE, 0);
        std::string s = u.note[0] ? std::string(u.note) : u.post ? "command post" : teamHops(u);
        const std::string wh = u.hasPos ? teamWhere(*app, u.lat, u.lon) : "no position";
        set(r.sub, s + (s.empty() || wh.empty() ? "" : "  ") + wh + "  " + teamAge(u.seenMs) + (c->oldPos(u) ? "  (place: " + teamAge(u.posMs) + ")" : ""));
        lv_obj_set_style_bg_color(r.row, pal.helpRow, 0);
        lv_obj_set_style_bg_opa(r.row, u.help ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        const bool sel = tMap && tMap->selected() == u.name;
        if (lv_obj_has_state(r.row, LV_STATE_CHECKED) != sel)
            lv_obj_set_state(r.row, LV_STATE_CHECKED, sel);
    }
    snprintf(b, sizeof(b), n > kTeamRows ? "%d-%d of %d" : "", tFirst + 1, tFirst + kTeamRows, n);
    set(tMore, b);
    // the log: a line whose marker is still on the map is violet, like the marker
    const int nl = c->logCount();
    tLog0 = std::max(0, std::min(tLog0, nl - kTeamLog));
    for (int i = 0; i < kTeamLog; i++) {
        const bool have = tLog0 + i < nl;
        if (have) {
            const auto &l = c->logAt(tLog0 + i);
            set(tLogAt[(size_t)i], teamAge(l.ms));
            const hx::Chasqui::Mark *k = c->markFor(l.owner, l.id); // still there: by its name, not where it is
            set(tLog[(size_t)i], std::string(l.who) + ": " + (k ? teamMarkWord(k->kind) + std::string(k->label[0] ? ", " : "") + k->label : std::string(l.text)));
            colour(tLog[(size_t)i], l.kind == hx::Chasqui::LG_HELP ? RED : k ? VIOLET : TEXT);
        }
        see(tLogRow[(size_t)i], have);
    }
    snprintf(b, sizeof(b), nl > kTeamLog ? "%d-%d of %d" : "", tLog0 + 1, tLog0 + kTeamLog, nl);
    set(tLogMore, b);
    // the banner: someone needs help; else your own call, and who answered; else a roll call to answer
    const hx::Chasqui::Runner *h = nullptr;
    for (int i = 0; i < n && !h; i++) // the first who nobody here has dealt with
        if (c->runner(i).help && !c->runner(i).going && !c->runner(i).acked)
            h = &c->runner(i);
    if (h && tAlarmGone == c->helpCount())
        h = nullptr;
    const bool mine = !h && c->myStatus() == ST_HELP, roll = !h && !mine && c->roll().open && !post;
    see(tAlarm, h || mine || roll);
    tAlarmFor = h ? h->name : "";
    if (h) {
        const std::string wh = h->hasPos ? teamWhere(*app, h->lat, h->lon) : "no position";
        set(tAlarmT, std::string(LV_SYMBOL_WARNING "  ") + h->name + " NEEDS HELP");
        set(tAlarmS, std::string(h->note) + (h->note[0] && !wh.empty() ? ", " : "") + wh + (h->by[0] ? "   " + std::string(h->by) + " is on the way" : ""));
    } else if (mine) {
        set(tAlarmT, LV_SYMBOL_WARNING "  Your call for help is out");
        std::string t;
        for (int i = 0; i < c->helpAnswers(); i++)
            t += (i ? ". " : "") + std::string(c->helpAnswer(i));
        set(tAlarmS, t.empty() ? "No answer yet. Status OK when you're safe" : t);
    } else if (roll) {
        snprintf(b, sizeof(b), LV_SYMBOL_BELL "  Roll call #%u from %s", c->roll().seq, c->roll().from);
        set(tAlarmT, b);
        set(tAlarmS, std::string("You answer: ") + c->stName(c->myStatus()));
    }
    see(tAlarmB[0], h && h->hasPos), see(tAlarmB[1], h != nullptr), see(tAlarmB[2], (h && post) || roll), see(tAlarmB[3], h != nullptr);
    lv_obj_set_style_bg_color(tAlarm, roll ? Fixed{0x5B4107} : Fixed{0x7F1D1D}, 0);
    lv_obj_set_style_border_color(tAlarm, roll ? AMBER : RED, 0);
    // the teammate chosen
    const hx::Chasqui::Runner *u = nullptr;
    for (int i = 0; tMap && i < n; i++)
        if (tMap->selected() == c->runner(i).name)
            u = &c->runner(i);
    const hx::Chasqui::Mark *mark = teamMark();
    if (tPickWhat == TP_DEL && !mark) { // its owner took it away meanwhile
        tPickWhat = TP_NONE;
        see(tPick, false);
    }
    see(tCard, (u || mark) && tPickWhat == TP_NONE);
    see(tCardB[4], mark != nullptr);
    if (mark) {
        const std::string wh = teamWhere(*app, mark->lat, mark->lon), age = teamAge(mark->ms);
        set(tCardT, std::string(teamMarkWord(mark->kind)) + (mark->label[0] ? ": " + std::string(mark->label) : ""));
        colour(tCardT, VIOLET);
        set(tCardS, (mark->mine ? std::string("Yours") : "From " + std::string(mark->owner)) + (wh.empty() ? "" : "   " + wh) + (mark->old ? "   placed before the restart" : age == "now" ? "   placed now" : "   placed " + age + " ago"));
        set(lv_obj_get_child(tCardB[4], 0), mark->mine ? LV_SYMBOL_TRASH "  Remove  (Del)" : LV_SYMBOL_TRASH "  Hide here  (Del)");
        for (int i = 0; i < 3; i++)
            see(tCardB[i], false);
    } else if (u) {
        set(tCardT, std::string(u->name) + "   " + c->stName(u->st));
        colour(tCardT, ink(teamColor(u->st)));
        const std::string wh = u->hasPos ? teamWhere(*app, u->lat, u->lon) : "no position", age = teamAge(u->seenMs);
        set(tCardS, (u->going ? "You're on the way   " : u->acked ? "Answered   " : "") + wh + (wh.empty() ? "" : "   ") + (age == "now" ? "heard now" : "heard " + age + " ago") + (c->oldPos(*u) ? "   place " + teamAge(u->posMs) + " old" : ""));
        see(tCardB[0], u->help && !u->going), see(tCardB[1], u->help && post && !u->acked), see(tCardB[2], post);
        set(lv_obj_get_child(tCardB[2], 0), std::string("Role: ") + (u->role ? hx::Chasqui::roleName(u->role) : "none"));
    }
    see(tRoll, post), see(tAgain, post && c->rollSeq() && c->rollMissing());
    if (keys && focused && !lv_obj_is_visible(focused)) // what was highlighted is gone (its button answered): never keys on nothing
        focus(tMap ? tMap->obj() : nullptr);
}

std::string Dashboard::teamTextForTest() const
{
    std::string t;
    auto add = [&](lv_obj_t *l) {
        if (l && lv_obj_is_visible(l))
            t += std::string(lv_label_get_text(l)) + "\n";
    };
    for (lv_obj_t *l : {tEmpty, tTitle, tNote, tAlarmT, tAlarmS, tCardT, tCardS, tPickT})
        add(l);
    for (const TeamRow &r : tRows)
        add(r.name), add(r.st), add(r.sub);
    for (lv_obj_t *l : tLog)
        add(l);
    return t;
}
} // namespace hz
