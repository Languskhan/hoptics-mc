// Hoptics-MC screens: Chasqui, the runner's side of a team picture over the mesh (hx_chasqui.h). Included at the end
// of hx_ui.cpp, so it shares that file's helpers. MIT licence, see LICENSE.
//
// Where it shows: More > Messages > CHASQUI TEAM (join with the name and code from the command post, leave, the
// beacon, the code to pass on); a card on Home while in a team; the team page (status, share, NEED HELP, the roll
// call, teammates, and on the full version markers); one box that asks (send HELP? a roll call, a teammate's HELP,
// leave? drop a marker); and on the full version teammates and markers on the map.

struct App::ChqHost : ChasquiHost {
    App &a;
    explicit ChqHost(App &app) : a(app) {}
    uint32_t ms() override { return lv_tick_get(); }
    const char *myName() override { return a.m.nodeName(); }
    bool myPos(double &la, double &lo) override
    {
        int32_t x, y;
        // a command post needn't move: without a fix it is where the node was set to be, as on the console
        if (!a.m.gpsFix(x, y) && !(a.chq && a.chq->post() && a.m.fixedPosition(x, y)))
            return false;
        la = x / 1e6, lo = y / 1e6;
        return true;
    }
    int findChannel(const char *n, int from) override
    {
        Channel c;
        for (size_t i = 0; i < a.m.channelCount(); i++)
            if (a.m.channelAt(i, c) && c.index >= from && !strncmp(c.name, n, sizeof(c.name) - 1))
                return c.index;
        return -1;
    }
    int addChannel(const char *n, const uint8_t k[16]) override { return a.m.addPrivateChannel(n, k); }
    bool removeChannel(int i) override { return i >= 0 && i < 256 && a.m.removeChannel((uint8_t)i); }
    bool channelPrint(int i, uint8_t out[4]) override { return i >= 0 && i < 256 && a.m.channelPrint((uint8_t)i, out); }
    bool channelCode(int i, char out[34]) override { return i >= 0 && i < 256 && a.m.channelTeamCode((uint8_t)i, out); }
    bool send(int i, const char *wire, const char *shown) override { return a.chqSend(i, wire, shown); }
    bool airtime(uint32_t &ms) override
    {
        Stats s = a.m.stats();
        if (!s.hasRxAir)
            return false;
        ms = s.airtimeRxMs + s.airtimeTxMs;
        return true;
    }
    bool save(const std::string &d) override { return a.m.saveData("chasqui", d); }
    bool load(std::string &d) override { return a.m.loadData("chasqui", d); }
    void random(uint8_t *o, size_t n) override { a.m.randomBytes(o, n); }
    bool postCapable() override { return a.m.chasquiPost(); }
    bool savePost(const std::string &d) override { return a.m.saveData("chasqui_post", d); }
    bool loadPost(std::string &d) override { return a.m.loadData("chasqui_post", d); }
    void dayLog(const char *w, const char *t) override { a.m.teamLog(w, t); }
};

bool App::teamPos(double &la, double &lo) { return chqHost && chqHost->myPos(la, lo); }
void App::teamAskHelp(void) { chqAskBox(CA_HELP); }
std::string App::dist(double km) { return distText(km); }
bool App::asking(void) const
{
    return (chqBox && !lv_obj_has_flag(chqBox, LV_OBJ_FLAG_HIDDEN)) || (askBox && !lv_obj_has_flag(askBox, LV_OBJ_FLAG_HIDDEN));
}

