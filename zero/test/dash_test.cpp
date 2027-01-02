// Dashboard: packet-log lines read back at start, including junk, never read out of bounds. MIT licence.
#include "zero_dash.h"
#include "zero_model.h"
#include <cstdio>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>
#include <poll.h>
#include <cstring>
#include <algorithm>
#include <climits>
#include <random>
#include <set>
#include <string>
static void writeNoise(const char *dir, uint32_t t, const int16_t *v, int n, size_t extra = 0) {
    mkdir(dir, 0700);
    std::string p = std::string(dir) + "/noise.bin";
    FILE *f = fopen(p.c_str(), "wb");
    fwrite(&t, 4, 1, f);
    fwrite(v, 2, (size_t)n, f);
    for (size_t i = 0; i < extra; i++) fputc(0x41, f);
    fclose(f);
}

extern "C" {
void ed25519_create_keypair(unsigned char *pub, unsigned char *priv, const unsigned char *seed);
void ed25519_sign(unsigned char *sig, const unsigned char *msg, size_t len, const unsigned char *pub, const unsigned char *priv);
}
int main() {
    int nf = 0;
    { // the noise history across a restart: an hour off is 12 empty readings, the site check never sees them
        const int16_t v[3] = {-100, -101, -99};
        writeNoise("/tmp/hz-noise-test", (uint32_t)time(nullptr) - 3600, v, 3);
        hz::ZeroModel nm("/tmp/hz-noise-test");
        int16_t tl[288], h[288];
        const int a = nm.noiseTimeline(tl, 288), b = nm.noiseHistory(h, 288);
        if (a != 15 || tl[0] != -100 || tl[2] != -99 || tl[3] != 0 || tl[14] != 0 || b != 3 || h[2] != -99) { printf("noise timeline %d %d\n", a, b); nf++; }
        int16_t two[2];
        if (nm.noiseHistory(two, 2) != 2 || two[0] != -101 || two[1] != -99) { printf("noise: not the newest readings\n"); nf++; }
        writeNoise("/tmp/hz-noise-test", (uint32_t)time(nullptr) - 90000, v, 3); // over a day off: fresh
        hz::ZeroModel nm2("/tmp/hz-noise-test");
        if (nm2.noiseTimeline(tl, 288) != 0) { printf("noise: a day-old history kept\n"); nf++; }
        int16_t big[300];
        for (int i = 0; i < 300; i++) big[i] = (int16_t)(i % 3 ? -90 : 32767); // too many, and out-of-range values
        writeNoise("/tmp/hz-noise-test", (uint32_t)time(nullptr) - 300 * 500, big, 288, 1); // odd size: ignored
        hz::ZeroModel nm3("/tmp/hz-noise-test");
        if (nm3.noiseTimeline(tl, 288) != 0) { printf("noise: an odd-sized file read\n"); nf++; }
        writeNoise("/tmp/hz-noise-test", (uint32_t)time(nullptr) - 300 * 200, big, 288);
        hz::ZeroModel nm4("/tmp/hz-noise-test");
        const int c = nm4.noiseTimeline(tl, 288);
        int bad = 0;
        for (int i = 0; i < c; i++) bad += tl[i] != 0 && (tl[i] > -20 || tl[i] < -150);
        if (c > 288 || bad) { printf("noise: %d readings, %d out of range\n", c, bad); nf++; }
    }
    hz::ZeroModel m("/tmp/hz-dash-test");
    hz::Dashboard d(m);
    int fails = nf;
    const char *good = "{\"t\":1796400000,\"via\":\"cap\",\"type\":\"ADVERT\",\"hops\":2,\"hs\":1,\"path\":\"a17c\",\"rssi\":-90,\"snr\":5.25,\"name\":\"Folsom\"}";
    fails += !d.logLine(good, strlen(good), 0);
    const char *bad[] = {"", "{", "{\"t\":", "{\"t\":-5,\"type\":\"X\"}", "{\"t\":1e99,\"type\":\"ADVERT\"}", "{\"t\":1,\"type\":\"", "\"t\":1,\"type\":\"A\",\"path\":\"zzzzzzz\",\"hs\":99",
                         "{\"t\":5,\"type\":\"A\",\"rssi\":-99999999999999999999,\"snr\":99999999999999999999.5}"};
    for (const char *b : bad) d.logLine(b, strlen(b), 0);
    std::mt19937 rng(5);
    for (int i = 0; i < 100000; i++) {
        char b[300]; size_t n = rng() % sizeof(b);
        for (size_t k = 0; k < n; k++) b[k] = "{}\":,tpyehsadivn0123456789.-\\ADVERT"[rng() % 35];
        char *heap = (char *)malloc(n ? n : 1); memcpy(heap, b, n);
        d.logLine(heap, n, 0);
        free(heap);
    }
    // the screen itself, at 1080p, with notices from hostile names: an emoji cut, a 300-byte name, huge counts
    {
        lv_init();
        lv_display_t *disp = lv_display_create(1920, 1080);
        static uint16_t buf[1920 * 40];
        lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(disp, [](lv_display_t *dp, const lv_area_t *, uint8_t *) { lv_display_flush_ready(dp); });
        static std::string longName(300, 'x');
        int calls = 0;
        d.unread = [&calls](bool mt) {
            calls++;
            if (mt)
                return hz::Dashboard::Unread{4000000000u, "\xF0\x9F\x9F\xA6\xF0\x9F\x9F\xA6\xF0\x9F\x9F\xA6\xF0\x9F\x9F\xA6\xF0\x9F\x9F\xA6"};
            return hz::Dashboard::Unread{3, longName};
        };
        d.begin(disp, "/tmp/hz-dash-test");
        d.tick(5000);
        lv_timer_handler();
        fails += calls == 0; // the notices asked for the counts

        // Meshtastic labels: the hop count comes off the end, anything else is kept as the name
        struct K { const char *in, *key; int hops; };
        const K ks[] = {{"MT Roof 2h", "MT Roof", 2}, {"MT Roof", "MT Roof", 0}, {"MT Roof 12h", "MT Roof", 12},
                        {"MT Roof 1234h", "MT Roof 1234h", 0}, {"MT Roof xh", "MT Roof xh", 0}, {"MT 2h", "MT 2h", 0},
                        {"MT Roof h", "MT Roof h", 0}, {"Folsom 2h", "Folsom 2h", -9}, {"MT ", "MT ", 0}, {"", "", -9}}; // -9: not a Meshtastic label, left alone
        for (const K &k : ks) {
            int h = -9;
            const std::string got = hz::Dashboard::nodeKey(k.in, &h);
            if (got != k.key || h != k.hops) {
                printf("nodeKey(\"%s\") = \"%s\" %d\n", k.in, got.c_str(), h);
                fails++;
            }
        }

        // hostile names in the log, then every page driven by keys, the pointer, clicks and the wheel
        const std::string names[] = {std::string(300, 'y'), "\xF0\x9F\x9F", "MT \xF0\x9F\x9F\xA6 99h", "MT  ", "MT 9999999999h",
                                     "a\"b\\c", "Roof", "MT Roof 2h", "MT Roof"};
        for (int i = 0; i < 900; i++) { // past the 800 nodes that keep a signal ring
            char line[600];
            const std::string nm = i < 9 ? names[i] : "N" + std::to_string(i);
            snprintf(line, sizeof(line), "{\"t\":%u,\"via\":\"%s\",\"type\":\"ADVERT\",\"hops\":%d,\"path\":\"a1\",\"rssi\":%d,\"snr\":%d.5,\"name\":\"%s\"}",
                     (unsigned)time(nullptr) - 60 - i, i % 3 ? "cap" : "mt0", i % 70 - 3, -60 - i % 70, i % 30 - 15,
                     nm.find('"') == std::string::npos ? nm.c_str() : "q");
            d.logLine(line, strlen(line), 0);
        }
        d.setKeys(true);
        fails += !d.keysOn() || !d.focusedObj(); // keys on: something is highlighted
        int opened = 0, nodes = 0;
        d.openOnZero = [&opened](const uint8_t *) { opened++; };
        d.chatOnZero = [&opened, &d](const uint8_t *) { opened++; d.setKeys(true); };
        // the Messages page: hostile chats (control characters, broken UTF-8, very long text), more than it shows
        int reads = 0, msgPages = 0, insPages = 0, radioViews = 0, pktPages = 0;
        d.replyOnZero = [&opened, &d](const hx::ConvKey &) { opened++; d.setKeys(true); };
        d.chats = [](size_t max) {
            std::vector<hz::Dashboard::ChatItem> v;
            for (size_t i = 0; i < 40 && v.size() < max; i++) {
                hz::Dashboard::ChatItem c;
                c.key.dm = i % 2, c.key.channel = (uint8_t)i, c.key.key[0] = (uint8_t)i;
                c.title = i == 0 ? std::string(5000, 'T') : i == 1 ? "\x1b[31m\r\n#ff0000 \xF0\x9F" : "chat " + std::to_string(i);
                c.unread = (unsigned)(i % 3), c.last = 2000000000u - (uint32_t)i, c.mt = i % 4 == 0;
                v.push_back(c);
            }
            return v;
        };
        d.chatLines = [&reads](const hx::ConvKey &k, size_t max, bool read, std::vector<hz::Dashboard::ChatLine> &out) {
            out.clear();
            reads += read;
            for (size_t i = 0; i < 200 && out.size() < max; i++)
                out.push_back({i % 2 ? std::string(3000, '\x07') : "From \xE2\x82", std::string(k.channel % 2 ? 9000 : 3, 'x') + "\xF0\x9F\x98",
                               (uint32_t)i, i % 3 == 0});
            return k.channel != 7; // one chat that's gone
        };
        std::mt19937 r2(9);
        for (int i = 0; i < 6000; i++) {
            const unsigned what = r2() % 10;
            if (what < 6)
                d.key((hz::Dashboard::Key)(r2() % 11));
            else if (what == 6)
                d.pointTo((int)(r2() % 2200) - 100, (int)(r2() % 1300) - 100);
            else if (what == 7)
                d.mouseButton(r2() & 1);
            else if (what == 8)
                d.mouseWheel((int)(r2() % 9) - 4);
            else
                d.mouseMove((int)(r2() % 200000) - 100000, (int)(r2() % 200000) - 100000);
            if (!d.keysOn())
                d.setKeys(true);
            if (d.pageShown() < 0 || d.pageShown() > 8) // Deck, Nodes, Node, Messages, Insights, Packets, Team, Reach, the node map
                fails++;
            pktPages += d.pageShown() == 5;
            nodes += d.pageShown() == 2;
            msgPages += d.pageShown() == 3;
            insPages += d.pageShown() == 4;
            radioViews += d.pageShown() == 4 && d.insightsViewShown() == 1;
            if (i % 50 == 0) {
                d.tick(5000 + (uint32_t)i * 40);
                lv_timer_handler();
            }
        }
        // a walk with the keys alone from the Insights page: its view buttons are reachable (the Radio view shows) and
        // the charts are drawn and switched under it
        d.openInsightsForTest();
        for (int i = 0; i < 1500; i++) {
            const hz::Dashboard::Key ks[] = {hz::Dashboard::K_LEFT, hz::Dashboard::K_RIGHT, hz::Dashboard::K_UP,
                                             hz::Dashboard::K_DOWN, hz::Dashboard::K_OK,   hz::Dashboard::K_TAB};
            d.key(ks[r2() % 6]);
            pktPages += d.pageShown() == 5; // OK on a chart: its packets
            if (d.pageShown() != 4)
                d.openInsightsForTest();
            radioViews += d.pageShown() == 4 && d.insightsViewShown() == 1;
            if (i % 50 == 0) {
                d.tick(900000 + (uint32_t)i * 200);
                lv_timer_handler();
            }
        }
        for (const std::string &n : names) // every node page, from its key, hostile ones too
            d.openNodePage(n), d.tick(1), lv_timer_handler();
        d.openNodePage("nobody at all"), lv_timer_handler();
        d.openNodePage(""), lv_timer_handler();
        fails += nodes == 0;             // the random walk reached a node's page
        fails += msgPages == 0 || !reads; // and Messages, which read what it showed
        fails += insPages == 0;           // and Insights (its charts drawn from 900 hostile nodes)
        fails += radioViews == 0;         // and its Radio view
        fails += pktPages == 0;           // and the Packets page (OK on a chart, or a click on one)
        d.openMessages(1), lv_timer_handler();
        fails += d.pageShown() != 3;
        printf("dash walk: node pages %d, messages %d (reads %d), insights %d (radio view %d), packets %d, actions on the Zero %d\n",
               nodes, msgPages, reads, insPages, radioViews, pktPages, opened);
        // with nothing set by main, Team and Reach say so and take any key
        d.openReachForTest(), lv_timer_handler();
        if (d.pageShown() != 7 || d.reachTextForTest().find("isn't running") == std::string::npos) { printf("reach: no engine isn't said\n"); fails++; }
        for (int k = 0; k < 11; k++) {
            d.openReachForTest();
            d.key((hz::Dashboard::Key)k), d.mouseWheel(3), d.pointTo(500, 500), d.mouseButton(true), d.mouseButton(false);
        }
        // a list longer than its page scrolls under the arrows, down to its end and back up: Nodes, Messages, Packets
        d.setKeys(true);
        for (int which = 0; which < 3; which++) {
            if (which == 0) d.key(hz::Dashboard::K_PAGE2);
            else if (which == 1) d.openMessages();
            else d.openPackets(hz::Dashboard::PkFilter());
            lv_timer_handler();
            if (which == 2) // from Back down into the list
                d.key(hz::Dashboard::K_DOWN);
            int far = 0;
            for (int i = 0; i < 60; i++) {
                d.key(hz::Dashboard::K_DOWN);
                far = std::max(far, d.scrolledForTest().first);
            }
            for (int i = 0; i < 90 && d.scrolledForTest().first; i++)
                d.key(hz::Dashboard::K_UP);
            if (far < 20 || d.scrolledForTest().first) { printf("arrows: list %d scrolled to %d and back to %d\n", which, far, d.scrolledForTest().first); fails++; }
        }
        // the conversation: the wheel over it goes back to its oldest line and no further, and forward to the newest
        d.openMessages(), d.pointTo(1200, 600);
        for (int i = 0; i < 300; i++) d.mouseWheel(1);
        const int back = d.scrolledForTest().second;
        d.mouseWheel(4);
        if (back < 100 || back > 199 || d.scrolledForTest().second != back) { printf("messages: scrolled back %d, then %d\n", back, d.scrolledForTest().second); fails++; }
        for (int i = 0; i < 300; i++) d.mouseWheel(-1);
        if (d.scrolledForTest().second) { printf("messages: the newest lines out of reach\n"); fails++; }
        // Insights across a rebuilt layout (the SDR switched on and off: build() makes the new screen, then deletes
        // the old one with the old charts' objects): the charts keep their new objects and still draw
        d.openInsightsForTest();
        lv_timer_handler();
        fails += d.pageShown() != 4 || !d.insightsLiveForTest();
        d.setSdr(true, 915.0, 2400000);
        lv_timer_handler();
        fails += d.pageShown() != 4 || !d.insightsLiveForTest();
        d.setSdr(false, 0, 0);
        d.tick(5000 + 200000);
        lv_timer_handler();
        if (d.pageShown() != 4 || !d.insightsLiveForTest()) {
            printf("insights: the charts lost their objects in a rebuild\n");
            fails++;
        }
        // the Radio view across a rebuild too: it stays the view shown, all six charts keep live objects
        d.insightsViewForTest(1);
        lv_timer_handler();
        d.setSdr(true, 915.0, 2400000);
        lv_timer_handler();
        d.setSdr(false, 0, 0);
        d.tick(5000 + 400000);
        lv_timer_handler();
        if (d.insightsViewShown() != 1 || !d.insightsLiveForTest()) {
            printf("insights: the Radio view didn't survive a rebuild\n");
            fails++;
        }
        d.insightsViewForTest(0);
        lv_timer_handler();
        fails += d.insightsViewShown() != 0;

        // ---- every chart's parts open their packets ----
        if (d.packetsHeld() == 0) {
            printf("packets: nothing kept from the log\n");
            fails++;
        }
        for (int view = 0; view < 2; view++) {
            d.openInsightsForTest();
            d.insightsViewForTest(view);
            d.tick(5000 + 900000 + 100000 * (uint32_t)view); // the charts' data
            lv_refr_now(nullptr);                           // laid out and drawn: where their parts are is noted
            for (int which = view * 3; which < view * 3 + 3; which++) {
                int picked = 0, opened = 0;
                // a grid over the whole screen and past its edges: parts, gaps, other charts, outside
                for (int y = -40; y < 1120; y += 23)
                    for (int x = -40; x < 1960; x += 29) {
                        const hz::ins::Pick pk = d.insightsPickForTest(which, x, y);
                        if (pk.kind == hz::ins::Pick::NONE)
                            continue;
                        picked++;
                        if (picked % 40 == 1) { // now and then, the click itself: the page opens on that part
                            d.openInsightsForTest();
                            d.insightsViewForTest(view);
                            lv_refr_now(nullptr);
                            d.insightsClickForTest(which, x, y);
                            opened += d.pageShown() == 5;
                            lv_timer_handler();
                            d.openInsightsForTest();
                            d.insightsViewForTest(view);
                            lv_refr_now(nullptr);
                        }
                    }
                // (the radar: the test's nodes have no positions, so it has no marks to pick; ins_radar_test picks them)
                if (which != 3 && (!picked || !opened)) {
                    printf("packets: chart %d picks %d parts, opened %d\n", which, picked, opened);
                    fails++;
                }
                // OK from the keys (no point): all of the chart's packets
                d.insightsClickForTest(which, -1, -1);
                const auto &f = d.packetsFilterForTest();
                if (d.pageShown() != 5 || !f.node.empty() || !f.kind.empty() || f.t0 || f.hops != -2) {
                    printf("packets: chart %d's OK didn't open all its packets\n", which);
                    fails++;
                }
                // the same with the keys: OK goes into the chart, the arrows step over its parts, ESC lets go, and OK opens
                // the packets of the part it is on (the radar has none here: OK opens them all)
                d.openInsightsForTest(), d.insightsViewForTest(view), lv_refr_now(nullptr);
                d.focusForTest(which);
                d.key(hz::Dashboard::K_OK);
                if (which != 3) {
                    std::set<std::string> seen;
                    for (int k = 0; k < 60; k++) {
                        seen.insert(d.insPartForTest());
                        d.key(k % 6 < 3 ? hz::Dashboard::K_DOWN : k % 6 == 3 ? hz::Dashboard::K_LEFT : k % 6 == 4 ? hz::Dashboard::K_RIGHT : hz::Dashboard::K_UP);
                    }
                    const std::string part = d.insPartForTest();
                    d.key(hz::Dashboard::K_BACK);
                    const bool out = d.pageShown() == 4 && d.insPartForTest().empty();
                    d.key(hz::Dashboard::K_OK), d.key(hz::Dashboard::K_RIGHT), d.key(hz::Dashboard::K_OK);
                    const auto &g = d.packetsFilterForTest();
                    if (seen.size() < (which == 5 ? 2u : 3u) || part.empty() || !out || d.pageShown() != 5 ||
                        (g.node.empty() && g.nodeNot.empty() && g.carrier.empty() && g.kind.empty() && !g.t0 && g.hops == -2 && which)) {
                        printf("keys in chart %d: %zu parts, out %d, page %d\n", which, seen.size(), out, d.pageShown());
                        fails++;
                    }
                } else if (d.pageShown() != 5) {
                    printf("keys: OK on a chart with no parts opened nothing\n");
                    fails++;
                }
                // the page itself: paged, wheeled, keyed through, with every packet opened in turn
                for (int k = 0; k < 40; k++) {
                    d.key(k % 3 == 0 ? hz::Dashboard::K_PGDN : k % 3 == 1 ? hz::Dashboard::K_DOWN : hz::Dashboard::K_OK);
                    d.mouseWheel(k % 2 ? 7 : -9);
                    if (d.pageShown() != 5)
                        break;
                }
                lv_timer_handler();
            }
        }
    }
    // ---- the packet store and its filters ----
    {
        hz::ZeroModel m3("/tmp/hz-dash-test3");
        hz::Dashboard d3(m3);
        const unsigned now = (unsigned)time(nullptr);
        char l[400];
        auto line = [&](unsigned t, const char *type, const char *route, int hops, const char *path, const char *name) {
            snprintf(l, sizeof l, "{\"t\":%u,\"via\":\"cap\",\"type\":\"%s\",\"route\":\"%s\",\"hops\":%d,\"hs\":1,"
                     "\"path\":\"%s\",\"rssi\":-90,\"snr\":2.5,\"len\":40,\"hash\":\"0011223344556677\",\"key\":\"aabbccddeeff\","
                     "\"name\":\"%s\",\"lat\":38.5,\"lon\":-121.4}",
                     t, type, route, hops, path, name);
            d3.logLine(l, strlen(l), 0);
        };
        line(now - 3000, "ADVERT", "flood", 0, "", "Alpha");          // heard direct
        line(now - 2000, "ADVERT", "flood", 1, "a1", "Beta");         // through an unnamed repeater
        line(now - 1000, "TEXT", "direct", 2, "a1b2", "Gamma");       // routed: how many repeaters isn't known
        line(now - 500, "POSITION", "flood", 0, "", "MT Roof 2h");    // Meshtastic, two hops by its label
        line(now - 3 * 86400, "ADVERT", "flood", 0, "", "Old");        // three days old: not kept
        line(now + 9 * 3600, "ADVERT", "flood", 0, "", "Ahead");       // past the clock: not kept
        line(now - 100, "ADVERT", "flood", 1, "zz", "Bad path");       // a path that isn't hex: kept, no path
        auto count = [&](const hz::Dashboard::PkFilter &f) { return d3.packetsMatching(f, 100).size(); };
        hz::Dashboard::PkFilter f;
        struct Case {
            const char *what;
            size_t got, want;
        };
        std::vector<Case> cs;
        cs.push_back({"all", count(f), 5});
        f = {}, f.node = "Alpha";
        cs.push_back({"one node", count(f), 1});
        f = {}, f.node = "MT Roof";
        cs.push_back({"a Meshtastic node by its key", count(f), 1});
        f = {}, f.nodeNot = {"Alpha", "Beta"}, f.proto = 0;
        cs.push_back({"the quieter nodes (MeshCore)", count(f), 2});
        f = {}, f.carrier = "Direct";
        cs.push_back({"heard direct (MeshCore only)", count(f), 1});
        f = {}, f.carrier = "Hash a1";
        cs.push_back({"through hash a1", count(f), 1});
        f = {}, f.carrier = "Other repeaters", f.carrierNot = {"Hash zz"};
        cs.push_back({"other repeaters", count(f), 1});
        f = {}, f.hops = -1;
        cs.push_back({"path not known (routed)", count(f), 1});
        f = {}, f.hops = 2;
        cs.push_back({"two or more (Meshtastic's label)", count(f), 1});
        f = {}, f.proto = 1;
        cs.push_back({"Meshtastic", count(f), 1});
        f = {}, f.kind = "Adverts";
        cs.push_back({"adverts", count(f), 3});
        f = {}, f.kind = "Other", f.kindNot = {"Adverts", "Direct messages"};
        cs.push_back({"other kinds", count(f), 1});
        f = {}, f.t0 = now - 2500, f.t1 = now - 600;
        cs.push_back({"an hour's span", count(f), 2});
        for (const Case &c : cs)
            if (c.got != c.want) {
                printf("packets: %s: %zu, want %zu\n", c.what, c.got, c.want);
                fails++;
            }
        // what one packet kept from its log line
        {
            f = {}, f.node = "Beta";
            const auto v = d3.packetsMatching(f, 10);
            if (v.size() != 1 || v[0]->pathLen != 1 || v[0]->path[0] != 0xa1 || v[0]->lastHop != "a1" || !v[0]->hasHash ||
                v[0]->hash[7] != 0x77 || !v[0]->hasKey || v[0]->fromKey[0] != 0xaa || !v[0]->hasPos || v[0]->lat != 38500000 ||
                v[0]->len != 40 || v[0]->snr4 != 10 || v[0]->via != "cap") {
                printf("packets: a log line's fields not kept\n");
                fails++;
            }
        }
        // a live packet keeps its bytes (at most 256 of them)
        {
            hx::Packet pk;
            pk.time = now - 10;
            snprintf(pk.from, sizeof pk.from, "Live");
            std::vector<uint8_t> raw(1000, 0x11);
            d3.onPacket(pk, "cap", "ADVERT", raw.data(), raw.size());
            f = {}, f.node = "Live";
            const auto v = d3.packetsMatching(f, 10);
            if (v.size() != 1 || v[0]->raw.size() != 256) {
                printf("packets: a live packet's bytes not kept (or not capped)\n");
                fails++;
            }
        }
        // the cap: the oldest go first, and a seq that left never finds another packet
        {
            for (size_t i = 0; i < hz::Dashboard::kPkMax + 50; i++)
                line(now - 7000 + (unsigned)(i % 3000), "ACK", "flood", 0, "", "Flood");
            const size_t held = d3.packetsHeld();
            f = {};
            const auto v = d3.packetsMatching(f, 1);
            if (held != hz::Dashboard::kPkMax || d3.packetBySeq(1) != nullptr || v.empty() || d3.packetBySeq(v[0]->seq) != v[0] ||
                d3.packetBySeq(~0ull) != nullptr || d3.packetBySeq(0) != nullptr) {
                printf("packets: the cap or the seq lookup is wrong (%zu held)\n", held);
                fails++;
            }
        }
        // a MeshCore packet taken apart: an advert flooded through two repeaters, with a position and a name
        {
            std::vector<uint8_t> b = {0x11, 0x02, 0xa1, 0xb2};
            for (int i = 0; i < 32; i++)
                b.push_back((uint8_t)(0x40 + i)); // the sender's key
            const uint32_t at = 1765000000;
            for (int i = 0; i < 4; i++)
                b.push_back((uint8_t)(at >> (8 * i)));
            for (int i = 0; i < 64; i++)
                b.push_back(0x5a); // signature
            b.push_back(0x92); // repeater, position, name
            const int32_t la = 38500000, lo = -121400000;
            for (int i = 0; i < 4; i++)
                b.push_back((uint8_t)((uint32_t)la >> (8 * i)));
            for (int i = 0; i < 4; i++)
                b.push_back((uint8_t)((uint32_t)lo >> (8 * i)));
            for (const char *c = "Roof\x07Top"; *c; c++)
                b.push_back((uint8_t)*c);
            std::map<std::string, std::string> got;
            for (const auto &kv : hz::Dashboard::decodeRaw(b.data(), b.size()))
                got[kv.first] = kv.second;
            if (got["Header"].find("flood, ADVERT, version 1") == std::string::npos || got["Path"] != "2 hops, 1-byte hashes" ||
                got["Hops"] != "a1 > b2" || got["Sender key"].rfind("4041424344454647", 0) != 0 ||
                got["Flags"].find("repeater, position, name") == std::string::npos || got["Position"] != "38.50000, -121.40000" ||
                got["Name"] != "RoofTop") {
                printf("packets: an advert's bytes taken apart wrong\n");
                for (const auto &kv : got)
                    printf("  %s: %s\n", kv.first.c_str(), kv.second.c_str());
                fails++;
            }
            // cut short at every length: says so, never reads past the end (ASan watches)
            for (size_t n = 0; n <= b.size(); n++) {
                std::vector<uint8_t> cut(b.begin(), b.begin() + (long)n); // its own buffer: a read past n is caught
                (void)hz::Dashboard::decodeRaw(cut.data(), cut.size());
            }
        }
        // hostile bytes: every header, path length and size, random and huge
        {
            std::mt19937 rr(77);
            for (int i = 0; i < 30000; i++) {
                std::vector<uint8_t> b(rr() % 300);
                for (auto &x : b)
                    x = (uint8_t)rr();
                if (!b.empty() && i % 3 == 0)
                    b[0] = (uint8_t)(i % 256);
                if (b.size() > 1 && i % 5 == 0)
                    b[1] = (uint8_t)(i % 256);
                (void)hz::Dashboard::decodeRaw(b.data(), b.size());
                const std::string h = hz::Dashboard::hexDump(b.data(), b.size(), (size_t)(rr() % 20));
                if (h.size() > 16 * 52 + 64) {
                    printf("packets: a hex dump past its lines\n");
                    fails++;
                    break;
                }
            }
            if (!hz::Dashboard::decodeRaw(nullptr, 9).empty() || !hz::Dashboard::hexDump(nullptr, 9, 9).empty()) {
                printf("packets: no bytes still decoded\n");
                fails++;
            }
        }
    }
    // whose signal: a flood's signal is the last repeater's, not the sender's. Heard direct, the sender's own
    {
        hz::ZeroModel m2("/tmp/hz-dash-test2");
        hz::Dashboard d2(m2);
        const unsigned now = (unsigned)time(nullptr);
        char l[400];
        snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"ADVERT\",\"hops\":3,\"hs\":2,\"path\":\"a1b2c3d494d1\",\"rssi\":-41,\"snr\":11,\"name\":\"Far\"}", now - 100);
        d2.logLine(l, strlen(l), 0);
        snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"ADVERT\",\"hops\":0,\"rssi\":-97,\"snr\":-2,\"name\":\"Near\"}", now - 90);
        d2.logLine(l, strlen(l), 0);
        snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"GROUP_TEXT\",\"hops\":2,\"hs\":2,\"path\":\"0f5a94d1\",\"rssi\":-40,\"snr\":10}", now - 80);
        d2.logLine(l, strlen(l), 0);
        snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"ADVERT\",\"hops\":1,\"hs\":2,\"path\":\"94d1\",\"rssi\":-39,\"snr\":9,\"name\":\"Far\"}", now - 7 * 86400);
        d2.logLine(l, strlen(l), 0); // a week old: none of the 24 h numbers
        snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"TRACE\",\"hops\":2,\"hs\":2,\"path\":\"28309999\",\"rssi\":-60,\"snr\":3}", now - 70);
        d2.logLine(l, strlen(l), 0); // a TRACE's path is SNRs, not hashes: no repeater "9999"
        if (d2.seen("9999", true).found) { printf("a TRACE's SNRs taken for a repeater's hash\n"); fails++; }
        const auto far = d2.seen("Far"), near = d2.seen("Near"), hop = d2.seen("94d1", true), stale = d2.seen("a1b2", true);
        if (!far.found || far.lastRssi != 0 || far.own24 != 1) { printf("relayed: the sender got the repeater's signal (%d)\n", far.lastRssi); fails++; }
        if (!near.found || near.lastRssi != -97) { printf("direct: the sender's own signal missing\n"); fails++; }
        if (!hop.found || hop.relay24 != 2 || hop.lastRssi != -40) { printf("relays by hash: %u, %d\n", hop.relay24, hop.lastRssi); fails++; }
        if (stale.found) { printf("a hash not last on the path was credited\n"); fails++; }
        // hostile paths: odd lengths, not hex, a hash size the path doesn't fit, huge hop counts
        const char *paths[] = {"9", "zz", "94d", "94d1ff", "\xF0\x9F\x9F", "", "0000000000000000000000000000000000"};
        for (const char *p : paths)
            for (int hs = 0; hs <= 4; hs++) {
                snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"TEXT\",\"hops\":%d,\"hs\":%d,\"path\":\"%s\",\"rssi\":-50,\"snr\":1}", now - 5, hs * 7, hs, p);
                d2.logLine(l, strlen(l), 0);
            }
    }
    // the busiest last hops: a new one takes the quietest one's place, and the node's total stays right
    {
        hz::ZeroModel m2("/tmp/hz-dash-test2");
        hz::Dashboard d2(m2);
        const unsigned now = (unsigned)time(nullptr);
        char l[300];
        auto via = [&](int hop, int times) {
            for (int i = 0; i < times; i++) {
                snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"ADVERT\",\"hops\":1,\"hs\":1,\"path\":\"%02x\",\"rssi\":-90,\"snr\":1,\"name\":\"N\"}", now - 50, hop);
                d2.logLine(l, strlen(l), 0);
            }
        };
        for (int h = 1; h <= 8; h++) via(h, h == 3 ? 2 : 10);
        via(0x99, 40);
        uint32_t total = 0, late = 0;
        for (const auto &v : d2.nodeForTest("N").via) total += v.second, late += v.first == "99" ? v.second : 0;
        if (d2.nodeForTest("N").via.size() != 8 || total != 112 || late != 42) { printf("last hops: %u in all, the late one %u\n", total, late); fails++; }
    }
    // a day's quiet: nodes, repeaters and their signal histories make room, the node whose page is open stays
    {
        static hz::ZeroModel m2("/tmp/hz-dash-test2");
        static hz::Dashboard d2(m2); // (static: its pointer goes on being read)
        lv_display_t *disp = lv_display_create(1280, 720);
        static uint16_t buf[1280 * 40];
        lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(disp, [](lv_display_t *dp, const lv_area_t *, uint8_t *) { lv_display_flush_ready(dp); });
        d2.begin(disp, "/tmp/hz-dash-test2");
        const unsigned now = (unsigned)time(nullptr);
        char l[300];
        auto fill = [&](const char *pre, unsigned t) {
            for (int i = 0; i < 3500; i++) {
                snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"ADVERT\",\"hops\":%d,\"hs\":2,\"path\":\"%s\",\"rssi\":-90,\"snr\":1,\"name\":\"%s%d\"}", t, i % 3 ? 0 : 1, i % 3 ? "" : (std::to_string(1000 + i)).c_str(), pre, i);
                d2.logLine(l, strlen(l), 0);
            }
        };
        fill("Old", now);
        const size_t held = d2.nodesHeld(), rings = d2.ringsHeld();
        d2.openNodePage("Old7");
        d2.dropQuiet(now + 3600);
        const size_t kept = d2.nodesHeld();
        d2.dropQuiet(now + 90000);
        const size_t after = d2.nodesHeld(), ringsAfter = d2.ringsHeld();
        d2.tick(5000), lv_timer_handler();
        fill("New", now);
        if (held != 3000 || rings != 800 || kept != 3000 || after != 1 || ringsAfter != 1 || !d2.seen("Old7").found || !d2.seen("New5").found || d2.nodesHeld() != 3000 || d2.ringsHeld() != 800) {
            printf("quiet nodes: %zu held, %zu after an hour, %zu after a day (%zu rings), then %zu\n", held, kept, after, ringsAfter, d2.nodesHeld());
            fails++;
        }
        d2.key(hz::Dashboard::K_PAGE2), d2.tick(9000), lv_timer_handler();
    }
    // Reach: hostile reports and names, a path as long as they come, no position, a layout rebuilt under it, the chosen
    // packet dropping out of the log
    {
        static uint32_t tick = 1000;
        lv_tick_set_cb([] { return tick; });
        (void)!system("rm -rf /tmp/hz-dash-reach; mkdir -p /tmp/hz-dash-reach");
        FILE *py = fopen("/tmp/hz-dash-reach/helper.py", "w");
        fputs("import sys\n"
              "o = sys.stdout.buffer\n"
              "o.write(b'P\\t4\\t1\\n')\n"
              "for i in range(400):\n"
              "    o.write(b'R\\t%012X\\t#ff0000 Obs\\x1b[31m\\xf0\\x9f %d\\tX\\t%f\\t%f\\t%d\\t%s\\n' % (i, i, 38 + i % 7 * 10, -121 + i % 5 * 60, i % 90 - 45, b','.join(b'%02X' % (1 + (i + k) % 63) for k in range(i % 64))))\n"
              "for i in range(1, 64): o.write(b'H\\t%02X\\t0\\t3\\t%s\\t%f\\t%f\\tAA\\n' % (i, b'\\xe2\\x80\\xae' + b'W' * 200, 89.9 - i, 179.9))\n"
              "o.write(b'R\\tnot hex\\n\\xff\\xfe\\t\\nH\\tzz\\t1\\n')\n", py);
        fclose(py);
        static hz::ZeroModel mr("/tmp/hz-dash-reach");
        mr.addLink("cap", "tcp:127.0.0.1:1");
        for (int i = 1; i < 64; i++) { // the repeaters whose codes the paths carry, named by anyone
            uint8_t f[1 + 32 + 3 + 64 + 32 + 16] = {0x8A, (uint8_t)i};
            f[33] = 2, f[35] = 0xFF;
            const std::string nm = i % 2 ? "\xF0\x9F\x9F#ff0000 \x07" + std::to_string(i) : std::string(31, 'W');
            memcpy(f + 100, nm.data(), std::min<size_t>(32, nm.size()));
            const int32_t la = i % 5 ? 38000000 + i * 20000 : INT32_MIN, lo = -121000000 - i * 15000;
            memcpy(f + 136, &la, 4), memcpy(f + 140, &lo, 4);
            mr.injectFrame(0, f, sizeof(f));
        }
        static hz::Reach r(mr);
        r.helper = "/tmp/hz-dash-reach/helper.py";
        static hz::Dashboard dr(mr);
        dr.reach = &r;
        lv_display_t *disp = lv_display_create(1280, 720), *was = lv_display_get_default();
        static uint16_t buf[1280 * 40];
        lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(disp, [](lv_display_t *dp, const lv_area_t *, uint8_t *) { lv_display_flush_ready(dp); });
        dr.begin(disp, "/tmp/hz-dash-reach");
        fails += lv_display_get_default() != was;
        auto turn = [&](uint32_t ms) { tick += ms, r.poll(tick), dr.tick(tick), lv_timer_handler(); };
        auto has = [&](const char *t) { return dr.reachTextForTest().find(t) != std::string::npos; };
        auto want = [&](const char *t, const char *what) { if (!has(t)) { printf("reach: %s: \"%s\" isn't in\n%s\n", what, t, dr.reachTextForTest().c_str()); fails++; } };
        dr.openReachForTest(), turn(500);
        want("Nothing sent yet", "an empty log"), want("No server is set", "no server");
        // an advert goes out and comes back through 63 repeaters (and by junk)
        r.onSent({7, 1}, 0);
        std::vector<uint8_t> raw = {0x11, 63};
        for (int i = 1; i < 64; i++) raw.push_back((uint8_t)i);
        uint8_t pub[32], priv[64], sig[64], msg[38] = {};
        const uint8_t seed[32] = {7};
        ed25519_create_keypair(pub, priv, seed), mr.keyForTest(pub);
        memcpy(msg, pub, 32), msg[36] = 0x81, msg[37] = 'Z';
        ed25519_sign(sig, msg, sizeof(msg), pub, priv);
        raw.insert(raw.end(), msg, msg + 36), raw.insert(raw.end(), sig, sig + 64), raw.insert(raw.end(), msg + 36, msg + 38);
        for (size_t n = 0; n <= raw.size(); n++) r.onHeard(raw.data(), n, -90);
        turn(400);
        want("63 repeaters", "a path of 63"), want("position isn't known", "no position");
        if (dr.reachMapForTest()->stops() != 63) { printf("reach: %d stops\n", dr.reachMapForTest()->stops()); fails++; }
        mr.selfForTest(38680000, -121180000, 0);
        r.setServer("a.example"), turn(400);
        for (int i = 0; i < 100 && (r.asking() || !r.log().front().asked); i++) { // the helper's answer, in its own time
            poll(nullptr, 0, 100);
            turn(200);
        }
        turn(400);
        if (r.log().front().info.reports.size() < 100 || dr.reachMapForTest()->shown().watchers.size() < 100) { printf("reach: %zu reports taken, \"%s\"\n", r.log().front().info.reports.size(), r.log().front().error.c_str()); fails++; }
        dr.setKeys(true);
        lv_obj_t *map = dr.reachMapForTest()->obj();
        lv_area_t a;
        lv_obj_get_coords(map, &a);
        std::mt19937 rr(21);
        int onStops = 0;
        for (int i = 0; i < 5000; i++) {
            const unsigned what = rr() % 12;
            if (what < 7) dr.key((hz::Dashboard::Key)(rr() % 9));
            else if (what == 7) dr.pointTo((int)(rr() % 1280), 60 + (int)(rr() % 660));
            else if (what == 8) dr.mouseButton(rr() & 1);
            else if (what == 9) dr.mouseWheel((int)(rr() % 9) - 4);
            else if (what == 10 && i % 7 == 0) { // another advert, so another time and signature: the last one's bytes would be the last one again
                memcpy(msg + 32, &i, 4), ed25519_sign(sig, msg, sizeof(msg), pub, priv);
                memcpy(&raw[raw.size() - 102], msg, 36), memcpy(&raw[raw.size() - 66], sig, 64);
                r.onSent({7, 1}, 0), r.onHeard(raw.data(), raw.size(), (int)(rr() % 60) - 30);
            }
            else if (what == 11 && i % 400 < 30) r.startTest(), r.stopTest(); // (no radio: it can't start)
            if (!dr.keysOn()) dr.setKeys(true);
            if (dr.pageShown() != 7) dr.openReachForTest();
            if (dr.focusedObj() && lv_obj_has_state(dr.focusedObj(), LV_STATE_DISABLED)) { printf("keys: on a disabled button\n"); fails++; break; }
            onStops += dr.reachMapForTest()->selected() >= 0;
            if (i % 9 == 0) turn(rr() % 300);
            if (i % 1000 == 500) dr.setSdr(true, 915.0, 2400000), turn(100), dr.setSdr(false, 0, 0); // built again while it shows
        }
        if (!onStops) { printf("reach: no stop was ever chosen\n"); fails++; }
        dr.openReachForTest(), dr.reachTestForTest(false), turn(100);
        // the oldest one chosen, then pushed out of the log: the newest takes its place
        dr.reachPickForTest(r.log().back().no), turn(400);
        for (int i = 0; i < 70; i++) r.onSent({7, 1}, 0);
        turn(400);
        want("NOBODY YET", "the chosen one left the log"), want("1-5 of 60", "the log's rows");
        for (int i = 0; i < 90 && dr.scrolledForTest().first < 55; i++) dr.key(hz::Dashboard::K_PGDN);
        want("56-60 of 60", "the log's end");
        dr.reachTestForTest(true), turn(100);
        want("one flood advert", "the test, before it starts");
        lv_tick_set_cb(nullptr);
    }
    // the Insights page's data: hostile counts and names, checked against what the charts are promised
    {
        namespace ins = hz::ins;
        hz::ZeroModel m3("/tmp/hz-dash-test3");
        m3.addLink("cap", "tcp:127.0.0.1:1"); // never polled: frames are fed straight in
        // two repeater contacts (as a radio announces them): "SelfRep" (key ab..) and "Hill" (key cd..)
        auto contact = [&m3](uint8_t k, const char *name) {
            uint8_t f[1 + 32 + 3 + 64 + 32 + 16] = {0x8A};
            memset(f + 1, k, 32);
            f[33] = 2, f[35] = 0xFF; // a repeater, no path
            memcpy(f + 100, name, strlen(name));
            m3.injectFrame(0, f, sizeof(f));
        };
        contact(0xAB, "SelfRep");
        contact(0xCD, "Hill");
        hz::Dashboard d3(m3);
        const uint32_t now = (uint32_t)time(nullptr), nowH = now / 3600;
        // checks every promise the builders make; total: the packets the flow must carry (0: don't check)
        auto check = [&](const char *what, uint64_t total) {
            const ins::Flow f = d3.insightsFlow();
            int bad = 0;
            bad += f.senders.size() > (size_t)ins::kFlowSenders || f.carriers.size() > (size_t)ins::kFlowCarriers;
            uint64_t sum = 0;
            std::set<std::pair<int, int>> pairs;
            for (const auto &l : f.links) {
                bad += l.from < 0 || l.to < 0 || (size_t)l.from >= f.senders.size() || (size_t)l.to >= f.carriers.size();
                bad += !l.packets || !pairs.insert({l.from, l.to}).second; // no empty or repeated link
                if (l.from >= 0 && l.to >= 0 && (size_t)l.from < f.senders.size() && (size_t)l.to < f.carriers.size())
                    bad += f.senders[(size_t)l.from] == f.carriers[(size_t)l.to]; // nobody carries their own packets
                sum += l.packets;
            }
            for (const auto &n : f.senders)
                bad += n.rfind("MT ", 0) == 0; // Meshtastic carries no route
            if (total)
                bad += sum != total;
            const ins::Heat h = d3.insightsHeat(now);
            bad += h.rows.size() > (size_t)ins::kHeatRows || h.nowHour < 0 || h.nowHour > 23;
            for (size_t i = 1; i < h.rows.size(); i++) { // the busiest first
                uint64_t a = 0, b = 0;
                for (int k = 0; k < 24; k++)
                    a += h.rows[i - 1].hours[(size_t)k], b += h.rows[i].hours[(size_t)k];
                bad += a < b;
            }
            const auto q = d3.insightsQuality(now);
            bad += q.size() > (size_t)ins::kQPoints;
            for (const auto &p : q)
                bad += p.rssi == 0 || p.rssi < -200 || p.rssi > 50 || p.snr4 < -160 || p.snr4 > 160 || p.hops < -1 || p.hops > 3;
            if (bad) {
                printf("insights %s: %d broken (%zu senders, %zu carriers, %zu links, %llu of %llu packets)\n", what, bad,
                       f.senders.size(), f.carriers.size(), f.links.size(), (unsigned long long)sum, (unsigned long long)total);
                fails++;
            }
            return f;
        };
        { // nothing heard: empty, not a crash
            const ins::Flow f = check("empty", 0);
            if (!f.senders.empty() || !f.carriers.empty() || !f.links.empty() || !d3.insightsHeat(now).rows.empty() ||
                !d3.insightsQuality(now).empty()) { printf("insights: data from nothing\n"); fails++; }
        }
        { // a repeater heard through its own hash: another repeater shares it, so the hash is named, not the sender
            auto &rp = d3.nodeForTest("SelfRep");
            rp.direct = 2, rp.via = {{"abab", 5}};
            auto &sn = d3.nodeForTest("Sender");
            sn.via = {{"abab", 3}, {"cdcd", 4}};
            const ins::Flow f = check("own hash", 14);
            auto carrier = [&f](const std::string &from, const std::string &to) {
                uint32_t n = 0;
                for (const auto &l : f.links)
                    if (f.senders[(size_t)l.from] == from && f.carriers[(size_t)l.to] == to)
                        n += l.packets;
                return n;
            };
            if (carrier("SelfRep", "Hash abab") != 5 || carrier("Sender", "SelfRep") != 3 || carrier("Sender", "Hill") != 4 ||
                carrier("SelfRep", "Direct") != 2 || f.carriers.back() != "Direct") {
                printf("insights: a repeater's own packets put on itself\n");
                fails++;
            }
        }
        { // 500 MeshCore nodes, each with 8 last hops (40 hashes in all), and Meshtastic ones: merged, totals kept
            uint64_t total = 14;
            for (int i = 0; i < 500; i++) {
                auto &n = d3.nodeForTest("N" + std::to_string(i));
                n.direct = (uint32_t)i % 7;
                n.via.clear();
                for (int k = 0; k < 8; k++) {
                    char hsh[8];
                    snprintf(hsh, sizeof(hsh), "%02x", (i + k * 5) % 40);
                    n.via.push_back({hsh, (uint32_t)(i * 3 + k + 1)});
                    total += (uint64_t)(i * 3 + k + 1);
                }
                total += n.direct;
                // 24 h of hours: this hour, and an hour a day old (not counted)
                n.hHour[nowH % 24] = nowH, n.hOwn[nowH % 24] = (uint16_t)(i % 50), n.hRelay[nowH % 24] = 1;
                n.hHour[(nowH - 1) % 24] = nowH - 25, n.hOwn[(nowH - 1) % 24] = 9999;
                n.rssiSum = -90LL * (i + 1), n.rssiN = (uint32_t)i + 1, n.lastSnr4 = i % 400 - 200, n.hops = i % 70 - 3;
                n.count = (uint32_t)i;
                auto &mt = d3.nodeForTest("MT M" + std::to_string(i));
                mt.direct = 50, mt.via = {{"abab", 1000}}; // can't happen, but must stay out of the flow
                mt.hopHist = {1, 2, 3, 4};
            }
            const ins::Flow f = check("500 nodes", total);
            if (f.senders.size() != (size_t)ins::kFlowSenders || f.senders.back() != "Others" ||
                f.carriers.size() != (size_t)ins::kFlowCarriers ||
                std::find(f.carriers.begin(), f.carriers.end(), "Other repeaters") == f.carriers.end()) {
                printf("insights: 500 nodes not merged into Others\n");
                fails++;
            }
            const ins::Heat h = d3.insightsHeat(now);
            if (h.rows.size() != (size_t)ins::kHeatRows) { printf("insights: heat rows %zu\n", h.rows.size()); fails++; }
            for (const auto &r : h.rows) { // [23] is this hour's bucket; the day-old one is left out
                const auto &n = d3.nodeForTest(r.name);
                if (r.hours[23] != (uint32_t)n.hOwn[nowH % 24] + n.hRelay[nowH % 24] || r.hours[22] != 0) {
                    printf("insights: %s's hours %u %u\n", r.name.c_str(), r.hours[23], r.hours[22]);
                    fails++;
                }
            }
            if (d3.insightsQuality(now).size() != (size_t)ins::kQPoints) { printf("insights: quality not cut to the busiest\n"); fails++; }
        }
        { // huge numbers: counts near 2^32, sums near the int64 limits, a signal with no packets
            for (int i = 0; i < 20; i++) {
                auto &n = d3.nodeForTest("Huge" + std::to_string(i));
                n.direct = UINT32_MAX;
                n.via.clear();
                for (int k = 0; k < 8; k++)
                    n.via.push_back({std::string(1, (char)('A' + k)), UINT32_MAX});
                n.rssiSum = i % 2 ? INT64_MAX : INT64_MIN, n.rssiN = i % 3 ? 1 : UINT32_MAX;
                n.lastSnr4 = i % 2 ? INT32_MAX : INT32_MIN, n.hops = INT32_MAX;
                n.hHour[nowH % 24] = nowH, n.hOwn[nowH % 24] = 0xFFFF, n.hRelay[nowH % 24] = 0xFFFF;
            }
            auto &z = d3.nodeForTest("NoSignal");
            z.rssiSum = -5000, z.rssiN = 0; // a sum with no count: never divided
            auto &zero = d3.nodeForTest("ZeroAvg");
            zero.rssiSum = 3, zero.rssiN = 7; // averages to 0: unknown, not drawn
            auto &quiet = d3.nodeForTest("QuietToday"); // a big all-time count, nothing in 24 h: the smallest bubble
            quiet.count = 4000000000u, quiet.rssiSum = -100, quiet.rssiN = 1;
            check("huge", 0);
            for (const auto &p : d3.insightsQuality(now))
                if (p.name == "QuietToday" && p.packets != 0) { printf("insights: an all-time count sized a bubble\n"); fails++; }
            for (const auto &p : d3.insightsQuality(now))
                if (p.name == "NoSignal" || p.name == "ZeroAvg") { printf("insights: %s placed\n", p.name.c_str()); fails++; }
        }
        { // the hop colour: a repeater that passes floods on to us was heard straight, so it's direct (0), whether no
          // packet of its own was heard (hops -1) or its latest advert came the long way round (hops 3); a node whose
          // latest packet came through two repeaters stays 2
            hz::Dashboard d6(m3);
            auto &hill = d6.nodeForTest("Hill");
            hill.relayed = 5, hill.rssiSum = -450, hill.rssiN = 5, hill.lastSnr4 = 12;
            hill.hHour[nowH % 24] = nowH, hill.hRelay[nowH % 24] = 5;
            auto &self = d6.nodeForTest("SelfRep");
            self.hops = 3, self.relayed = 2, self.rssiSum = -180, self.rssiN = 2;
            auto &mixed = d6.nodeForTest("Mixed");
            mixed.hops = 2, mixed.rssiSum = -100, mixed.rssiN = 1;
            int hillHops = -9, mixedHops = -9, selfHops = -9;
            bool hillRep = false;
            for (const auto &p : d6.insightsQuality(now)) {
                if (p.name == "Hill")
                    hillHops = p.hops, hillRep = p.repeater;
                if (p.name == "Mixed")
                    mixedHops = p.hops;
                if (p.name == "SelfRep")
                    selfHops = p.hops;
            }
            if (hillHops != 0 || !hillRep || selfHops != 0 || mixedHops != 2) {
                printf("insights: hops %d (repeater %d), %d, %d\n", hillHops, hillRep, selfHops, mixedHops);
                fails++;
            }
        }
        { // names from the air that pass for the flow's own labels: a repeater called "Direct", a node called "Others"
            contact(0xEF, "Direct");
            hz::Dashboard d4(m3);
            d4.nodeForTest("Spoofed").via = {{"efef", 6}};
            d4.nodeForTest("Others").direct = 1;
            // the same words dressed up: the chart drops control characters and end spaces, so these would read the same
            d4.nodeForTest(" direct\x07").direct = 1;
            d4.nodeForTest("OTHER repeaters").direct = 1;
            d4.nodeForTest("Hash ab").direct = 1;
            d4.nodeForTest("Hashtag Hill").direct = 1; // a real name: left alone
            const ins::Flow f = d4.insightsFlow();
            uint32_t asDirect = 0;
            for (const auto &l : f.links)
                if (f.carriers[(size_t)l.to] == "Direct")
                    asDirect += l.packets;
            const bool quoted = std::find(f.senders.begin(), f.senders.end(), "\"Others\"") != f.senders.end();
            const int nQuoted = (int)std::count_if(f.senders.begin(), f.senders.end(), [](const std::string &n) { return n[0] == '"'; });
            const bool plain = std::find(f.senders.begin(), f.senders.end(), "Hashtag Hill") != f.senders.end();
            if (asDirect != 5 || std::find(f.carriers.begin(), f.carriers.end(), "Hash efef") == f.carriers.end() || !quoted ||
                nQuoted != 4 || !plain) {
                printf("insights: a name passed for a flow label (%u direct)\n", asDirect);
                fails++;
            }
        }
        { // thousands of different last-hop hashes (hostile): only the busiest are looked up, every packet still counted
            hz::Dashboard d5(m3);
            uint64_t total = 0;
            for (int i = 0; i < 3000; i++) {
                auto &n = d5.nodeForTest("H" + std::to_string(i));
                for (int k = 0; k < 8; k++) {
                    char hsh[8];
                    snprintf(hsh, sizeof(hsh), "%06x", (unsigned)(i * 8 + k) * 2654435761u & 0xFFFFFF);
                    n.via.push_back({hsh, 1});
                    total++;
                }
            }
            d5.nodeForTest("Busy").via = {{"cdcd", 500}};
            total += 500;
            const ins::Flow f = d5.insightsFlow();
            uint64_t sum = 0;
            for (const auto &l : f.links)
                sum += l.packets;
            if (sum != total || std::find(f.carriers.begin(), f.carriers.end(), "Hill") == f.carriers.end()) {
                printf("insights: many hashes: %llu of %llu packets, Hill %s\n", (unsigned long long)sum,
                       (unsigned long long)total, std::find(f.carriers.begin(), f.carriers.end(), "Hill") == f.carriers.end() ? "missing" : "named");
                fails++;
            }
        }
    }
    // the Radio view's data: positions, packet mix and gauges, traffic by hops
    {
        namespace ins = hz::ins;
        hz::ZeroModel m7("/tmp/hz-dash-test7");
        m7.addLink("cap", "tcp:127.0.0.1:1");
        // a contact as the radio announces it, with a position (degrees * 1e6) and a type
        auto contact = [&m7](uint32_t k, const char *name, int32_t lat, int32_t lon, uint8_t type) {
            uint8_t f[1 + 32 + 3 + 64 + 32 + 16] = {0x8A};
            for (int i = 0; i < 32; i++)
                f[1 + i] = (uint8_t)(k >> (8 * (i % 4)));
            f[33] = type, f[35] = 0xFF;
            memcpy(f + 100, name, std::min<size_t>(31, strlen(name)));
            memcpy(f + 136, &lat, 4);
            memcpy(f + 140, &lon, 4);
            m7.injectFrame(0, f, sizeof(f));
        };
        hz::Dashboard d7(m7);
        const uint32_t now = (uint32_t)time(nullptr), nowH = now / 3600;
        auto heard = [&](const std::string &key, uint16_t n) { // heard n times this hour
            auto &nd = d7.nodeForTest(key);
            nd.name = key;
            nd.hHour[nowH % 24] = nowH, nd.hOwn[nowH % 24] = n;
        };
        // no position of our own: nothing can be placed, and the radar says so
        if (d7.insightsRadar(now).haveSelf) { printf("radar: a position of our own from nothing\n"); fails++; }
        // hostile positions of our own: off the Earth, never used
        for (auto ll : {std::pair<int32_t, int32_t>{INT32_MIN, INT32_MAX}, {90000001, 0}, {0, -180000001}}) {
            m7.selfForTest(ll.first, ll.second, 0);
            if (d7.insightsRadar(now).haveSelf) { printf("radar: our position %d,%d taken\n", ll.first, ll.second); fails++; }
        }
        m7.selfForTest(38680000, -121180000, 0x0badf00d);
        contact(1, "Hill", 38700000, -121100000, 2);
        contact(2, "NoPos", 0, 0, 1);                      // no position: left out
        contact(3, "Mars", INT32_MIN, INT32_MAX, 1);       // off the Earth: left out
        contact(4, "Quiet", 38690000, -121150000, 1);      // not heard in 24 h: left out
        heard("Hill", 9), heard("NoPos", 50), heard("Mars", 50);
        d7.nodeForTest("Quiet").name = "Quiet";
        // our own Meshtastic node, listed before the radio said which one is ours, and another Meshtastic node
        hz::MtNodeInfo me, other;
        me.num = 0x0badf00e, me.longName = "Me", me.hasPos = true, me.lat = 38680000, me.lon = -121180000;
        other.num = 0x22222222, other.longName = "Dave", other.hasPos = true, other.lat = 38620000, other.lon = -121300000;
        m7.mtNodeForTest(me), m7.mtNodeForTest(other);
        m7.selfForTest(38680000, -121180000, 0x0badf00e);
        heard("MT Me", 70), heard("MT Dave", 3);
        {
            const ins::Radar r = d7.insightsRadar(now);
            std::set<std::string> got;
            for (const auto &n : r.nodes)
                got.insert(n.name);
            // and the others heard in 24 h counted for "not shown": NoPos (no position) and Mars (off the Earth); not
            // our own Meshtastic node, not Quiet (not heard)
            if (r.extraNotShown != 2) { printf("radar: %u counted as not shown, want 2\n", r.extraNotShown); fails++; }
            if (!r.haveSelf || got != std::set<std::string>{"Hill", "MT Dave"}) {
                printf("radar: self %d, %zu nodes (%s...)\n", r.haveSelf, r.nodes.size(), r.nodes.empty() ? "" : r.nodes[0].name.c_str());
                fails++;
            }
            for (const auto &n : r.nodes)
                if (n.name == "Hill" && (!n.repeater || n.packets != 9)) { printf("radar: Hill as %d, %u\n", n.repeater, n.packets); fails++; }
        }
        // 500 placed nodes: a bounded list, busiest first
        for (uint32_t i = 0; i < 500; i++) {
            const std::string nm = "P" + std::to_string(i);
            contact(1000 + i, nm.c_str(), 38000000 + (int32_t)i * 1000, -121000000 - (int32_t)i * 1000, i % 2 ? 2 : 1);
            heard(nm, (uint16_t)(1 + i % 300));
        }
        {
            const ins::Radar r = d7.insightsRadar(now);
            bool sorted = true;
            for (size_t i = 1; i < r.nodes.size(); i++)
                sorted &= r.nodes[i - 1].packets >= r.nodes[i].packets;
            if (r.nodes.size() > (size_t)ins::kRadarNodes * 4 || r.nodes.size() < (size_t)ins::kRadarNodes || !sorted) {
                printf("radar: %zu nodes, sorted %d\n", r.nodes.size(), sorted);
                fails++;
            }
            // 504 heard (the 500, Hill, Dave, NoPos, Mars): the ones not handed over are all counted, so the chart's
            // "N not shown" plus what it draws is every node heard
            if ((uint64_t)r.extraNotShown + r.nodes.size() != 504) {
                printf("radar: %u not handed over + %zu handed, want 504\n", r.extraNotShown, r.nodes.size());
                fails++;
            }
        }

        // packet mix: hostile and long type names, more kinds than slices, the total kept in Other. REQ and RESP are one
        // slice ("Requests, replies": 420 + 480), the busiest
        hz::Dashboard d8(m7);
        char l[600];
        uint64_t total = 0;
        const char *kinds[] = {"ADVERT", "TEXT", "GROUP_TEXT", "ACK", "PATH", "TRACE", "REQ", "RESP", "GROUP_DATA", "MULTIPART"};
        for (int i = 0; i < 60; i++) {
            for (int k = 0; k < 10; k++)
                for (int j = 0; j <= k; j++) {
                    snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"%s\",\"hops\":%d,\"path\":\"a1\",\"rssi\":-90,\"snr\":1}",
                             now - (uint32_t)i * 300, kinds[k], j % 4);
                    total += d8.logLine(l, strlen(l), 0);
                }
        }
        const std::string longType(300, 'Q');
        for (int i = 0; i < 80; i++) { // past the 40 kinds the dashboard names: still counted
            snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"%s%d\",\"hops\":0,\"rssi\":-90,\"snr\":1}", now - 60, i ? "K" : longType.c_str(), i);
            total += d8.logLine(l, strlen(l), 0);
        }
        snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"TELEMETRY\",\"hops\":0,\"rssi\":-90,\"snr\":1,\"name\":\"MT Roof 2h\"}", now - 30);
        total += d8.logLine(l, strlen(l), 0);
        snprintf(l, sizeof(l), "{\"t\":%u,\"type\":\"ADVERT\",\"hops\":1,\"rssi\":-90,\"snr\":1}", now - 2 * 86400); // too old
        d8.logLine(l, strlen(l), 0);
        {
            const ins::Mix m = d8.insightsMix(now);
            uint64_t sum = 0;
            for (const auto &sl : m.slices)
                sum += sl.packets;
            bool other = false;
            for (const auto &sl : m.slices)
                other |= sl.name == "Other";
            if (m.slices.size() > (size_t)ins::kMixSlices || sum != total || !other || m.slices[0].name != "Requests, replies" ||
                m.windowS < 4 * 3600 || m.windowS > 86400 || m.gauges.size() != 3 || m.gauges.size() > (size_t)ins::kGauges) {
                printf("mix: %zu slices, %llu of %llu packets, first %s, window %llu s, %zu gauges\n", m.slices.size(),
                       (unsigned long long)sum, (unsigned long long)total, m.slices.empty() ? "-" : m.slices[0].name.c_str(),
                       (unsigned long long)m.windowS, m.gauges.size());
                fails++;
            }
            // no stats from the radio yet: transmit time, noise and receive time aren't known, and say so
            if (m.gauges[0].have || m.gauges[1].have || m.gauges[2].have || m.gauges[2].label != "Time receiving") {
                printf("mix: gauges known %d %d %d with no stats\n", m.gauges[0].have, m.gauges[1].have, m.gauges[2].have);
                fails++;
            }
        }
        // the transmit- and receive-time gauges from the counters: 36 s and 270 s in 30 min = 2.0 % and 15.0 %
        d8.insightsAirSample(now - 1800, 100000, 7000);
        for (int k = 1; k <= 30; k++)
            d8.insightsAirSample(now - 1800 + (uint32_t)k * 60, 100000 + (uint32_t)k * 1200, 7000 + (uint32_t)k * 9000);
        {
            const ins::Mix mx = d8.insightsMix(now);
            const ins::Gauge &g = mx.gauges[0], &rx = mx.gauges[2];
            if (!g.have || g.value10 != 20 || g.lo10 != 0 || g.hi10 < g.value10 || g.mark10 != 20) {
                printf("mix: transmit time %d (%d..%d, mark %d)\n", g.value10, g.lo10, g.hi10, g.mark10);
                fails++;
            }
            if (!rx.have || rx.value10 != 150 || rx.hi10 < rx.value10 || rx.mark10 != 150 ||
                rx.note != "last 30 min, packets only" || g.note != "last 30 min, from the radio's counter") {
                printf("mix: receive time %d (mark %d) \"%s\"\n", rx.value10, rx.mark10, rx.note.c_str());
                fails++;
            }
        }
        { // firmware that doesn't report receive time: the gauge says so rather than show a number
            hz::Dashboard dn(m7);
            for (int k = 0; k <= 12; k++)
                dn.insightsAirSample(now - 720 + (uint32_t)k * 60, 1000 + (uint32_t)k * 100);
            const ins::Mix mx = dn.insightsMix(now);
            if (!mx.gauges[0].have || mx.gauges[2].have || mx.gauges[2].haveMark ||
                mx.gauges[2].note != "this radio's firmware doesn't report it") {
                printf("mix: receive time with none reported: %d \"%s\"\n", mx.gauges[2].have, mx.gauges[2].note.c_str());
                fails++;
            }
        }
        d8.insightsAirSample(now + 60, 5); // the radio restarted: its counter is back near 0
        if (d8.insightsMix(now + 60).gauges[0].have) { printf("mix: a restarted counter read as a negative hour\n"); fails++; }
        d8.insightsAirSample(now + 120, UINT32_MAX - 1); // huge, then a clock that went back: no overflow, starts again
        d8.insightsAirSample(now + 700, UINT32_MAX);
        d8.insightsAirSample(1, 10);
        (void)d8.insightsMix(now);
        // a clock set forward (the time first coming from the network): not one long stretch of a tiny share
        d8.insightsAirSample(now, 1000);
        d8.insightsAirSample(now + 60, 2000);
        d8.insightsAirSample(now + 100000, 3000);
        if (d8.insightsMix(now + 100000).gauges[0].have) { printf("mix: a clock jump read as an hour of readings\n"); fails++; }
        { // a counter that jumps by more than the time that passed (another radio plugged in): the readings start again,
          // never a share over 100 %
            hz::Dashboard dj(m7);
            for (int k = 0; k <= 12; k++)
                dj.insightsAirSample(now - 720 + (uint32_t)k * 60, 1000 + (uint32_t)k * 600, 500 + (uint32_t)k * 600);
            const ins::Mix before = dj.insightsMix(now);
            dj.insightsAirSample(now + 60, 5000000, 4000000); // a minute later, over an hour's worth of seconds more
            const ins::Mix after = dj.insightsMix(now + 60);
            if (!before.gauges[0].have || before.gauges[0].value10 != 10 || after.gauges[0].have || after.gauges[2].have) {
                printf("mix: a jumped counter: before %d %d, after %d %d\n", before.gauges[0].have, before.gauges[0].value10,
                       after.gauges[0].have, after.gauges[2].have);
                fails++;
            }
        }

        // the traffic card's note: exactly the packets the chart holds, over the span it really covers
        {
            const ins::Traffic t = d8.insightsTraffic(now);
            uint64_t sum = 0;
            int first = -1;
            for (int k = 0; k < 24; k++) {
                const uint64_t h = (uint64_t)t.direct[(size_t)k] + t.one[(size_t)k] + t.more[(size_t)k];
                sum += h;
                if (h && first < 0)
                    first = k;
            }
            // the span from the first hour with packets to now, as the mix words it
            char want[64];
            const uint32_t w = (uint32_t)(23 - first) * 3600 + now % 3600;
            if (w < 3600)
                snprintf(want, sizeof want, "%llu packets with a known path, last %u min", (unsigned long long)sum, std::max<uint32_t>(1, w / 60));
            else
                snprintf(want, sizeof want, "%llu packets with a known path, last %u h", (unsigned long long)sum, (w + 1799) / 3600);
            ins::Traffic none, thisHour, day, huge;
            thisHour.one[23] = 7;
            day.direct[0] = 1, day.more[23] = 2;
            huge.direct.fill(UINT32_MAX), huge.one.fill(UINT32_MAX), huge.more.fill(UINT32_MAX); // 72 x 2^32: 64 bits
            const uint32_t at = now / 3600 * 3600 + 1500; // 25 minutes into an hour
            if (!sum || hz::Dashboard::insightsTrafficNote(t, now) != want ||
                hz::Dashboard::insightsTrafficNote(none, at) != "nothing heard yet" ||
                hz::Dashboard::insightsTrafficNote(thisHour, at) != "7 packets with a known path, last 25 min" ||
                hz::Dashboard::insightsTrafficNote(thisHour, at - 1500) != "7 packets with a known path, last 1 min" ||
                hz::Dashboard::insightsTrafficNote(day, at) != "3 packets with a known path, last 23 h" ||
                hz::Dashboard::insightsTrafficNote(day, at + 1800) != "3 packets with a known path, last 24 h" ||
                hz::Dashboard::insightsTrafficNote(huge, at) != "309237645240 packets with a known path, last 23 h") {
                printf("traffic note: \"%s\" (want \"%s\"), \"%s\"\n", hz::Dashboard::insightsTrafficNote(t, now).c_str(), want,
                       hz::Dashboard::insightsTrafficNote(day, at).c_str());
                fails++;
            }
        }
        // traffic: hourly by how packets came, aged like the hours; the counts match what was sent
        {
            const ins::Traffic t = d8.insightsTraffic(now);
            uint64_t d = 0, one = 0, more = 0;
            for (int k = 0; k < 24; k++)
                d += t.direct[(size_t)k], one += t.one[(size_t)k], more += t.more[(size_t)k];
            // the log lines above: hops j % 4 for j = 0..k, 55 lines an interval; 80 + 1 heard direct (the
            // Meshtastic one says 2h: through two); the 2-day-old one aged out
            uint64_t wd = 0, w1 = 0, wm = 0;
            for (int k = 0; k < 10; k++)
                for (int j = 0; j <= k; j++)
                    (j % 4 == 0 ? wd : j % 4 == 1 ? w1 : wm) += 60;
            wd += 80, wm += 1;
            if (d != wd || one != w1 || more != wm || t.nowHour < 0 || t.nowHour > 23) {
                printf("traffic: %llu/%llu/%llu, want %llu/%llu/%llu\n", (unsigned long long)d, (unsigned long long)one,
                       (unsigned long long)more, (unsigned long long)wd, (unsigned long long)w1, (unsigned long long)wm);
                fails++;
            }
            if (t.direct[23] == 0) { printf("traffic: this hour isn't [23]\n"); fails++; }
        }
        { // a log line dated days ahead (damaged, or written while the clock was wrong) isn't counted, and doesn't
          // take its hour slot from the real packets: one heard now, in the same slot (10 days on is the same hour of
          // the day), is still counted, in this hour's column
            hz::Dashboard df(m7);
            const uint32_t now = (uint32_t)time(nullptr);
            char lf[160];
            snprintf(lf, sizeof lf, "{\"t\":%u,\"type\":\"ADVERT\",\"hops\":0,\"rssi\":-90,\"snr\":1}", now + 10 * 86400);
            df.logLine(lf, strlen(lf), 0);
            snprintf(lf, sizeof lf, "{\"t\":%u,\"type\":\"ADVERT\",\"hops\":0,\"rssi\":-90,\"snr\":1}", now);
            df.logLine(lf, strlen(lf), 0);
            const ins::Traffic t = df.insightsTraffic(now);
            uint64_t sum = 0;
            for (int k = 0; k < 24; k++)
                sum += (uint64_t)t.direct[(size_t)k] + t.one[(size_t)k] + t.more[(size_t)k];
            if (sum != 1 || t.direct[23] != 1) {
                printf("traffic: a line dated ahead took its slot (%llu counted, %u this hour)\n", (unsigned long long)sum,
                       t.direct[23]);
                fails++;
            }
        }
        { // no claim without its data: a gauge with no usual yet draws no mark and its note compares with nothing; with
          // a usual, the note says what the numbers show
            auto stats = [](hz::ZeroModel &m, int16_t nf) { m.statsForTest(nf, 5000); }; // as the radio's stats set them
            const uint32_t now = (uint32_t)time(nullptr);
            unlink("/tmp/hz-dash-test9/noise.bin");
            hz::ZeroModel m9("/tmp/hz-dash-test9");
            m9.addLink("cap", "tcp:127.0.0.1:1");
            stats(m9, -100);
            hz::Dashboard d9(m9);
            const ins::Mix a = d9.insightsMix(now);
            const ins::Gauge &tx = a.gauges[0], &nf = a.gauges[1], &rx = a.gauges[2];
            if (tx.have || tx.haveMark || !nf.have || nf.haveMark || nf.note.find("usual") != std::string::npos ||
                nf.markLabel != "usual: after 30 min" || rx.have || rx.haveMark || rx.note.find("usual") != std::string::npos) {
                printf("gauges with no usual: tx %d/%d, noise %d/%d \"%s\", receive %d \"%s\"\n", tx.have, tx.haveMark, nf.have,
                       nf.haveMark, nf.note.c_str(), rx.haveMark, rx.note.c_str());
                fails++;
            }
            int16_t usual[12];
            for (int16_t &u : usual)
                u = -112;
            writeNoise("/tmp/hz-dash-test10", now - 60, usual, 12);
            hz::ZeroModel m10("/tmp/hz-dash-test10");
            m10.addLink("cap", "tcp:127.0.0.1:1");
            stats(m10, -100);
            hz::Dashboard d10(m10);
            const ins::Gauge g = d10.insightsMix(now).gauges[1];
            if (!g.have || !g.haveMark || g.mark10 != -1120 || g.note.find("12 dB above your usual") != 0) {
                printf("noise with a usual: mark %d %d, \"%s\"\n", g.haveMark, g.mark10, g.note.c_str());
                fails++;
            }
            stats(m10, -111);
            if (d10.insightsMix(now).gauges[1].note.find("about your usual") != 0) {
                printf("noise at its usual: \"%s\"\n", d10.insightsMix(now).gauges[1].note.c_str());
                fails++;
            }
            // the traffic chart's noise line: the 24 h history (a reading every 5 minutes, newest last) averaged per
            // hour into the same hour slots as the packets. Three hours: -110 two hours ago, none an hour ago, -100
            // this hour; an hour with no reading is 0. Read at the end of this hour, so each hour's 12 readings land
            // whole in it
            int16_t hist[36];
            for (int i = 0; i < 36; i++)
                hist[i] = (int16_t)(i < 12 ? -110 : i < 24 ? 0 : -100);
            writeNoise("/tmp/hz-dash-test11", now - 60, hist, 36);
            hz::ZeroModel m11("/tmp/hz-dash-test11");
            hz::Dashboard d11(m11);
            const ins::Traffic tr = d11.insightsTraffic(now / 3600 * 3600 + 3599);
            bool restQuiet = true;
            for (int k = 0; k < 21; k++)
                restQuiet &= tr.noise[(size_t)k] == 0;
            if (tr.noise[23] != -100 || tr.noise[22] != 0 || tr.noise[21] != -110 || !restQuiet) {
                printf("traffic noise: %d %d %d (older ones quiet %d)\n", tr.noise[21], tr.noise[22], tr.noise[23], restQuiet);
                fails++;
            }
        }
    }
    printf(fails ? "%d FAILED\n" : "dash tests: ok\n", fails);
    return fails;
}
