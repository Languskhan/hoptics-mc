// Dashboard: packet-log lines read back at start, including junk, never read out of bounds. MIT licence.
#include "zero_dash.h"
#include "zero_model.h"
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
int main() {
    hz::ZeroModel m("/tmp/hz-dash-test");
    hz::Dashboard d(m);
    int fails = 0;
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
            if (d.pageShown() < 0 || d.pageShown() > 2)
                fails++;
            nodes += d.pageShown() == 2;
            if (i % 50 == 0) {
                d.tick(5000 + (uint32_t)i * 40);
                lv_timer_handler();
            }
        }
        for (const std::string &n : names) // every node page, from its key, hostile ones too
            d.openNodePage(n), d.tick(1), lv_timer_handler();
        d.openNodePage("nobody at all"), lv_timer_handler();
        d.openNodePage(""), lv_timer_handler();
        fails += nodes == 0; // the random walk reached a node's page
        printf("dash walk: node pages %d, actions on the Zero %d\n", nodes, opened);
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
    printf(fails ? "%d FAILED\n" : "dash tests: ok\n", fails);
    return fails;
}
