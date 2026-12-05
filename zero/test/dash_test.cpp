// Dashboard: packet-log lines read back at start, including junk, never read out of bounds. MIT licence.
#include "zero_dash.h"
#include "zero_model.h"
#include <cstdio>
#include <cstring>
#include <random>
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
    printf(fails ? "%d FAILED\n" : "dash tests: ok\n", fails);
    return fails;
}
