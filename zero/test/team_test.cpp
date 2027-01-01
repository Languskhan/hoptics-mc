// The Chasqui pages on both screens, under ASan/UBSan: a team member who sends anything at all (positions at the poles
// and the date line, names of odd bytes, floods of names and markers), while keys and clicks land anywhere. Then the
// rules a screen could break: NEED HELP is only sent when asked for twice or held, and the map's places are right.
#include "zero_dash.h"
#include "zero_model.h"
#include "zero_reachpage.h"
#include "zero_team.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
static uint32_t now = 1000;

struct Radio : hz::ZeroModel { // a radio with one free channel slot, that says what it was asked to send
    Radio() : hz::ZeroModel("/tmp/hz-team-test") {}
    std::string name;
    uint8_t key[16] = {};
    std::vector<std::string> sent;
    bool pos = true;
    size_t channelCount() const override { return name.empty() ? 0 : 1; }
    bool channelAt(size_t, hx::Channel &c) const override { c.index = 3; snprintf(c.name, sizeof(c.name), "%s", name.c_str()); return !name.empty(); }
    int addPrivateChannel(const char *n, const uint8_t k[16]) override { name = n; memcpy(key, k, 16); return 3; }
    bool removeChannel(uint8_t) override { name.clear(); return true; }
    bool channelPrint(uint8_t, uint8_t o[4]) const override { memcpy(o, key, 4); return !name.empty(); }
    bool channelTeamCode(uint8_t, char o[34]) const override { chq_code_make(key, o); return true; }
    uint32_t sendText(const hx::ConvKey &, const char *t) override { sent.push_back(t); return (uint32_t)sent.size(); }
    bool gpsFix(int32_t &a, int32_t &b) const override { a = 38680000, b = -121210000; return pos; }
    void teamLog(const char *, const char *) override {}
};
static hx::App *app;
static void in(const char *who, const std::string &t)
{
    hx::Message m;
    m.conv.channel = 3;
    snprintf(m.from, sizeof(m.from), "%s", who);
    m.text = t.c_str(), m.time = 1700000000, m.pathLen = 1;
    app->onMessage(m);
}
static int count(const Radio &r, const char *start) { int n = 0; for (auto &s : r.sent) n += !s.rfind(start, 0); return n; }

