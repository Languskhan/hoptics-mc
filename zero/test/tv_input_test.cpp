// The TV with a real keyboard and mouse: the marker menu keeps its highlight, a click lands on what is seen there, a
// marker can be taken away again, and messages are typed and sent from the TV. MIT licence, see LICENSE.
#include "zero_dash.h"
#include "zero_theme.h"
#include "zero_model.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
static uint32_t now = 1000;
using D = hz::Dashboard;

struct Radio : hz::ZeroModel {
    Radio() : hz::ZeroModel("/tmp/hz-tv-input") {}
    std::string name;
    uint8_t key[16] = {};
    std::vector<std::string> sent;
    bool up = true;
    std::vector<hx::Contact> people;
    size_t contactCount() const override { return people.size(); }
    bool contactAt(size_t i, hx::Contact &c) const override { return i < people.size() && (c = people[i], true); }
    bool findContact(const uint8_t k[6], hx::Contact &c) const override { for (auto &p : people) if (!memcmp(p.key, k, 6)) return c = p, true; return false; }
    void add(const char *n, hx::NodeType t, double la, double lo, bool pos = true)
    {
        hx::Contact c;
        c.key[0] = (uint8_t)(people.size() + 1), c.key[1] = (uint8_t)(people.size() >> 8), c.type = t, c.hasPos = pos, c.lat = (int32_t)(la * 1e6), c.lon = (int32_t)(lo * 1e6), c.lastHeard = 1;
        snprintf(c.name, sizeof(c.name), "%s", n), people.push_back(c);
    }
    size_t channelCount() const override { return name.empty() ? 0 : 1; }
    bool channelAt(size_t, hx::Channel &c) const override { c.index = 3; snprintf(c.name, sizeof(c.name), "%s", name.c_str()); return !name.empty(); }
    int addPrivateChannel(const char *n, const uint8_t k[16]) override { name = n; memcpy(key, k, 16); return 3; }
    bool removeChannel(uint8_t) override { name.clear(); return true; }
    bool channelPrint(uint8_t, uint8_t o[4]) const override { memcpy(o, key, 4); return !name.empty(); }
    bool channelTeamCode(uint8_t, char o[34]) const override { chq_code_make(key, o); return true; }
    uint32_t sendText(const hx::ConvKey &, const char *t) override { if (!up) return 0; sent.push_back(t); return (uint32_t)sent.size(); }
    bool gpsFix(int32_t &a, int32_t &b) const override { a = 38680000, b = -121210000; return true; }
    void teamLog(const char *, const char *) override {}
};
static hx::App *app;
static lv_display_t *tv;
static D *d;
static void in(const char *who, const std::string &t)
{
    hx::Message m;
    m.conv.channel = 3;
    snprintf(m.from, sizeof(m.from), "%s", who);
    m.text = t.c_str(), m.time = 1700000000, m.pathLen = 1;
    app->onMessage(m);
}
static void turn(uint32_t ms) { now += ms; d->tick(now); app->team()->tick(); lv_timer_handler(); }
static lv_area_t box(lv_obj_t *o) { lv_area_t a; lv_obj_get_coords(o, &a); return a; }
// the control on the TV whose label says this, as someone looking at the screen finds it
static lv_obj_t *look(const std::string &t, lv_obj_t *o, bool whole)
{
    const char *s = nullptr;
    if (lv_obj_check_type(o, &lv_textarea_class))
        s = lv_textarea_get_text(o)[0] ? lv_textarea_get_text(o) : lv_textarea_get_placeholder_text(o);
    else if (lv_obj_check_type(o, &lv_label_class))
        s = lv_label_get_text(o);
    if (s)
        return lv_obj_is_visible(o) && (whole ? t == s : std::string(s).find(t) != std::string::npos) ? o : nullptr;
    for (uint32_t i = lv_obj_get_child_count(o); i-- > 0;) // the ones in front first
        if (lv_obj_t *r = look(t, lv_obj_get_child(o, (int32_t)i), whole))
            return lv_obj_check_type(r, &lv_label_class) && !lv_obj_has_flag(r, LV_OBJ_FLAG_CLICKABLE) && lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE) ? o : r;
    return nullptr;
}
static lv_obj_t *find(const std::string &t)
{
    lv_obj_t *s = lv_display_get_screen_active(tv), *o = look(t, s, true); // the button that says just this, before a line with it in it
    return o ? o : look(t, s, false);
}
static void clickAt(int x, int y)
{
    d->pointTo(x, y), turn(40), turn(40);
    d->mouseButton(true), turn(40), d->mouseButton(false), turn(40), turn(40);
}
static bool click(const std::string &t)
{
    lv_obj_t *o = find(t);
    if (!o)
        return printf("nothing on the TV says \"%s\"\n", t.c_str()), false;
    const lv_area_t a = box(o);
    clickAt((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2);
    return true;
}
static std::string on() // what the highlight is on, "?" when that can't be seen
{
    lv_obj_t *o = d->focusedObj();
    if (!o || !lv_obj_is_visible(o) || !lv_obj_get_child_count(o) || !lv_obj_check_type(lv_obj_get_child(o, 0), &lv_label_class))
        return "?";
    return lv_label_get_text(lv_obj_get_child(o, 0));
}

static void markerMenu()
{
    static const char *const KIND[] = {"Rally point", "Hazard", "Water", "Medical", "Checkpoint", "Note", "Cancel"};
    // every arrow from every button in the menu ends on a button of the menu
    d->setKeys(true);
    for (const char *want : KIND)
        for (D::Key k : {D::K_LEFT, D::K_RIGHT, D::K_UP, D::K_DOWN, D::K_TAB}) {
            CHECK(click("Marker"));
            for (int i = 0; i < 12 && on() != want; i++) // walk there by TAB from the first
                d->key(D::K_TAB);
            if (on() != want) { printf("TAB never reaches %s\n", want); fails++; }
            d->key(k), turn(40);
            const std::string at = on();
            bool ok = false;
            for (const char *w : KIND)
                ok |= at == w;
            if (!ok) { printf("menu: from %s, key %d: the highlight goes to \"%s\"\n", want, (int)k, at.c_str()); fails++; }
            while (find("What kind of marker?"))
                d->key(D::K_BACK), turn(40);
        }
    // a click on a button takes the highlight to that button, not to the map behind it
    CHECK(click("Marker"));
    lv_obj_t *b = find("Water");
    CHECK(b);
    if (b) {
        const lv_area_t a = box(b);
        d->pointTo((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2), turn(40), d->mouseButton(true);
        CHECK(d->focusedObj() == b);
        d->pointTo(5, 5), turn(40), d->mouseButton(false), turn(40), turn(40);
    }
    while (find("What kind of marker?"))
        d->key(D::K_BACK), turn(40);
    d->setKeys(false);
}

static int px4(int v) { return v * (int)lv_display_get_vertical_resolution(tv) / 540; } // the layout's units
static bool says(const std::string &t) { return find(t) != nullptr; }
static void keys(const char *t) { for (; *t; t++) d->type(*t); }
static int marks() { return app->team()->markCount(); }
static int count(const Radio &r, const std::string &start) { int n = 0; for (auto &s : r.sent) n += !s.rfind(start, 0); return n; }

static void markers(Radio &r)
{
    // by mouse: place one, click it on the map, remove it
    CHECK(click("Marker") && click("Water") && says("click the map where it goes"));
    clickAt(px4(200), px4(200));
    CHECK(marks() == 1 && count(r, "^M ") == 1);
    turn(5000);
    clickAt(px4(200), px4(191)); // on the diamond
    CHECK(says("Yours") && says("Remove  (Del)"));
    CHECK(click("Remove  (Del)") && says("from everyone's map?") && marks() == 1); // it asks first
    CHECK(click("Cancel") && marks() == 1 && !says("everyone's map"));
    CHECK(click("Remove  (Del)") && click("Remove"));
    CHECK(marks() == 0 && r.sent.back().find("DEL") != std::string::npos);
    turn(5000);
    // by keyboard alone: place one with a name, then take it away with Delete from its line in the log
    d->setKeys(true);
    CHECK(click("Marker"));
    d->key(D::K_RIGHT), d->key(D::K_OK), turn(40); // Hazard
    CHECK(says("Hazard") && !d->type(' ') && !d->type('\b')); // nothing typed yet: OK, and back
    keys("Dead treee");
    CHECK(d->type('\b') && d->type(' ') && d->type('\b') && !d->type('\n') && !d->type((char)0xC3));
    keys("s that is far too long for a marker's name");
    turn(40);
    d->key(D::K_LEFT), d->key(D::K_OK), turn(40);
    CHECK(marks() == 1 && !strcmp(app->team()->markAt(0).label, "Dead trees that is far t"));
    turn(5000);
    d->key(D::K_BACK), turn(40); // the arrows let go of the map
    for (int i = 0; i < 60 && !(d->focusedObj() && lv_obj_get_child_count(d->focusedObj()) == 2 && !strncmp(lv_label_get_text(lv_obj_get_child(d->focusedObj(), 1)), "You: Hazard, Dead", 17)); i++)
        d->key(D::K_TAB);
    lv_obj_t *line = d->focusedObj();
    d->key(D::K_OK), turn(40);
    CHECK(says("Hazard: Dead trees"));
    d->key(D::K_DEL), turn(40);
    CHECK(says("from everyone's map?") && on() == "Remove");
    r.up = false; // the radio is away: it says so and the marker stays
    d->key(D::K_OK), turn(40);
    CHECK(marks() == 1);
    r.up = true;
    d->key(D::K_OK), turn(40);
    CHECK(marks() == 0 && d->focusedObj() == line); // the highlight is back where it was
    d->key(D::K_DEL), turn(40);
    CHECK(marks() == 0); // its line is still there, its marker isn't
    turn(5000);
    // a teammate's: hidden here, nothing sent; back when they send it again; gone under the question when they remove it
    in("Kai", "^M abc CP 38.69,-121.20 gate"), in("Rosa", "^M abc CP 38.68,-121.21 other");
    turn(1100);
    const size_t sent = r.sent.size();
    CHECK(marks() == 2 && click("Kai: Checkpoint, gate") && says("From Kai") && click("Hide here  (Del)") && says("Only Kai can remove it"));
    CHECK(click("Hide here") && marks() == 1 && !strcmp(app->team()->markAt(0).owner, "Rosa") && r.sent.size() == sent);
    CHECK(click("Kai: Marker CP") && says("That marker is gone"));
    in("Kai", "^M abc CP 38.69,-121.20 gate"), turn(1100);
    CHECK(marks() == 2 && click("Kai: Checkpoint, gate") && click("Hide here  (Del)"));
    in("Kai", "^M abc DEL"), turn(1100), turn(1100);
    CHECK(marks() == 1 && !says("Only Kai can remove it"));
    // TAB on the map goes on from the team to the markers
    clickAt(px4(300), px4(120));
    d->key(D::K_OK);
    bool got = false;
    for (int i = 0; i < 8 && !got; i++) d->key(D::K_TAB), turn(40), got = says("From Rosa");
    CHECK(got);
    d->key(D::K_BACK), d->key(D::K_BACK), turn(40);
    CHECK(!says("From Rosa"));
    d->setKeys(false);
}

static void messages(Radio &r)
{
    hx::ConvKey a, b;
    a.channel = 3, b.dm = true, memcpy(b.key, "\1\2\3\4\5\6", 6);
    static bool sendOk = true;
    static std::vector<std::pair<bool, std::string>> out; // dm, text
    d->chats = [](size_t max) {
        std::vector<D::ChatItem> v;
        for (const auto &c : app->chatsWhere([](const hx::ConvKey &) { return true; }, max)) v.push_back({c.key, c.title, c.unread, c.last, false});
        return v;
    };
    d->chatLines = [](const hx::ConvKey &k, size_t max, bool read, std::vector<D::ChatLine> &o) {
        std::vector<hx::App::PeekLine> v;
        o.clear();
        if (!app->chatPeek(k, max, read, v)) return false;
        for (auto &l : v) o.push_back({l.from, l.text, l.time, l.mine, l.state});
        return true;
    };
    d->sendChat = [](const hx::ConvKey &k, const std::string &t, std::string &e) {
        if (!sendOk) return e = "Not sent: test", false;
        out.push_back({k.dm, t});
        return app->chatSend(k, t.c_str(), e);
    };
    in("Kai", "hello there");
    hx::Message m;
    m.conv = b, m.text = "just you", m.time = 1700000001;
    snprintf(m.from, sizeof(m.from), "Dana");
    app->onMessage(m);
    std::string direct; // that chat's name in the list: an unknown sender's key
    std::string team;
    for (const auto &c : d->chats(9)) (c.key.dm ? direct : team) = c.title + "   "; // (its row has its age after it)
    d->openMessages(), turn(1100);
    d->setKeys(false), turn(40);
    CHECK(!d->typing() && !d->type('x') && says("press Ctrl+T")); // the keys are the Zero's: nothing is taken
    CHECK(click("Write a message") && d->keysOn() && d->typing());  // a click on the box brings them
    const bool dm = [&] { d->type('q'), d->key(D::K_OK), turn(40); return out.size() == 1 && out[0].first; }();
    CHECK(out.size() == 1 && out[0].second == "q" && !r.sent.empty() && r.sent.back() == "q" && says("You:  q"));
    keys("Hi all, 5 o'clock?");
    CHECK(d->type('\b') && d->type('!') && !d->type('\n') && !d->type((char)0x80));
    for (int i = 0; i < 3; i++) d->key(D::K_LEFT); // the cursor moves in the text, not the highlight off it
    d->type('K'), d->key(D::K_END), d->type('?'), d->key(D::K_HOME), d->key(D::K_DEL), d->type('h');
    sendOk = false, d->key(D::K_OK), turn(40);
    CHECK(says("Not sent: test") && says("hi all") && out.size() == 1); // it couldn't go: the text stays
    // another chat has a box of its own, and what was written is back on the way back
    d->key(D::K_BACK), turn(40);
    CHECK(d->pageShown() == 3);
    CHECK(click(dm ? team : direct) && !says("hi all"));
    sendOk = true, d->type('z'), d->key(D::K_OK), turn(40);
    CHECK(out.size() == 2 && out[1].first != dm && out[1].second == "z");
    CHECK(click(dm ? direct : team) && says("hi all"));
    lv_obj_t *send = find("Send");
    CHECK(send && click("Send") && out.size() == 3 && out[2].first == dm && out[2].second == "hi all, 5 o'cloKck!?" && !says("hi all, 5 o'cloKck!?_"));
    for (int i = 0; i < 400; i++) d->type('w');
    d->key(D::K_OK);
    CHECK(out.size() == 4 && out[3].second.size() == D::kTextMax);
    keys("  "), d->key(D::K_OK);
    CHECK(out.size() == 4); // only spaces: nothing to send
    // the layout built again (a waterfall comes and goes) keeps what was half written
    keys("half"), d->setSdr(true, 915.0, 2400000), d->setSdr(false, 0, 0), d->openMessages(), turn(1100);
    CHECK(click(dm ? direct : team) && says("half"));
    // up from the box is the conversation, down comes back; ESC leaves the box, then the page
    d->type('!'), d->key(D::K_UP);
    lv_obj_t *conv = d->focusedObj();
    d->type('!');
    CHECK(d->focusedObj() != conv && says("half!!"));
    d->key(D::K_BACK);
    CHECK(d->pageShown() == 3 && d->focusedObj() == conv);
    d->key(D::K_BACK);
    CHECK(d->pageShown() != 3);
    d->setKeys(false);
}

static void mouse()
{ // unplugged with its button down: nothing is clicked, and the next mouse works
    d->openTeamForTest(), turn(1100);
    lv_obj_t *o = find("Status");
    CHECK(o);
    if (!o) return;
    const lv_area_t a = box(o);
    d->pointTo((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2), turn(40);
    d->mouseButton(true), turn(40), d->mouseCancel(), turn(40), turn(40);
    CHECK(!says("Your status"));
    CHECK(click("Status") && says("Your status"));
    clickAt(px4(200), px4(150)); // a click away closes the menu
    CHECK(!says("Your status"));
    CHECK(click("Report"));
    lv_obj_t *c = find("Cancel"), *p = c ? lv_obj_get_parent(lv_obj_get_parent(c)) : nullptr; // all nine inside their panel
    CHECK(c && box(c).y2 < box(p).y2 && box(c).x2 < box(p).x2);
    CHECK(click("Cancel"));
}

static void nodeMap(Radio &r)
{
    r.add("AB0OO-909", hx::NodeType::Repeater, 38.662, -121.084), r.add("Dana", hx::NodeType::Chat, 38.69, -121.2), r.add("Nowhere", hx::NodeType::Repeater, 0, 0, false),
        r.add("Zeros", hx::NodeType::Repeater, 0, 0), r.add("Pole", hx::NodeType::Sensor, 90, 180), r.add("Far", hx::NodeType::Room, -33.9, 151.2);
    d->openNodePage("AB0OO-909"), turn(1100);
    CHECK(says("See on map") && click("See on map") && d->pageShown() == 8);
    CHECK(says("AB0OO-909") && says("of you") && says("38.66200, -121.08400") && !says("Message  ")); // a repeater: nobody to write to
    CHECK(click("Its page") && d->pageShown() == 2 && click("Back") && d->pageShown() == 8 && click("Back") && d->pageShown() == 2);
    for (const char *n : {"Nowhere", "Zeros", "Pole"}) // no place shared, or not one on the map: no button
    {
        d->openNodePage(n), turn(1100);
        CHECK(!says("See on map"));
    }
    // by keyboard: the map has the arrows from the start, Tab goes on by distance, ESC lets go, then back
    d->openNodePage("Dana"), d->setKeys(true), turn(1100);
    for (int i = 0; i < 40 && on().find("See on map") == std::string::npos; i++) d->key(D::K_TAB);
    d->key(D::K_OK), turn(40);
    CHECK(d->pageShown() == 8 && says("Dana") && says("Tab the next node"));
    d->key(D::K_LEFT), d->key(D::K_PGUP), d->key(D::K_PGDN), d->key(D::K_TAB), turn(40);
    CHECK(d->pageShown() == 8 && says("AB0OO-909"));
    d->key(D::K_TAB), turn(40);
    CHECK(says("Far") && says("Room server"));
    d->key(D::K_BACK), turn(40);
    CHECK(d->pageShown() == 8 && !says("Tab the next node"));
    d->key(D::K_BACK), turn(40);
    CHECK(d->pageShown() == 2);
    d->setKeys(false);
    // everyone, and hostile contacts: thousands of them, odd names, places out of range
    d->key(D::K_PAGE2), turn(1100);
    CHECK(click("Map") && d->pageShown() == 8 && says("3 nodes with a position"));
    for (int i = 0; i < 3000; i++) {
        char n[32];
        for (char &c : n) c = (char)(1 + rand() % 255);
        n[rand() % 31] = 0, n[31] = 0;
        r.add(n, (hx::NodeType)(rand() % 6), rand() % 200 - 100 + 0.5, rand() % 420 - 210 + 0.5);
        r.people.back().lat = rand() % 9 ? r.people.back().lat : INT32_MIN;
    }
    turn(11000);
    for (int i = 0; i < 120; i++) {
        clickAt(px4(20 + rand() % 630), px4(55 + rand() % 420)), d->mouseWheel(rand() % 5 - 2);
        if (d->pageShown() != 8) d->key(D::K_PAGE2), turn(40), click("Map");
    }
    r.people.clear(), turn(11000); // all gone
    CHECK(d->pageShown() == 8 && says("0 nodes with a position"));
}

// the Zero's theme changes under every page: the TV follows, a half-written message and the page stay
static void themes()
{
    d->openMessages(), turn(1100);
    CHECK(click("half!!") && d->typing()); // (what messages() left there)
    keys(" a line");
    for (int t : {2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 1, 6, 0}) {
        CHECK(hz::setPalette(t));
        d->themeChanged(), turn(1100);
        CHECK(says("half!! a line") && says("Messages"));
    }
    d->setKeys(false);
    for (int t : {2, 4, 5, 8, 0, 10, 14, 6}) {
        hz::setPalette(t), d->themeChanged(), turn(40);
        for (const char *p : {"Deck", "Nodes", "Messages", "Insights", "Team", "Reach"}) {
            CHECK(click(p));
            turn(1100), hz::setPalette(t == 2 ? 3 : 2), d->themeChanged(), hz::setPalette(t), d->themeChanged(), turn(40);
        }
    }
    hz::setPalette(hx::TH_8BIT), d->themeChanged(), turn(40); // the rest in the widest letters
}

int main(int argc, char **argv)
{
    const int W = argc > 2 ? atoi(argv[1]) : 1920, H = argc > 2 ? atoi(argv[2]) : 1080;
    (void)!system("rm -rf /tmp/hz-tv-input; mkdir -p /tmp/hz-tv-input");
    srand(5);
    lv_init();
    lv_tick_set_cb([] { return now; });
    auto screen = [](int w, int h) {
        lv_display_t *s = lv_display_create(w, h);
        uint16_t *b = (uint16_t *)malloc((size_t)w * 60 * 2);
        lv_display_set_buffers(s, b, nullptr, (uint32_t)w * 120, LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(s, [](lv_display_t *x, const lv_area_t *, uint8_t *) { lv_display_flush_ready(x); });
        return s;
    };
    lv_display_t *lcd = screen(320, 170);
    tv = screen(W, H);
    lv_display_set_default(lcd);
    static Radio r;
    r.setUiPref("maptiles", 0);
    static hx::App a(r);
    app = &a;
    a.begin();
    static hz::TeamTrails trails;
    static D dash(r);
    d = &dash;
    d->app = &a, d->trails = &trails;
    d->begin(tv, "/tmp/hz-tv-input");
    lv_display_set_default(lcd);
    char err[96];
    CHECK(a.team()->create("Ridge", err, sizeof(err)));
    in("Kai", "^P 38.70120,-121.18050 MOVE");
    turn(1100);
    d->openTeamForTest();
    turn(1100);
    markerMenu();
    markers(r);
    messages(r);
    themes();
    mouse();
    nodeMap(r);
    printf(fails ? "TV keyboard and mouse %dx%d: %d FAILED\n" : "TV keyboard and mouse %dx%d: ok\n", W, H, fails);
    fflush(stdout);
    _Exit(fails != 0);
}
