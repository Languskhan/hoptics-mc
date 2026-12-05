// RTL-SDR waterfall: a tone lands in the right slice, the stick's DC spike is hidden, and any bytes at all give finite
// lines. No rtl_sdr or stick needed: the bytes are fed by hand.
#include "hx_sdr.h"
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)
int main()
{
    int fails = 0;
    hz::Sdr s;
    s.prepare(1024000);
    int lines = 0, peak = -1;
    bool finite = true;
    s.onLine = [&](const float *db, int n, float floor) {
        lines++;
        int best = 0;
        for (int i = 0; i < n; i++) {
            finite = finite && std::isfinite(db[i]);
            if (db[i] > db[best])
                best = i;
        }
        finite = finite && std::isfinite(floor);
        peak = best;
    };
    // a tone 128 kHz above the centre: slice 512 + 128000 / (1024000 / 1024) = 640
    const int rate = 1024000, total = rate / 2; // half a second
    std::vector<uint8_t> iq(2 * (size_t)total);
    for (int k = 0; k < total; k++) {
        const double ph = 2 * M_PI * 128000.0 * k / rate;
        iq[2 * k] = (uint8_t)lround(127.5 + 100 * cos(ph));
        iq[2 * k + 1] = (uint8_t)lround(127.5 + 100 * sin(ph));
    }
    for (size_t i = 0; i < iq.size(); i += 777) // in odd-sized pieces, as a pipe gives them
        s.feed(iq.data() + i, std::min<size_t>(777, iq.size() - i));
    CHECK(lines >= 4 && lines <= 6); // about ten a second
    CHECK(peak >= 638 && peak <= 642);
    // a DC offset only (the stick's spike): no peak at the centre after the fill-in
    {
        std::vector<uint8_t> dc(2 * 1024 * 400, 200);
        int center = -1;
        s.onLine = [&](const float *db, int, float) { center = db[512] > db[300] + 3 ? 1 : 0; };
        s.feed(dc.data(), dc.size());
        CHECK(center == 0);
    }
    // anything at all: finite numbers out
    s.onLine = [&](const float *db, int n, float floor) {
        for (int i = 0; i < n; i++)
            finite = finite && std::isfinite(db[i]);
        finite = finite && std::isfinite(floor);
    };
    std::mt19937 rng(9);
    std::vector<uint8_t> junk(1 << 20);
    for (auto &b : junk)
        b = (uint8_t)(rng() % 3 == 0 ? 0 : rng() % 3 == 0 ? 255 : rng());
    s.feed(junk.data(), junk.size());
    CHECK(finite);
    // out-of-range settings are refused
    CHECK(!s.start(5, 1024000, 40) && !s.start(910, 10, 40) && !s.start(910, 1024000, 99) && !s.start(NAN, 1024000, 40));
    printf(fails ? "%d FAILED\n" : "sdr tests: ok\n", fails);
    return fails;
}