namespace
{
lv_color_t chqColor(int st)
{
    switch (st) {
    case ST_OK:
        return C_GREEN;
    case ST_MOVE:
        return C_CYAN;
    case ST_RALLY:
        return C_AMBER;
    case ST_HELP:
        return C_RED;
    case ST_S1:
    case ST_S2:
    case ST_S3:
        return C_BLUE;
    default:
        return C_MUTED;
    }
}
const char *chqCompass(int deg)
{
    static const char *D[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    return D[((deg + 22) % 360) / 45];
}
// how long ago, from ticks: "now", "4 min", "2 h"
void chqAge(uint32_t then, char *o, size_t n)
{
    const uint32_t s = (lv_tick_get() - then) / 1000; // unsigned: weeks old reads as weeks, not "now"
    if (s < 60)
        snprintf(o, n, "now");
    else if (s < 3600)
        snprintf(o, n, "%u min", (unsigned)(s / 60));
    else
        snprintf(o, n, "%u h", (unsigned)(s / 3600));
}
// "1.2 km NE" from this radio's fix, or "" without one
void chqWhere(Model &m, double la, double lo, char *o, size_t n)
{
    double x, y;
    (void)m;
    o[0] = 0;
    if (!self->teamPos(x, y))
        return;
    double km;
    int deg;
    Chasqui::distBearing(x, y, la, lo, km, deg);
    snprintf(o, n, "%s %s", distText(km).c_str(), chqCompass(deg));
}
// the status buttons, in the order the command post names them (^L): HELP has its own button
const int CHQ_BTN[CHQ_LABELS] = {ST_OK, ST_MOVE, ST_RALLY, ST_OUT, ST_S1, ST_S2, ST_S3};
const char *const CHQ_MK_WORD[MK_N] = {"Rally point", "Hazard", "Water", "Medical", "Checkpoint", "Note"};
} // namespace

void App::chqStart(void)
{
    chqLevel = m.chasquiLevel();
    if (!chqLevel)
        return;
    if (!chq) {
        chqHost = new ChqHost(*this);
        chq = new Chasqui(*chqHost);
        chq->begin();
        chqHelpSeen = chqHelpSounded = chq->helpCount();
    }
}

namespace
{
void chqWipe(void *p, size_t n) // writes the compiler can't drop
{
    volatile uint8_t *v = (volatile uint8_t *)p;
    while (n--)
        *v++ = 0;
}
bool chqFix(Model &) // a position goes with what is sent
{
    double a, b;
    return self->teamPos(a, b);
}
} // namespace

void App::chqSay(bool ok, const char *okText, const char *err) { toast(ok ? okText : (err && err[0] ? err : "Couldn't send")); }

bool App::chqSend(int channel, const char *wire, const char *shown)
{
    if (channel < 0 || channel > 255)
        return false;
    ConvKey k;
    k.channel = (uint8_t)channel;
    if (!sendLine(k, wire, shown))
        return false;
    if (chatOpen && chatKey == k)
        addLine(conv(k).lines.back());
    dirtyChats = true;
    return true;
}

// ------------------------------------------------------------------ More > Messages: the team card
void App::chqMoreCard(lv_obj_t *parent)
{
    if (!chqLevel)
        return;
    lv_obj_t *c = card(parent, "CHASQUI TEAM");
    // not in a team: join
    chqOut = plain(c);
    lv_obj_set_size(chqOut, LV_PCT(100), LV_SIZE_CONTENT);
    column(chqOut, 4);
    lv_obj_t *h = label(chqOut, F10, C_DIM, "A team picture over the mesh, no internet. Type the team's name and code from "
                                            "the command post. Nothing is sent until you tap something.");
    wrap(h);
    lv_obj_t *r = fieldRow(chqOut, "Team name");
    chqName = lv_textarea_create(r);
    lv_textarea_set_one_line(chqName, true);
    lv_textarea_set_max_length(chqName, 23);
    lv_obj_set_width(chqName, LV_PCT(100));
    styleInput(chqName);
    textHooks(chqName);
    stop(chqName);
    r = fieldRow(chqOut, "Team code (26 characters)");
    chqCode = lv_textarea_create(r);
    lv_textarea_set_one_line(chqCode, true);
    lv_textarea_set_max_length(chqCode, 40);
    lv_textarea_set_accepted_chars(chqCode, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz- ");
    lv_textarea_set_placeholder_text(chqCode, "XXXX-XXXX-...");
    lv_obj_set_width(chqCode, LV_PCT(100));
    styleInput(chqCode);
    textHooks(chqCode);
    stop(chqCode);
    lv_obj_t *j = button(chqOut, LV_SYMBOL_OK " Join team", C_CYAN, LV_PCT(100), 30);
    lv_obj_add_event_cb(
        j,
        [](lv_event_t *) {
            snprintf(self->chqDoName, sizeof(self->chqDoName), "%s", lv_textarea_get_text(self->chqName));
            snprintf(self->chqDoCode, sizeof(self->chqDoCode), "%s", lv_textarea_get_text(self->chqCode));
            lv_textarea_set_text(self->chqCode, ""); // the code doesn't stay in a text field
            self->kbHide();
            self->chqDo = CD_JOIN; // chqTick does it: see ChqDo
        },
        LV_EVENT_CLICKED, nullptr);
    if (chq->postCapable()) { // or start one: this radio is then its command post, as the P4 Console is
        lv_obj_t *cr = button(chqOut, LV_SYMBOL_PLUS " Create a new team", C_VIOLET, LV_PCT(100), 30);
        lv_obj_add_event_cb(
            cr,
            [](lv_event_t *) {
                snprintf(self->chqDoName, sizeof(self->chqDoName), "%s", lv_textarea_get_text(self->chqName));
                self->kbHide();
                self->chqDo = CD_CREATE; // chqTick does it: see ChqDo
            },
            LV_EVENT_CLICKED, nullptr);
        wrap(label(chqOut, F10, C_DIM, "Create: type a team name above, no code. This radio becomes the command post and makes the code."));
    }
    // in a team
    chqIn = plain(c);
    lv_obj_set_size(chqIn, LV_PCT(100), LV_SIZE_CONTENT);
    column(chqIn, 4);
    chqTeamLbl = label(chqIn, F16, C_TEXT, "");
    oneLine(chqTeamLbl);
    lv_obj_set_width(chqTeamLbl, LV_PCT(100));
    lv_obj_t *o = button(chqIn, LV_SYMBOL_RIGHT " Open the team page", C_CYAN, LV_PCT(100), 30);
    lv_obj_add_event_cb(o, [](lv_event_t *) { self->openChq(); }, LV_EVENT_CLICKED, nullptr);
    if (chq->postCapable()) {
        toggle(chqIn, "Command post", &chqPostSw);
        lv_obj_add_event_cb(
            chqPostSw,
            [](lv_event_t *) {
                self->chq->setPost(lv_obj_has_state(self->chqPostSw, LV_STATE_CHECKED));
                self->toast(self->chq->post() ? "This radio is a command post: it calls the roll and greets new runners" : "This radio is a runner");
            },
            LV_EVENT_VALUE_CHANGED, nullptr);
    }
    r = fieldRow(chqIn, "Position beacon (off unless you choose)");
    chqBeacon = dropdown(r, "Off\nSmart: when you move\nEvery 5 minutes\nEvery 10 minutes\nEvery 15 minutes");
    lv_obj_set_width(chqBeacon, LV_PCT(100));
    lv_obj_add_event_cb(
        chqBeacon,
        [](lv_event_t *) {
            static const uint8_t M[5] = {0, Chasqui::kSmart, 5, 10, 15};
            const uint32_t i = lv_dropdown_get_selected(self->chqBeacon);
            self->chq->setBeacon(M[i < 5 ? i : 0]);
            self->toast(self->chq->beacon() == Chasqui::kSmart ? LV_SYMBOL_GPS " Smart beacon: after you move 150 m, or every 15 minutes"
                        : self->chq->beacon()                ? LV_SYMBOL_GPS " Beacon on: twice as far apart when the mesh is busy"
                                                             : "Beacon off");
        },
        LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_t *bh = label(chqIn, F10, C_DIM, "Sends your position on its own. It needs the GPS, and uses airtime: leave it off unless "
                                            "the command post asks for it. Smart sends only when you've moved.");
    wrap(bh);
    toggle(chqIn, "Auto-answer roll calls", &chqAutoSw);
    lv_obj_add_event_cb(
        chqAutoSw,
        [](lv_event_t *) {
            self->chq->setAutoAnswer(lv_obj_has_state(self->chqAutoSw, LV_STATE_CHECKED));
            self->toast(self->chq->autoAnswer() ? "A roll call answers itself after a minute" : "You answer roll calls yourself");
        },
        LV_EVENT_VALUE_CHANGED, nullptr);
    toggle(chqIn, "Repeat NEED HELP", &chqRepSw);
    lv_obj_add_event_cb(
        chqRepSw,
        [](lv_event_t *) {
            self->chq->setRepeatHelp(lv_obj_has_state(self->chqRepSw, LV_STATE_CHECKED));
            self->toast(self->chq->repeatHelp() ? "NEED HELP goes again every 30 s (3 times) until someone answers" : "NEED HELP goes once");
        },
        LV_EVENT_VALUE_CHANGED, nullptr);
    wrap(label(chqIn, F10, C_DIM, "Auto-answer: a roll call answers itself after a minute. Repeat: NEED HELP goes again every 30 s, "
                                  "3 times at most, until someone answers it."));
    chqCodeLbl = label(chqIn, F14, C_BLUE, "");
    wrap(chqCodeLbl);
    lv_obj_add_flag(chqCodeLbl, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *rr = plain(chqIn);
    lv_obj_set_size(rr, LV_PCT(100), LV_SIZE_CONTENT);
    row(rr, PAD);
    lv_obj_t *sc = button(rr, LV_SYMBOL_EYE_OPEN " Code", C_BLUE, LV_PCT(48), 30);
    lv_obj_set_flex_grow(sc, 1);
    lv_obj_add_event_cb(
        sc,
        [](lv_event_t *) {
            lv_obj_t *l = self->chqCodeLbl;
            if (!lv_obj_has_flag(l, LV_OBJ_FLAG_HIDDEN)) {
                lv_label_set_text(l, "");
                lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
                return;
            }
            char code[34];
            if (!self->chq->code(code))
                return self->toast("The team's channel isn't on this radio");
            char b[176];
            int k = snprintf(b, sizeof(b), "%s\nAnyone with it can read and send as the team.", code);
            uint8_t key[16];
            if (self->chq->post() && chq_code_parse(code, key)) { // the command post helps phones join too
                k += snprintf(b + k, sizeof(b) - (size_t)k, "\nIn a MeshCore app, the key: ");
                chq_hex(key, 16, b + k);
                chqWipe(key, sizeof(key));
            }
            lv_label_set_text(l, b);
            chqWipe(code, sizeof(code));
            chqWipe(b, sizeof(b));
            lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
        },
        LV_EVENT_CLICKED, nullptr);
    lv_obj_t *lv = button(rr, LV_SYMBOL_CLOSE " Leave", C_RED, LV_PCT(48), 30);
    lv_obj_set_flex_grow(lv, 1);
    lv_obj_add_event_cb(lv, [](lv_event_t *) { self->chqAskBox(CA_LEAVE); }, LV_EVENT_CLICKED, nullptr);
    chqRefreshMore();
}

void App::chqRefreshMore(void)
{
    if (!chqLevel || !chqIn)
        return;
    // the code shown is hidden again whenever this card is looked at anew (and when the screen locks)
    lv_label_set_text(chqCodeLbl, "");
    lv_obj_add_flag(chqCodeLbl, LV_OBJ_FLAG_HIDDEN);
    const bool in = chq->on();
    lv_obj_set_flag(chqIn, LV_OBJ_FLAG_HIDDEN, !in);
    lv_obj_set_flag(chqOut, LV_OBJ_FLAG_HIDDEN, in);
    if (in) {
        char b[64];
        snprintf(b, sizeof(b), LV_SYMBOL_LIST " %s%s", chq->team(), chq->channel() < 0 ? " (channel missing)" : "");
        setText(chqTeamLbl, b);
        const uint8_t bm = chq->beacon();
        lv_dropdown_set_selected(chqBeacon, bm == Chasqui::kSmart ? 1 : bm == 5 ? 2 : bm == 10 ? 3 : bm == 15 ? 4 : 0);
        lv_obj_set_state(chqAutoSw, LV_STATE_CHECKED, chq->autoAnswer());
        lv_obj_set_state(chqRepSw, LV_STATE_CHECKED, chq->repeatHelp());
        if (chqPostSw)
            lv_obj_set_state(chqPostSw, LV_STATE_CHECKED, chq->post());
    }
}

// ------------------------------------------------------------------ Home: the team card
void App::chqHomeCard(lv_obj_t *parent)
{
    if (!chqLevel)
        return;
    chqHome = card(parent, "CHASQUI TEAM");
    stop(chqHome);
    lv_obj_add_flag(chqHome, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(chqHome, C_CARD2, LV_STATE_PRESSED);
    // in a team: the team page. Not in one: More > Messages, with the cursor in the team name, so the only way in
    // is no longer buried in the settings (the Zero shows it on its home screen the same way)
    lv_obj_add_event_cb(
        chqHome,
        [](lv_event_t *) {
            if (self->chq->on())
                return self->openChq();
            self->selectTab(T_MORE);
            self->openMore(M_MESSAGES);
            if (self->chqName) {
                lv_obj_scroll_to_view_recursive(self->chqName, LV_ANIM_ON);
                self->refocus(self->chqName);
            }
        },
        LV_EVENT_CLICKED, nullptr);
    chqHomeTxt = label(chqHome, F14, C_TEXT, "");
    wrap(chqHomeTxt);
    chqRefreshHome();
}

void App::chqRefreshHome(void)
{
    if (!chqLevel || !chqHome)
        return;
    const bool in = chq->on();
    lv_obj_remove_flag(chqHome, LV_OBJ_FLAG_HIDDEN); // shown either way: out of a team it is the way in
    if (!in) {
        setText(chqHomeTxt, chq->postCapable() ? "Not in a team.\nOpen to join one, or start one." : "Not in a team.\nOpen to join one.");
        setColor(chqHomeTxt, C_MUTED);
        lv_obj_set_style_border_width(chqHome, T_BORDERS ? 1 : 0, 0);
        lv_obj_set_style_border_color(chqHome, T_GLASS ? edgeColor() : C_LINE, 0);
        return;
    }
    int help = 0;
    for (int i = 0; i < chq->runnerCount(); i++)
        help += chq->runner(i).help;
    char b[128];
    snprintf(b, sizeof(b), "%s  -  you: %s\n%d teammate%s heard%s", chq->team(), chq->stName(chq->myStatus()), chq->runnerCount(),
             chq->runnerCount() == 1 ? "" : "s", chq->beacon() ? "  -  beacon on" : "");
    if (help) {
        char h[40];
        snprintf(h, sizeof(h), "  -  " LV_SYMBOL_WARNING " %d NEED%s HELP", help, help == 1 ? "S" : "");
        strncat(b, h, sizeof(b) - strlen(b) - 1);
    }
    setText(chqHomeTxt, b);
    setColor(chqHomeTxt, help ? C_RED : C_TEXT);
    lv_obj_set_style_border_width(chqHome, help ? 2 : (T_BORDERS ? 1 : 0), 0);
    lv_obj_set_style_border_color(chqHome, help ? C_RED : (T_GLASS ? edgeColor() : C_LINE), 0);
}

// ------------------------------------------------------------------ the team page and its box
void App::buildChq(void)
{
    if (!chqLevel)
        return;
    chqOv = overlay("Team", &chqTitle, [](lv_event_t *) { self->closeChq(); });
    chqBody = plain(chqOv);
    lv_obj_set_size(chqBody, LV_PCT(100), H() - STATUS_H - NAV_H - 32);
    lv_obj_add_flag(chqBody, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(chqBody, LV_DIR_VER);
    lv_obj_set_style_pad_all(chqBody, PAD, 0);
    column(chqBody, PAD);
    const int32_t inner = W() - RAIL_W - 2 * PAD;

    // you: status, and what goes out with it
    lv_obj_t *you = card(chqBody, "YOUR STATUS");
    chqHead = label(you, F20, C_GREEN, "");
    oneLine(chqHead);
    lv_obj_set_width(chqHead, LV_PCT(100));
    chqHeadSub = label(you, F10, C_DIM, "");
    wrap(chqHeadSub);
    lv_obj_t *sr = plain(you);
    lv_obj_set_size(sr, LV_PCT(100), LV_SIZE_CONTENT);
    row(sr, 4);
    lv_obj_set_flex_flow(sr, LV_FLEX_FLOW_ROW_WRAP); // two rows of four: the team's names can be up to 10 letters
    lv_obj_set_style_pad_row(sr, 4, 0);
    const int32_t bw = (inner - 16 - 3 * 4) / 4;
    for (int i = 0; i < CHQ_LABELS; i++) {
        lv_obj_t *b = button(sr, CHQ_ST[CHQ_BTN[i]], chqColor(CHQ_BTN[i]), bw, 34);
        lv_obj_t *bl = lv_obj_get_child(b, 0);
        lv_obj_set_style_text_font(bl, LAND ? F12 : F10, 0);
        lv_obj_set_style_pad_hor(b, 1, 0);
        lv_obj_set_width(bl, bw - 4);
        lv_label_set_long_mode(bl, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_align(bl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_80, LV_STATE_CHECKED);
        lv_obj_set_style_text_color(lv_obj_get_child(b, 0), C_ON_ACCENT, LV_STATE_CHECKED);
        lv_obj_set_user_data(b, (void *)(intptr_t)CHQ_BTN[i]);
        lv_obj_add_event_cb(
            b,
            [](lv_event_t *e) {
                const int st = (int)(intptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_current_target(e));
                char err[96], ok[48];
                snprintf(ok, sizeof(ok), LV_SYMBOL_OK " Status %s sent", self->chq->stName(st));
                self->chqSay(self->chq->setStatus(st, err, sizeof(err)), ok, err);
                self->chqRender();
            },
            LV_EVENT_CLICKED, nullptr);
        chqStBtn[i] = b;
    }
    lv_obj_t *ar = plain(chqBody);
    lv_obj_set_size(ar, LV_PCT(100), LV_SIZE_CONTENT);
    row(ar, PAD);
    lv_obj_t *sp = button(ar, LAND ? LV_SYMBOL_GPS " Share position" : LV_SYMBOL_GPS " Position", C_CYAN, (inner - PAD) / 2, 36);
    lv_obj_add_event_cb(
        sp,
        [](lv_event_t *) {
            char err[96];
            self->chqSay(self->chq->sharePos(err, sizeof(err)), LV_SYMBOL_GPS " Position sent to the team", err);
            self->chqRender();
        },
        LV_EVENT_CLICKED, nullptr);
    chqHelpBtn = button(ar, LV_SYMBOL_WARNING " NEED HELP", C_RED, (inner - PAD) / 2, 36);
    lv_obj_set_style_bg_opa(chqHelpBtn, LV_OPA_40, 0);
    // tap: it asks first. Hold it 1.5 s: it goes at once (quicker with gloves on, and a pocket rarely holds that long)
    lv_obj_add_event_cb(
        chqHelpBtn,
        [](lv_event_t *e) {
            const lv_event_code_t c = lv_event_get_code(e);
            if (c == LV_EVENT_PRESSED) {
                self->chqHelpDownAt = lv_tick_get() | 1;
                self->chqHeld = false;
            } else if (c == LV_EVENT_PRESSING && self->chqHelpDownAt && !self->chqHeld && lv_tick_elaps(self->chqHelpDownAt) >= 1500) {
                self->chqHeld = true;
                self->chqHelpDownAt = 0;
                char err[96];
                self->chqSay(self->chq->help("", err, sizeof(err)), LV_SYMBOL_WARNING " NEED HELP sent. Set OK when you're safe.", err);
                self->chqRender();
            } else if (c == LV_EVENT_PRESS_LOST || c == LV_EVENT_RELEASED)
                self->chqHelpDownAt = 0;
            else if (c == LV_EVENT_CLICKED) {
                if (self->chqHeld)
                    self->chqHeld = false;
                else
                    self->chqAskBox(CA_HELP);
            }
        },
        LV_EVENT_ALL, nullptr);

    // who has answered your call for help (while it lasts)
    chqAckCard = card(chqBody, "YOUR CALL FOR HELP");
    lv_obj_set_style_border_width(chqAckCard, 2, 0);
    lv_obj_set_style_border_color(chqAckCard, C_RED, 0);
    chqAckTxt = label(chqAckCard, F14, C_TEXT, "");
    wrap(chqAckTxt);

    // quick reports: one tap sends it, with your position when there is a fix
    chqQuickCard = card(chqBody, "QUICK REPORTS");
    lv_obj_t *qr = plain(chqQuickCard);
    lv_obj_set_size(qr, LV_PCT(100), LV_SIZE_CONTENT);
    row(qr, 4);
    lv_obj_set_flex_flow(qr, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(qr, 4, 0);
    const int32_t qw = LAND ? (inner - 16 - 2 * 4) / 3 : (inner - 16 - 4) / 2; // "At checkpoint" on two lines, whole words
    for (int i = 0; i < CHQ_QUICKS; i++) {
        lv_obj_t *b = button(qr, "", C_VIOLET, qw, 34);
        lv_obj_t *bl = lv_obj_get_child(b, 0);
        lv_obj_set_style_text_font(bl, F10, 0);
        lv_obj_set_style_pad_hor(b, 1, 0);
        lv_obj_set_width(bl, qw - 4);
        lv_label_set_long_mode(bl, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_align(bl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_user_data(b, (void *)(intptr_t)i);
        lv_obj_add_event_cb(
            b,
            [](lv_event_t *e) {
                const int i = (int)(intptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_current_target(e));
                char err[96], ok[64];
                snprintf(ok, sizeof(ok), LV_SYMBOL_OK " Sent: %s", self->chq->quickAt(i).text);
                self->chqSay(self->chq->quick(i, err, sizeof(err)), ok, err);
                self->chqRender();
            },
            LV_EVENT_CLICKED, nullptr);
        chqQuickBtn[i] = b;
    }

    // the roll call, while there is one
    chqRollCard = card(chqBody, "ROLL CALL");
    lv_obj_set_style_border_width(chqRollCard, 2, 0);
    lv_obj_set_style_border_color(chqRollCard, C_AMBER, 0);
    chqRollTxt = label(chqRollCard, F14, C_TEXT, "");
    wrap(chqRollTxt);
    chqRollBtn = button(chqRollCard, LV_SYMBOL_OK " Answer", C_AMBER, LV_PCT(100), 32);
    lv_obj_add_event_cb(
        chqRollBtn,
        [](lv_event_t *) {
            char err[96];
            self->chqSay(self->chq->answerRoll(err, sizeof(err)), LV_SYMBOL_OK " Answered the roll call", err);
            self->chqRender();
        },
        LV_EVENT_CLICKED, nullptr);

    lv_obj_t *tm = card(chqBody, "TEAMMATES");
    chqList = plain(tm);
    lv_obj_set_size(chqList, LV_PCT(100), LV_SIZE_CONTENT);
    column(chqList, 4);

    if (chqLevel >= 2) {
        chqMarks = card(chqBody, "MARKERS");
        chqMarkList = plain(chqMarks);
        lv_obj_set_size(chqMarkList, LV_PCT(100), LV_SIZE_CONTENT);
        column(chqMarkList, 4);
        lv_obj_t *dm = button(chqMarks, LV_SYMBOL_PLUS " Drop a marker", C_VIOLET, LV_PCT(100), 30);
        lv_obj_add_event_cb(dm, [](lv_event_t *) { self->chqAskBox(CA_MARK); }, LV_EVENT_CLICKED, nullptr);
    }

    // leaving, at the foot of the page: the same question and the same work as the one on More > Messages, which is
    // a long way from here when you are on the team page
    lv_obj_t *lvc = card(chqBody, "LEAVE");
    wrap(label(lvc, F10, C_DIM, "The team's channel is removed from this radio. You need the code to join again."));
    lv_obj_t *lvb = button(lvc, LV_SYMBOL_CLOSE " Leave team", C_RED, LV_PCT(100), 32);
    lv_obj_add_event_cb(lvb, [](lv_event_t *) { self->chqAskBox(CA_LEAVE); }, LV_EVENT_CLICKED, nullptr);

    // the box that asks (over everything, like "Apply radio change?")
    chqBox = plain(scr);
    lv_obj_set_size(chqBox, W(), H());
    lv_obj_set_style_bg_color(chqBox, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(chqBox, LV_OPA_60, 0);
    lv_obj_add_flag(chqBox, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(chqBox, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *bc = card(chqBox, "");
    lv_obj_set_width(bc, std::min<int32_t>(W() - 24, 300));
    lv_obj_center(bc);
    chqBoxTitle = lv_obj_get_child(bc, 0);
    lv_obj_set_style_text_font(chqBoxTitle, F14, 0);
    lv_obj_set_height(chqBoxTitle, lv_font_get_line_height(F14)); // card() sized it for its small title font
    chqBoxText = label(bc, F12, C_TEXT, "");
    wrap(chqBoxText);
    if (chqLevel >= 2) {
        chqBoxKind = dropdown(bc, "Rally point\nHazard\nWater\nMedical\nCheckpoint\nNote");
        lv_obj_set_width(chqBoxKind, LV_PCT(100));
        chqBoxWhere = dropdown(bc, "At my position\nAt the cross on the map");
        lv_obj_set_width(chqBoxWhere, LV_PCT(100));
        chqBoxLabel = lv_textarea_create(bc);
        lv_textarea_set_one_line(chqBoxLabel, true);
        lv_textarea_set_max_length(chqBoxLabel, 24);
        lv_textarea_set_placeholder_text(chqBoxLabel, "Label (optional)");
        lv_obj_set_width(chqBoxLabel, LV_PCT(100));
        styleInput(chqBoxLabel);
        textHooks(chqBoxLabel);
        stop(chqBoxLabel);
    }
    lv_obj_t *br = plain(bc);
    lv_obj_set_size(br, LV_PCT(100), LV_SIZE_CONTENT);
    row(br, PAD);
    chqBoxNo = button(br, "Cancel", C_MUTED, LV_PCT(48), 32);
    lv_obj_set_flex_grow(chqBoxNo, 1);
    lv_obj_add_event_cb(chqBoxNo, [](lv_event_t *) { self->chqAnswer(false); }, LV_EVENT_CLICKED, nullptr);
    chqBoxYes = button(br, "OK", C_CYAN, LV_PCT(48), 32);
    lv_obj_set_flex_grow(chqBoxYes, 1);
    lv_obj_add_event_cb(chqBoxYes, [](lv_event_t *) { self->chqAnswer(true); }, LV_EVENT_CLICKED, nullptr);
}

void App::openChq(void)
{
    if (!chqLevel || !chqOv)
        return;
    if (!chq->on()) {
        selectTab(T_MORE);
        openMore(M_MESSAGES);
        return toast("Join a team first");
    }
    if (onTeamPage)
        return onTeamPage();
    lv_obj_add_flag(msgBox, LV_OBJ_FLAG_HIDDEN);
    if (chatOpen) // the keys follow what is on top: nothing left open under the team page
        closeChat();
    if (rm)
        closeRemote();
    if (rc)
        closeReach();
    chqOpen = true;
    chqDrawnVer = chq->version() - 1; // drawn afresh
    chqRender();
    lv_obj_remove_flag(chqOv, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(chqOv);
    if (!lv_obj_has_flag(chqBox, LV_OBJ_FLAG_HIDDEN))
        lv_obj_move_foreground(chqBox);
    lv_obj_scroll_to_y(chqBody, 0, LV_ANIM_OFF);
    refocus();
}

void App::closeChq(void)
{
    if (!chqOv)
        return;
    chqOpen = false;
    lv_obj_add_flag(chqOv, LV_OBJ_FLAG_HIDDEN);
    if (tab == T_HOME)
        chqRefreshHome();
    refocus();
}

void App::chqRender(void)
{
    if (!chqOpen || !chq)
        return;
    busy = "team";
    chqDrawnVer = chq->version();
    chqDrawnAt = lv_tick_get();
    char b[160];
    snprintf(b, sizeof(b), "Team: %s", chq->team());
    setText(chqTitle, b);
    const int my = chq->myStatus();
    setText(chqHead, my == ST_HELP ? "NEEDS HELP" : chq->stName(my));
    setColor(chqHead, chqColor(my));
    int32_t la, lo;
    const bool fix = m.gpsFix(la, lo) || chqFix(m);
    snprintf(b, sizeof(b), "%s%s%s", chq->channel() < 0 ? LV_SYMBOL_WARNING " The team's channel is missing: leave and join again. " : "",
             fix ? "GPS fix: your position goes with HELP, reports and roll-call answers." : "No GPS fix: HELP goes without a position.",
             chq->beacon() ? (chq->busy() ? "  Beacon on (mesh busy: slower)." : "  Beacon on.") : "");
    setText(chqHeadSub, b);
    for (int i = 0; i < CHQ_LABELS; i++) { // the command post's names; S1-S3 only once it has named them
        const char *nm = chq->stName(CHQ_BTN[i]);
        setButtonText(chqStBtn[i], nm);
        // the font follows the name: up to 10 letters fit on two lines, but a long word needs the small font
        lv_obj_set_style_text_font(lv_obj_get_child(chqStBtn[i], 0), LAND && strlen(nm) <= 5 ? F12 : F10, 0);
        lv_obj_set_flag(chqStBtn[i], LV_OBJ_FLAG_HIDDEN, !chq->stOffered(CHQ_BTN[i]));
        setOn(chqStBtn[i], my == CHQ_BTN[i]); // the button and its label: the label's colour follows
    }
    lv_obj_set_style_bg_opa(chqHelpBtn, my == ST_HELP ? LV_OPA_COVER : LV_OPA_40, 0);
    setButtonText(chqHelpBtn, my == ST_HELP ? LV_SYMBOL_WARNING " HELP SENT" : LV_SYMBOL_WARNING " NEED HELP");
    lv_obj_set_style_text_color(lv_obj_get_child(chqHelpBtn, 0), my == ST_HELP ? lv_color_white() : C_RED, 0); // red on red can't be read
    lv_obj_set_flag(chqAckCard, LV_OBJ_FLAG_HIDDEN, my != ST_HELP);
    if (my == ST_HELP && lv_obj_get_index(chqAckCard) != 0)
        lv_obj_move_to_index(chqAckCard, 0); // while it lasts, who answered comes first
    if (my == ST_HELP) {
        if (chq->helpAnswers()) {
            int k = snprintf(b, sizeof(b), LV_SYMBOL_OK " Help is coming:");
            for (int i = 0; i < chq->helpAnswers() && k > 0 && (size_t)k < sizeof(b); i++)
                k += snprintf(b + k, sizeof(b) - (size_t)k, "\n%s", chq->helpAnswer(i));
        } else
            snprintf(b, sizeof(b), "No answer yet.%s Set OK when you're safe.",
                     chq->repeatHelp() ? " It goes again every 30 s, 3 times, until someone answers." : "");
        setText(chqAckTxt, b);
        setColor(chqAckTxt, chq->helpAnswers() ? C_GREEN : C_TEXT);
        lv_obj_set_style_border_color(chqAckCard, chq->helpAnswers() ? C_GREEN : C_RED, 0);
    }
    for (int i = 0; i < CHQ_QUICKS; i++) {
        lv_obj_set_flag(chqQuickBtn[i], LV_OBJ_FLAG_HIDDEN, i >= chq->quickCount());
        if (i < chq->quickCount())
            setButtonText(chqQuickBtn[i], chq->quickAt(i).text);
    }

    const Chasqui::Roll &rl = chq->roll();
    lv_obj_set_flag(chqRollCard, LV_OBJ_FLAG_HIDDEN, !rl.seq);
    if (rl.seq) {
        char age[16];
        chqAge(rl.ms, age, sizeof(age));
        snprintf(b, sizeof(b), "#%u from %s, %s%s", rl.seq, rl.from, age, rl.answered ? "  -  answered" : "");
        setText(chqRollTxt, b);
        lv_obj_set_flag(chqRollBtn, LV_OBJ_FLAG_HIDDEN, rl.answered);
    }

    // teammates: rebuilt (24 rows at most)
    // the rows the keys are on are rebuilt: the cursor comes back to the same place afterwards
    lv_obj_t *keep = lv_group_get_focused(group);
    int keepRow = -1, keepMark = -1;
    if (keep && lv_obj_get_parent(keep) == chqList)
        keepRow = (int)lv_obj_get_index(keep);
    else if (keep && chqMarkList && lv_obj_get_parent(lv_obj_get_parent(keep)) == chqMarkList)
        keepMark = (int)lv_obj_get_index(lv_obj_get_parent(keep));
    lv_obj_clean(chqList);
    if (!chq->runnerCount()) {
        lv_obj_t *e = label(chqList, F12, C_MUTED, "No teammates heard yet. They show here as their messages arrive.");
        wrap(e);
    }
    for (int i = 0; i < chq->runnerCount(); i++) {
        const Chasqui::Runner &u = chq->runner(i);
        lv_obj_t *r = plain(chqList);
        lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_style_pad_all(r, 4, 0);
        lv_obj_set_style_radius(r, 6, 0);
        lv_obj_set_style_bg_color(r, u.help ? C_RED : C_CARD2, 0);
        lv_obj_set_style_bg_opa(r, u.help ? LV_OPA_20 : LV_OPA_COVER, 0);
        if (u.help) {
            lv_obj_set_style_border_width(r, 1, 0);
            lv_obj_set_style_border_color(r, C_RED, 0);
        }
        column(r, 0);
        lv_obj_t *top = plain(r);
        lv_obj_set_size(top, LV_PCT(100), LV_SIZE_CONTENT);
        row(top, 6);
        lv_obj_t *d = plain(top);
        lv_obj_set_size(d, 10, 10);
        lv_obj_set_style_radius(d, 5, 0);
        lv_obj_set_style_bg_color(d, chqColor(u.st), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_t *nm = label(top, F14, C_TEXT, u.name);
        lv_obj_set_flex_grow(nm, 1);
        oneLine(nm);
        char where[32];
        if (u.hasPos)
            chqWhere(m, u.lat, u.lon, where, sizeof(where));
        else
            snprintf(where, sizeof(where), "no position");
        if (chq->oldPos(u)) { // where they were: how long ago, next to the place
            char pa[16], w[56];
            chqAge(u.posMs, pa, sizeof(pa));
            snprintf(w, sizeof(w), "%s, %s ago", where[0] ? where : "position", pa);
            label(top, F12, C_DIM, w);
        } else
            label(top, F12, u.hasPos ? C_BLUE : C_DIM, where[0] ? where : "position known");
        char age[16], hops[24] = "";
        chqAge(u.seenMs, age, sizeof(age));
        if (u.hops >= 0)
            snprintf(hops, sizeof(hops), "  -  %d hop%s", u.hops, u.hops == 1 ? "" : "s");
        else if (u.hops == -2)
            snprintf(hops, sizeof(hops), "  -  via internet");
        snprintf(b, sizeof(b), "%s  -  %s%s%s%s%s", chq->stName(u.st), age, hops,
                 u.ansSeq && u.ansSeq == rl.seq ? "  -  answered" : "", u.note[0] ? "\n" : "", u.note);
        lv_obj_t *sub = label(r, F10, u.help ? C_RED : C_MUTED, b);
        wrap(sub);
        stop(r); // the keys can scroll through the list
    }

    if (chqLevel >= 2) {
        lv_obj_clean(chqMarkList);
        if (!chq->markCount()) {
            lv_obj_t *e = label(chqMarkList, F12, C_MUTED, "No markers yet.");
            wrap(e);
        }
        for (int i = 0; i < chq->markCount(); i++) {
            const Chasqui::Mark &k = chq->markAt(i);
            lv_obj_t *r = plain(chqMarkList);
            lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
            row(r, 6);
            pill(r, CHQ_MK[k.kind < MK_N ? k.kind : MK_NOTE], C_VIOLET);
            char where[32];
            chqWhere(m, k.lat, k.lon, where, sizeof(where));
            snprintf(b, sizeof(b), "%s%s%s  -  %s", k.label, k.label[0] ? "  " : "", where, k.mine ? "you" : k.owner);
            lv_obj_t *t = label(r, F12, C_TEXT, b);
            lv_obj_set_flex_grow(t, 1);
            oneLine(t);
            if (k.mine) {
                lv_obj_t *x = button(r, LV_SYMBOL_CLOSE, C_MUTED, 30, 24);
                lv_obj_set_user_data(x, (void *)(intptr_t)i);
                lv_obj_add_event_cb(
                    x,
                    [](lv_event_t *e) {
                        const int i = (int)(intptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_current_target(e));
                        if (i < 0 || i >= self->chq->markCount())
                            return;
                        char id[4], err[96];
                        snprintf(id, sizeof(id), "%s", self->chq->markAt(i).id);
                        self->chqSay(self->chq->unmark(id, err, sizeof(err)), "Marker removed", err);
                        self->chqRender();
                    },
                    LV_EVENT_CLICKED, nullptr);
            }
        }
    }
    if (topOverlay() == chqOv) { // the new rows into the keys' list
        lv_obj_t *prefer = nullptr;
        if (keepRow >= 0 && lv_obj_get_child_count(chqList))
            prefer = lv_obj_get_child(chqList, std::min<int32_t>(keepRow, (int32_t)lv_obj_get_child_count(chqList) - 1));
        else if (keepMark >= 0 && chqMarkList && (uint32_t)keepMark < lv_obj_get_child_count(chqMarkList))
            prefer = lv_obj_get_child(lv_obj_get_child(chqMarkList, keepMark), -1);
        // only for the keys: a preferred object is focused and scrolled to, which would pull a page scrolled by touch
        // back up every time it redraws
        if (prefer && !lv_obj_has_flag(prefer, LV_OBJ_FLAG_CLICKABLE))
            prefer = nullptr; // a removed marker's neighbour without an X: its label
        refocus(keysUsed ? (prefer ? prefer : (keep && keepRow < 0 && keepMark < 0 ? keep : nullptr)) : nullptr);
    }
}

void App::chqAskBox(int kind)
{
    if (!chqBox || !chq->on())
        return;
    char b[200];
    lv_color_t yc = C_CYAN;
    const char *yes = "OK", *no = "Cancel", *title = "";
    b[0] = 0;
    switch (kind) {
    case CA_HELP:
        title = LV_SYMBOL_WARNING " SEND NEED HELP?";
        snprintf(b, sizeof(b), "Everyone on the team is alerted%s. Set OK when you're safe again.",
                 chqFix(m) ? ", with your position" : " (no GPS fix: without a position)");
        yes = "Send HELP", yc = C_RED;
        break;
    case CA_ROLL: {
        const Chasqui::Roll &rl = chq->roll();
        title = LV_SYMBOL_BELL " ROLL CALL";
        snprintf(b, sizeof(b), "%s asks everyone to answer (#%u). You answer: %s%s.", rl.from, rl.seq, chq->stName(chq->myStatus()),
                 chqFix(m) ? ", with your position" : "");
        yes = LV_SYMBOL_OK " Answer", no = "Later", yc = C_AMBER;
        break;
    }
    case CA_ALARM: {
        title = LV_SYMBOL_WARNING " NEED HELP";
        char where[32] = "";
        const char *note = "";
        for (int i = 0; i < chq->runnerCount(); i++)
            if (!strcmp(chq->runner(i).name, chq->lastHelp())) {
                const Chasqui::Runner &u = chq->runner(i);
                if (u.hasPos)
                    chqWhere(m, u.lat, u.lon, where, sizeof(where));
                note = u.note;
            }
        snprintf(b, sizeof(b), "%s needs help%s%s%s%s.", chq->lastHelp(), where[0] ? ", " : "", where, note[0] ? ": " : "", note);
        yes = "Open team", no = "OK", yc = C_RED;
        break;
    }
    case CA_LEAVE:
        title = "LEAVE THE TEAM?";
        snprintf(b, sizeof(b), "The team's channel is removed from this radio. You need the code to join %s again.", chq->team());
        yes = LV_SYMBOL_CLOSE " Leave", yc = C_RED;
        break;
    case CA_MARK: {
        if (chqLevel < 2)
            return;
        const bool fix = chqFix(m);
        if (!fix && !mapFitted)
            return toast("No GPS fix: open the Map and centre it where the marker goes");
        title = LV_SYMBOL_PLUS " DROP A MARKER";
        if (!mapFitted)
            snprintf(b, sizeof(b), "To put it elsewhere, open the Map first and move it there.");
        else if (!fix)
            snprintf(b, sizeof(b), "No GPS fix: it goes at the cross on the map.");
        else { // where the cross is, so nobody has to guess
            char where[32];
            chqWhere(m, worldToLat(mapCY, mapZ), mapCX / (256.0 * (double)(1u << mapZ)) * 360.0 - 180.0, where, sizeof(where));
            snprintf(b, sizeof(b), "The cross on the map is %s of you.", where);
        }
        lv_dropdown_set_selected(chqBoxWhere, fix ? 0 : 1);
        yes = LV_SYMBOL_OK " Drop", yc = C_VIOLET;
        lv_textarea_set_text(chqBoxLabel, "");
        lv_dropdown_set_selected(chqBoxKind, MK_NOTE);
        break;
    }
    default:
        return;
    }
    chqAsk = kind;
    lv_label_set_text(chqBoxTitle, title);
    setColor(chqBoxTitle, yc);
    lv_label_set_text(chqBoxText, b);
    if (chqBoxKind) {
        lv_obj_set_flag(chqBoxKind, LV_OBJ_FLAG_HIDDEN, kind != CA_MARK);
        lv_obj_set_flag(chqBoxLabel, LV_OBJ_FLAG_HIDDEN, kind != CA_MARK);
        lv_obj_set_flag(chqBoxWhere, LV_OBJ_FLAG_HIDDEN, kind != CA_MARK);
    }
    // the button's colours follow what it does
    lv_obj_set_style_bg_color(chqBoxYes, yc, 0);
    lv_obj_set_style_border_color(chqBoxYes, yc, 0);
    lv_obj_t *yl = lv_obj_get_child(chqBoxYes, 0);
    lv_label_set_text(yl, yes);
    lv_obj_set_style_text_color(yl, yc, 0);
    setButtonText(chqBoxNo, no);
    lv_obj_remove_flag(chqBox, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(chqBox);
    // a question that sends something starts on Cancel (or Later), so a stray Enter sends nothing
    refocus(kind == CA_ALARM ? chqBoxYes : chqBoxNo);
}

void App::chqAnswer(bool yes)
{
    const int kind = chqAsk;
    chqAsk = CA_NONE;
    lv_obj_add_flag(chqBox, LV_OBJ_FLAG_HIDDEN);
    kbHide();
    char err[96];
    if (yes)
        switch (kind) {
        case CA_HELP:
            chqSay(chq->help("", err, sizeof(err)), LV_SYMBOL_WARNING " NEED HELP sent. Set OK when you're safe.", err);
            break;
        case CA_ROLL:
            chqSay(chq->answerRoll(err, sizeof(err)), LV_SYMBOL_OK " Answered the roll call", err);
            break;
        case CA_ALARM:
            if (!chqOpen)
                openChq();
            break;
        case CA_LEAVE:
            chqDo = CD_LEAVE; // chqTick does it: see ChqDo
            closeChq();
            break;
        case CA_MARK: {
            double la, lo;
            if (lv_dropdown_get_selected(chqBoxWhere) == 1) { // the cross: the centre of the map
                if (!mapFitted)
                    return toast("Open the Map first and move it to where the marker goes"), refocus();
                la = worldToLat(mapCY, mapZ);
                lo = mapCX / (256.0 * (double)(1u << mapZ)) * 360.0 - 180.0;
            } else if (!chqHost->myPos(la, lo)) // never somewhere else than what was picked
                return toast("No GPS fix: pick the cross on the map instead"), refocus();
            const uint32_t k = lv_dropdown_get_selected(chqBoxKind);
            chqSay(chq->mark((int)(k < MK_N ? k : MK_NOTE), la, lo, lv_textarea_get_text(chqBoxLabel), err, sizeof(err)),
                   LV_SYMBOL_OK " Marker sent to the team", err);
            break;
        }
        default:
            break;
        }
    chqRefreshMore();
    chqRefreshHome();
    if (chqOpen)
        chqRender();
    refocus();
}

// about every pass of the main loop
void App::chqTick(uint32_t t)
{
    if (!chqLevel || !chq)
        return;
    if (chqDo) { // left for the main loop by a button's callback, where this work overflows the stack: see ChqDo
        const int job = chqDo;
        chqDo = CD_NONE;
        char err[96];
        bool ok = false;
        switch (job) {
        case CD_LEAVE:
            chq->leave();
            chqHelpSeen = chqHelpSounded = chq->helpCount(); // an alarm still waiting goes with the team
            closeChq();
            chqRefreshMore();
            chqRefreshHome();
            toast("Left the team");
            return; // no team now: the rest of this pass has nothing to do
        case CD_JOIN:
            ok = chq->join(chqDoName, chqDoCode, err, sizeof(err));
            memset(chqDoCode, 0, sizeof(chqDoCode)); // the code doesn't stay in memory either
            if (ok)
                chqHelpSeen = chqHelpSounded = chq->helpCount();
            chqSay(ok, LV_SYMBOL_OK " Joined. Set your status on the team page.", err);
            chqRefreshMore();
            if (ok)
                openChq();
            break;
        case CD_CREATE:
            ok = chq->create(chqDoName, err, sizeof(err));
            if (ok)
                chqHelpSeen = chqHelpSounded = chq->helpCount();
            chqSay(ok, LV_SYMBOL_OK " Team made. Code, on this page, is what the others type.", err);
            chqRefreshMore();
            break;
        default:
            break;
        }
        memset(chqDoName, 0, sizeof(chqDoName));
    }
    chq->tick();
    if (!chq->on())
        return;
    // the box is free for a new question: nothing else asking, and not the user's own question half answered
    const bool boxFree = chqBox && lv_obj_has_flag(chqBox, LV_OBJ_FLAG_HIDDEN) && (!askBox || lv_obj_has_flag(askBox, LV_OBJ_FLAG_HIDDEN));
    // a teammate's NEED HELP: sounds and wakes the radio at once. Its box waits for the lock screen to be unlocked
    // (never unlocked for it: pocket taps could then send) and for a question already open to be answered
    if (chq->helpCount() != chqHelpSeen) {
        if (chq->helpCount() != chqHelpSounded && (!chqSoundAt || t - chqSoundAt >= 5000)) { // 5 s apart at most
            chqHelpSounded = chq->helpCount();
            chqSoundAt = t | 1;
            wake();
            m.playSound(3, std::max(70, m.uiPref("vol", 60)));
            if (!boxFree || lockObj)
                toast(LV_SYMBOL_WARNING " A teammate NEEDS HELP");
        }
        if (boxFree && !lockObj) {
            chqHelpSeen = chq->helpCount();
            chqAskBox(CA_ALARM);
            return;
        }
    }
    // v2: the command post hears you (after joining); a roll call answered by itself; your call for help answered
    if (chq->heardCount() != chqHeardSeen) {
        chqHeardSeen = chq->heardCount();
        toast(LV_SYMBOL_OK " The command post hears you");
    }
    if (chq->autoAnswered() != chqAutoSeen) {
        chqAutoSeen = chq->autoAnswered();
        toast(LV_SYMBOL_OK " Your radio answered the roll call");
    }
    if (chq->helpAnswers() != chqAckSeen) {
        const bool more = chq->helpAnswers() > chqAckSeen;
        chqAckSeen = chq->helpAnswers();
        if (more) {
            wake();
            if (m.uiPref("snd", 1) > 0)
                m.playSound(2, m.uiPref("vol", 60));
            char b[80];
            snprintf(b, sizeof(b), LV_SYMBOL_OK " %s", chq->helpAnswer(chqAckSeen - 1));
            toast(b);
        }
    }
    // a new roll call asks once (it stays on the team page until answered), when the box is free and unlocked
    const Chasqui::Roll &rl = chq->roll();
    if (rl.open && rl.seq && rl.count != chqRollShown && boxFree && !lockObj) {
        chqRollShown = rl.count;
        wake();
        if (m.uiPref("snd", 1) > 0)
            m.playSound(2, m.uiPref("vol", 60));
        chqAskBox(CA_ROLL);
    }
    // new messages, or the ages and distances moving on: at most once a second (a burst of answers to a roll call
    // must not rebuild the page for each one)
    if (chqOpen && awake && topOverlay() == chqOv && t - chqDrawnAt >= 1000 &&
        (chq->version() != chqDrawnVer || t - chqDrawnAt >= 15000))
        chqRender();
}

// teammates and markers on the map (the full version)
void App::chqMapDraw(lv_layer_t *layer, int32_t ox, int32_t oy)
{
    const bool topo = mapTiles() && mapTopo();
    if (chqLevel < 2 || !chq || !chq->on())
        return;
    int32_t x, y;
    for (int i = 0; i < chq->markCount(); i++) {
        const Chasqui::Mark &k = chq->markAt(i);
        if (!mapXY((int32_t)lround(k.lat * 1e6), (int32_t)lround(k.lon * 1e6), x, y))
            continue;
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.radius = 2;
        d.bg_color = C_VIOLET;
        d.bg_opa = LV_OPA_COVER;
        d.border_color = mapBg();
        d.border_width = 1;
        lv_area_t a = {ox + x - 4, oy + y - 4, ox + x + 4, oy + y + 4};
        lv_draw_rect(layer, &d, &a);
        char t[32];
        snprintf(t, sizeof(t), "%s%s%s", CHQ_MK[k.kind < MK_N ? k.kind : MK_NOTE], k.label[0] ? " " : "", k.label);
        mapText(layer, topo, t, ox + x + 7, oy + y - 6, F10, C_VIOLET, LV_OPA_COVER);
    }
    for (int i = chq->runnerCount() - 1; i >= 0; i--) { // HELP last, so on top
        const Chasqui::Runner &u = chq->runner(i);
        if (!u.hasPos || !mapXY((int32_t)lround(u.lat * 1e6), (int32_t)lround(u.lon * 1e6), x, y))
            continue;
        const lv_color_t c = chqColor(u.st);
        const bool old = chq->oldPos(u); // hollow, with its age: where they were, not where they are
        if (u.help)
            ring(layer, ox + x, oy + y, 9, 2, C_RED, LV_OPA_80);
        dot(layer, ox + x, oy + y, 6, mapBg(), LV_OPA_COVER);
        dot(layer, ox + x, oy + y, 5, c, LV_OPA_COVER);
        if (old)
            dot(layer, ox + x, oy + y, 3, mapBg(), LV_OPA_COVER);
        char nm[36], pa[16];
        snprintf(nm, sizeof(nm), "%.17s", u.name);
        if (old) {
            chqAge(u.posMs, pa, sizeof(pa));
            const size_t k = strlen(nm);
            snprintf(nm + k, sizeof(nm) - k, " %s", pa);
        }
        mapText(layer, topo, nm, ox + x + 8, oy + y - 6, F10, u.help ? C_RED : old ? C_MUTED : C_TEXT, LV_OPA_COVER);
    }
    // the cross: where "Drop a marker" can put one
    const int32_t cx = ox + lv_obj_get_width(mapObj) / 2, cy = oy + lv_obj_get_height(mapObj) / 2;
    for (int i = 0; i < 4; i++) { // a dark edge, then the cross itself
        const int32_t e = i < 2 ? 1 : 0, l = 7 + e;
        const lv_area_t a = i % 2 ? lv_area_t{cx - e, cy - l, cx + e, cy + l} : lv_area_t{cx - l, cy - e, cx + l, cy + e};
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = e ? mapBg() : C_VIOLET;
        d.bg_opa = LV_OPA_COVER;
        lv_draw_rect(layer, &d, &a);
    }
}

// ------------------------------------------------------------------ the web page's Team tab
// The team as this radio sees it, for the page (never the team code: joining, leaving and the code stay on the screen).
// Every name and note is a stranger's text: jsStr escapes it. Ages are seconds before now
void App::webChq(std::string &o)
{
    o.reserve(6144);
    if (!chqLevel || !chq || !chq->on()) {
        jsf(o, "{\"on\":false,\"level\":%d}", chqLevel);
        return;
    }
    const uint32_t now = lv_tick_get();
    auto age = [now](uint32_t t) { return (unsigned long)(t ? (now - t) / 1000 : 0); };
    o += "{\"on\":true,\"team\":";
    jsStr(o, chq->team());
    double la = 0, lo = 0;
    const bool fix = chqHost && chqHost->myPos(la, lo);
    jsf(o, ",\"level\":%d,\"chan\":%s,\"my\":%u,\"beacon\":%u,\"auto\":%s,\"repeat\":%s,\"busy\":%s,\"fix\":%s", chqLevel,
        chq->channel() >= 0 ? "true" : "false", chq->myStatus(), chq->beacon(), chq->autoAnswer() ? "true" : "false",
        chq->repeatHelp() ? "true" : "false", chq->busy() ? "true" : "false", fix ? "true" : "false");
    if (fix)
        jsf(o, ",\"pos\":[%.5f,%.5f]", la, lo);
    o += ",\"st\":[";
    for (int i = 0; i < ST_N; i++) {
        if (i)
            o += ',';
        jsStr(o, chq->stName(i));
    }
    o += "],\"offered\":[";
    for (int i = 0; i < ST_N; i++)
        o += i ? (chq->stOffered(i) ? ",true" : ",false") : (chq->stOffered(i) ? "true" : "false");
    o += "],\"quick\":[";
    for (int i = 0; i < chq->quickCount(); i++) {
        o += i ? ",[" : "[";
        jsStr(o, chq->quickAt(i).key);
        o += ',';
        jsStr(o, chq->quickAt(i).text);
        o += ']';
    }
    const Chasqui::Roll &rl = chq->roll();
    jsf(o, "],\"roll\":{\"seq\":%u,\"age\":%lu,\"answered\":%s,\"open\":%s,\"from\":", rl.seq, age(rl.ms), rl.answered ? "true" : "false",
        rl.open ? "true" : "false");
    jsStr(o, rl.from);
    o += "},\"answers\":[";
    for (int i = 0; i < chq->helpAnswers(); i++) {
        if (i)
            o += ',';
        jsStr(o, chq->helpAnswer(i));
    }
    o += "],\"runners\":[";
    for (int i = 0; i < chq->runnerCount(); i++) {
        const Chasqui::Runner &u = chq->runner(i);
        o += i ? ",{\"n\":" : "{\"n\":";
        jsStr(o, u.name);
        jsf(o, ",\"st\":%u,\"help\":%s,\"age\":%lu,\"hops\":%d,\"ans\":%s,\"note\":", u.st < ST_N ? u.st : 0, u.help ? "true" : "false",
            age(u.seenMs), u.hops, u.ansSeq && u.ansSeq == rl.seq ? "true" : "false");
        jsStr(o, u.note);
        if (u.hasPos)
            jsf(o, ",\"pos\":[%.5f,%.5f],\"page\":%lu}", u.lat, u.lon, age(u.posMs));
        else
            o += '}';
    }
    o += "],\"marks\":[";
    for (int i = 0; i < chq->markCount(); i++) {
        const Chasqui::Mark &k = chq->markAt(i);
        o += i ? ",{\"o\":" : "{\"o\":";
        jsStr(o, k.owner);
        o += ",\"id\":";
        jsStr(o, k.id);
        o += ",\"l\":";
        jsStr(o, k.label);
        jsf(o, ",\"k\":%u,\"age\":%lu,\"old\":%s,\"mine\":%s,\"pos\":[%.5f,%.5f]}", k.kind < MK_N ? k.kind : MK_NOTE, age(k.ms),
            k.old ? "true" : "false", k.mine ? "true" : "false",
            k.lat, k.lon);
    }
    o += "]}";
}

// one of the Team tab's actions, with the screen's own checks. op: hxparse::ChqOp (1 status, 2 help, 3 pos, 4 quick,
// 5 answer, 6 mark, 7 unmark, 8 beacon, 9 auto, 10 repeat)
std::string App::webChqDo(uint8_t op, int num, const char *text, double la, double lo)
{
    if (!chqLevel || !chq || !chq->on())
        return "{\"error\":\"This radio isn't on a team: join one on its screen (More > Messages > CHASQUI TEAM)\"}";
    char err[96] = "";
    const char *done = nullptr;
    bool ok = false;
    switch (op) {
    case 1: ok = chq->setStatus(num, err, sizeof(err)), done = "Status sent"; break;
    case 2: ok = chq->help(text, err, sizeof(err)), done = "NEED HELP sent to the team"; break;
    case 3: ok = chq->sharePos(err, sizeof(err)), done = "Position sent to the team"; break;
    case 4: ok = chq->quick(num, err, sizeof(err)), done = "Report sent"; break;
    case 5: ok = chq->answerRoll(err, sizeof(err)), done = "Answered the roll call"; break;
    case 6: {
        if (std::isnan(la) && (!chqHost || !chqHost->myPos(la, lo))) { // no place picked on the page's map: here
            snprintf(err, sizeof(err), "No GPS fix: place it on the map instead");
            break;
        }
        ok = chq->mark(num < MK_N ? num : MK_NOTE, la, lo, text, err, sizeof(err)), done = "Marker sent to the team";
        break;
    }
    case 7: ok = chq->unmark(text, err, sizeof(err)), done = "Marker removed"; break;
    case 8: {
        static const uint8_t M[5] = {0, Chasqui::kSmart, 5, 10, 15};
        chq->setBeacon(M[num < 5 ? num : 0]);
        ok = true, done = chq->beacon() ? "Beacon on" : "Beacon off";
        break;
    }
    case 9: chq->setAutoAnswer(num != 0), ok = true, done = num ? "Roll calls answer themselves after a minute" : "You answer roll calls yourself"; break;
    case 10: chq->setRepeatHelp(num != 0), ok = true, done = num ? "NEED HELP repeats until answered" : "NEED HELP goes once"; break;
    default: snprintf(err, sizeof(err), "Unknown action");
    }
    chqRefreshMore();
    chqRefreshHome();
    if (chqOpen)
        chqRender();
    std::string o;
    if (ok) {
        o = "{\"ok\":true,\"msg\":";
        jsStr(o, done);
    } else {
        o = "{\"error\":";
        jsStr(o, err[0] ? err : "Couldn't do that");
    }
    o += '}';
    return o;
}