int main()
{
    (void)!system("rm -rf /tmp/hz-team-test; mkdir -p /tmp/hz-team-test");
    srand(11);
    lv_init();
    lv_tick_set_cb([] { return now; });
    auto screen = [](int w, int h) {
        lv_display_t *d = lv_display_create(w, h);
        uint16_t *b = (uint16_t *)malloc((size_t)w * 60 * 2);
        lv_display_set_buffers(d, b, nullptr, (uint32_t)w * 120, LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(d, [](lv_display_t *x, const lv_area_t *, uint8_t *) { lv_display_flush_ready(x); });
        return d;
    };
    lv_display_t *lcd = screen(320, 170), *tv = screen(1280, 720);
    lv_display_set_default(lcd);
    static Radio r;
    r.setUiPref("maptiles", 0);
    static hx::App a(r);
    app = &a;
    a.begin();
    static hz::TeamTrails trails;
    static hz::TeamPage page(r, a, trails);
    static hz::TeamPage *gp = &page;
    a.onTeamPage = [] { gp->open(); };
    static hz::Dashboard d(r);
    d.app = &a, d.trails = &trails;
    d.begin(tv, "/tmp/hz-team-test");
    lv_display_set_default(lcd);
    auto turn = [&](uint32_t ms) { now += ms; trails.note(*a.team()); page.tick(now); d.tick(now); a.team()->tick(); lv_timer_handler(); };
    d.openTeamForTest();
    turn(100);
    CHECK(d.teamTextForTest().find("Not on a Chasqui team") != std::string::npos);
    page.open();
    CHECK(!page.isOpen()); // no team: nothing to open
    { // the pointer over a control shows, and leaves with it; a click's work has the Zero's screen as LVGL's default
        static lv_display_t *during = nullptr;
        d.keysChanged = [](bool) { during = lv_display_get_default(); };
        d.setKeys(true);
        lv_obj_t *o = d.focusedObj();
        CHECK(o);
        lv_area_t at;
        lv_obj_get_coords(o, &at);
        d.setKeys(false);
        auto point = [&](int x, int y) { d.pointTo(x, y), turn(40), turn(40); };
        point((at.x1 + at.x2) / 2, (at.y1 + at.y2) / 2);
        CHECK(lv_obj_has_state(o, LV_STATE_HOVERED));
        d.mouseButton(true), turn(40), d.mouseButton(false), turn(40), turn(40);
        CHECK(lv_obj_has_state(o, LV_STATE_HOVERED) && !lv_obj_has_state(o, LV_STATE_FOCUSED));
        point(3, 715);
        CHECK(!lv_obj_has_state(o, LV_STATE_HOVERED));
        during = nullptr;
        for (int x = 760; x < 900 && !during; x += 20) // the keys button in the header
            point(x, 26), d.mouseButton(true), turn(40), d.mouseButton(false), turn(40);
        CHECK(during == lcd && lv_display_get_default() == lcd);
        d.setKeys(false), d.keysChanged = nullptr;
        d.openTeamForTest();
    }
    char err[96];
    hx::Chasqui &c = *a.team();
    CHECK(c.create("Ridge", err, sizeof(err)) && c.post());
    { // A with nobody, no marker and no GPS fix: the map stays where it was, and still takes a marker at its middle
        a.stayAwake();
        page.open();
        r.pos = false;
        turn(1100);
        page.key('a');
        CHECK(a.root() && page.isOpen());
        page.key('m'), page.key(hx::K_ENTER), page.key(hx::K_ENTER);
        CHECK(c.markCount() == 1 && c.markAt(0).lat > 38.6 && c.markAt(0).lat < 38.8);
        turn(30000);
        a.stayAwake();
        if (c.markCount()) {
            CHECK(c.unmark(c.markAt(0).id, err, sizeof(err)) && !c.markCount());
        }
        page.key('a');
        turn(30000);
        page.close();
        r.pos = true;
        r.sent.clear();
    }
    { // Clear all markers: from the marker menu, on the second Enter only
        a.stayAwake(), page.open(), turn(5000);
        CHECK(c.mark(MK_WATER, 38.7, -121.2, "Spring", err, sizeof(err)));
        in("Kai", "^M abc HAZ 38.71,-121.21 Tree");
        turn(5000);
        page.key('m'), page.key(hx::K_LEFT), page.key(hx::K_ENTER); // the last line: all markers
        page.key(hx::K_LEFT), page.key(hx::K_ENTER);                 // the last line: clear them
        CHECK(c.markCount() == 2);
        page.key(hx::K_ENTER);
        for (int i = 0; i < 10; i++) turn(1000);
        CHECK(!c.markCount() && count(r, "^M") == 2);
        page.close(), r.sent.clear();
    }
    in("Kai", "^P 38.70120,-121.18050 MOVE");
    in("Tomas", "^H 38.67810,-121.20530 #ff0000 ankle#");
    turn(1100);
    const std::string t = d.teamTextForTest();
    CHECK(t.find("Tomas NEEDS HELP") != std::string::npos && t.find("Kai") != std::string::npos);
    // H: a tap only asks; held for a second and a half it goes, once
    a.stayAwake();
    page.open();
    CHECK(page.isOpen() && page.wantsHelpKey());
    while (a.asking()) a.key(hx::K_BACK);
    page.helpDown(now), turn(300), page.helpUp(), turn(100);
    CHECK(a.asking() && !count(r, "^H"));
    a.key(hx::K_BACK);
    turn(20000);
    CHECK(!a.asking() && !count(r, "^H"));
    now = (now + 2) & ~1u; // pressed and looked at in the same even millisecond: the odd stamp is ahead of the clock
    page.helpDown(now), page.tick(now), turn(0), page.helpUp(), turn(5000);
    CHECK(!count(r, "^H"));
    while (a.asking()) a.key(hx::K_BACK);
    page.helpDown(now), page.key('s'), turn(2000), page.helpUp(); // another key meanwhile: a slip
    CHECK(!count(r, "^H"));
    page.key(hx::K_BACK);
    a.stayAwake();
    page.helpDown(now);
    for (int i = 0; i < 40; i++) turn(100);
    page.helpUp();
    CHECK(count(r, "^H") == 1);
    turn(4000);
    CHECK(c.setStatus(ST_OK, err, sizeof(err)));
    // held while the team's message limit is reached: a call for help doesn't wait for it
    turn(61000);
    for (int i = 0; i < 30 && c.setStatus(i % 2 ? ST_OK : ST_MOVE, err, sizeof(err)); i++) turn(3100);
    a.stayAwake(), page.open();
    const int before = count(r, "^H");
    page.helpDown(now);
    for (int i = 0; i < 17; i++) turn(100);
    page.helpUp(), page.close();
    CHECK(!page.isOpen() && count(r, "^H") == before + 1);
    for (int i = 0; i < 660; i++) turn(100);
    CHECK(count(r, "^H") > before + 1 && c.myStatus() == ST_HELP); // (the engine says it again while nobody answers)
    CHECK(c.setStatus(ST_OK, err, sizeof(err)));
    // the map: what is under a point goes back to the same point
    {
        hz::TeamMap m(r, hoptics::TileMap::second(), trails);
        hz::TeamMap::Look k;
        k.name = k.small = &lv_font_montserrat_14;
        m.create(lv_screen_active(), &a, 300, 200, k);
        for (double la : {0.0, 38.7, -60.0, 84.0, 89.9})
            for (double lo : {-179.9, -121.2, 0.0, 179.9}) {
                double x, y;
                m.centre(la, lo, 12);
                CHECK(m.at(150, 100, x, y) && fabs(y - lo) < 1e-6 && (la > 85 ? x > 85 : fabs(x - la) < 1e-6));
                m.zoom(3, 10, 10), m.pan(7, -9), m.zoom(-9), m.fit();
            }
        lv_obj_delete(m.obj());
        CHECK(!m.obj());
        m.pan(5, 5), m.redraw(), m.tick(now); // gone: nothing to touch
    }
    { // Reach's page: any keys at all, with packets coming and going under it, and names that are anything
        static hz::Reach re(r);
        static hz::ReachPage rp(r, a, re);
        while (a.asking()) a.key(hx::K_BACK);
        page.close(), a.stayAwake(), rp.open();
        CHECK(rp.isOpen() && !rp.openChat(12345));
        const uint32_t ks[] = {hx::K_UP, hx::K_DOWN, hx::K_LEFT, hx::K_RIGHT, hx::K_ENTER, hx::K_BACK, hx::K_TAB, hx::K_BKSP, 'i', 'u', 't', 'w', 'c', 'v', 'l', 'p', 'a', 'r', 'm', 'o', 'x', 'f', 'z', '.', 'e', '+', '-', 0x7F, 0xFF};
        int seen = 0;
        for (int i = 0; i < 5000; i++) {
            if (i % 40 == 0) { // [2 plain, attempt, time 4, key 6, text]: a direct message going out, then its copies coming back
                std::vector<uint8_t> f = {2, 0, 0, 1, 2, 3, 4, (uint8_t)(rand() % 3), 0, 0, 0, 0, 0};
                for (int k = 1 + rand() % 40; k > 0; k--) f.push_back((uint8_t)(1 + rand() % 255));
                re.onSent(f, (uint32_t)i + 1);
                for (int k = 0; k < 6; k++) {
                    std::vector<uint8_t> p = {2 << 2 | 1, (uint8_t)(0x40 | (k + 1))};
                    for (int h = 0; h <= k; h++) p.push_back((uint8_t)(rand() % 4)), p.push_back((uint8_t)h);
                    p.push_back(f[7]), p.push_back(0), p.resize(p.size() + 20, 7);
                    re.onHeard(p.data(), p.size(), rand() % 80 - 40);
                }
            }
            if (!rp.isOpen()) rp.open();
            seen += rp.isOpen();
            a.stayAwake(), rp.key(ks[rand() % 29]);
            now += (uint32_t)rand() % 300, re.poll(now), rp.tick(now), lv_timer_handler();
        }
        CHECK(seen > 4900 && !re.log().empty());
        rp.close();
        re.setServer("");
        page.open();
    }
    // Delete in the team log takes the line's marker away, on the second press only
    {
        page.close();
        page.open();
        const int had = c.markCount();
        in("Base", "^M q1z HAZ 38.5,-121.5 Washout");
        turn(100);
        CHECK(c.markCount() == had + 1 && c.markFor("Base", "q1z"));
        page.key('g'); // the newest line is the marker's
        page.key(hx::K_BKSP);
        CHECK(c.markFor("Base", "q1z") && page.isOpen()); // asked first
        page.key(hx::K_DOWN), page.key(hx::K_UP);
        page.key(hx::K_BKSP);
        CHECK(c.markFor("Base", "q1z")); // another key in between: asked again
        page.key(hx::K_BKSP);
        CHECK(!c.markFor("Base", "q1z") && c.markCount() == had);
        page.key(hx::K_BKSP); // a line with no marker: back to the map, as before
        CHECK(page.isOpen() && c.markCount() == had);
        in("Base", "^M q2z CP 38.5,-121.5");
        turn(100);
        page.key('k');
        page.key(hx::K_UP);
        for (int i = 0; i < 40 && c.markFor("Base", "q2z"); i++) { // found in the markers list too
            const int n = c.markCount();
            page.key(hx::K_BKSP);
            CHECK(c.markCount() == n);
            page.key(hx::K_DOWN);
            if (i == n) break;
        }
        CHECK(c.markFor("Base", "q2z"));
        page.close();
        page.open();
    }
    // anything at all, for a long while
    const char *say[] = {"^P 89.99999,179.99999 OK", "^P -90,-180 MOVE", "^P 0.00001,0.00001 S1", "^H - x", "^H 85.1,-179.9 far", "^R 7", "^A 7 OK", "^K ENRT Kai", "^K ACK Zero",
                         "^M abc CP 38.6,-121.2 #22D3EE red#", "^M abd HAZ -89.9,0.1", "^M abc DEL", "^L a|b|c|d|e|f|g", "^U 1/1 Z=zz", "^Q WATER -", "^Q HAZ 38.1,-121.1 look", "^S OUT gone", "^T NEED rope", "hello"};
    const uint32_t keys[] = {hx::K_UP, hx::K_DOWN, hx::K_LEFT, hx::K_RIGHT, hx::K_ENTER, hx::K_BACK, hx::K_TAB, hx::K_BKSP, '+', '-', 's', 'r', 'm', 'l', 'k', 'g', 'o', 'x', 'f', 'p', '1', '2', '5', 'A', '='};
    int opened = 0;
    for (int i = 0; i < 6000; i++) {
        char who[32];
        const int w = rand() % 60;
        if (w < 40) snprintf(who, sizeof(who), "Runner %d", w);
        else { int n = 1 + rand() % 30; for (int j = 0; j < n; j++) who[j] = (char)(1 + rand() % 255); who[n] = 0; }
        std::string s = say[rand() % 19];
        if (rand() % 5 == 0) s[(size_t)rand() % s.size()] = (char)rand();
        in(who, s.c_str());
        if (rand() % 20 == 0 && !page.isOpen()) page.open();
        opened += page.isOpen();
        a.stayAwake();
        const uint32_t k = keys[rand() % 25];
        if (a.asking()) a.key(hx::K_BACK); // (a random OK on "Leave?" would end the test)
        else if (page.isOpen()) page.key(k);
        if (rand() % 40 == 0) page.helpDown(now);
        if (rand() % 20 == 0) page.helpUp();
        if (i % 97 == 0) d.setKeys(!d.keysOn());
        if (d.keysOn()) d.key((hz::Dashboard::Key)(rand() % 14)), d.type((char)rand());
        d.pointTo(rand() % 1280, 60 + rand() % 660);
        if (rand() % 3 == 0) d.mouseButton(rand() % 2);
        if (rand() % 50 == 0) d.mouseCancel();
        if (rand() % 6 == 0) d.mouseWheel(rand() % 5 - 2);
        if (d.pageShown() != 6) d.openTeamForTest(); // (P_TEAM)
        turn((uint32_t)rand() % 400);
        if (i == 3000) d.setSdr(true, 915.0, 2400000), d.setSdr(false, 0, 0); // the TV's layout built again under it
    }
    CHECK(opened > 1000 && c.on());
    CHECK(c.runnerCount() <= hx::Chasqui::kRunners && c.markCount() <= hx::Chasqui::kMarks);
    c.leave();
    turn(1100);
    CHECK(!page.isOpen() && d.teamTextForTest().find("Not on a Chasqui team") != std::string::npos);
    printf(fails ? "team pages: %d FAILED\n" : "team pages: ok\n", fails);
    fflush(stdout);
    _Exit(fails != 0); // the screens are singletons, never taken down
}
