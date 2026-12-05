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
    }
    printf(fails ? "%d FAILED\n" : "dash tests: ok\n", fails);
    return fails;
}
