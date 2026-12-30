// The start-up splash's pictures: every one, at any time, good or not, drawn without a fault; and the firmware's splash
// file changed only when it's laid out as the stock one. MIT licence.
#include "zero_splash.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <set>
#include <vector>
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
using Pic = std::vector<uint16_t>;
static Pic frame(int w, float t, float bar) { Pic p(hz::kSplashW * hz::kSplashH); hz::splashFrame(w, t, bar, p.data()); return p; }
static std::vector<uint8_t> file()
{
    std::vector<uint8_t> f = {'S', 'P', 'L', 'A', 'S', 'H', ' ', 'A', 'S', 'M', 0, 0, 0x10, 0, 0, 2, 0, 0x36, 0};
    for (int r = 0; r < 320; r++) {
        for (int c : {0x10, 0, r ? 1 : 0, r ? 0x54 : 0x55, 1}) f.push_back((uint8_t)c);
        if (!r) f.push_back(0x2C);
        f.insert(f.end(), 340, 0xEE);
    }
    for (int c : {0x10, 0, 0, 1, 0, 0x29}) f.push_back((uint8_t)c);
    return f;
}
int main()
{
    std::set<Pic> ends;
    for (int w = 0; w < hz::kSplashes; w++) {
        for (float t = 0; t < 12; t += .13f) frame(w, t, t / 9);
        CHECK(frame(w, 1, .1f) != frame(w, 3, .1f)); // it moves
        CHECK(frame(w, 5, .1f) != frame(w, 5, .9f)); // and so does the bar
        ends.insert(frame(w, hz::kSplashDone, 1));
    }
    CHECK(ends.size() == (size_t)hz::kSplashes);
    const float inf = std::numeric_limits<float>::infinity();
    for (int w : {-1, 0, 1, 2, 3, 4, 1 << 30})
        for (float t : {-1.f, 1e30f, inf, -inf, std::nanf("")})
            for (float b : {-5.f, 7.f, inf, std::nanf("")}) frame(w, t, b);

    const auto good = file();
    auto f = good;
    CHECK(hz::splashPowerOn(f.data(), f.size()));
    Pic still(hz::kSplashW * hz::kSplashH);
    hz::splashStill(still.data());
    size_t p = 19;
    CHECK(!memcmp(f.data(), good.data(), p)); // the set-up is untouched
    for (int r = 0; r < 320; r++) {
        const size_t head = r ? 5 : 6;
        CHECK(!memcmp(&f[p], &good[p], head));
        p += head;
        for (int c = 0; c < 170; c++, p += 2) CHECK((f[p] << 8 | f[p + 1]) == still[c * 320 + 319 - r]);
    }
    CHECK(f.size() == good.size() && !memcmp(&f[p], &good[p], f.size() - p));

    Pic mine(hz::kSplashW * hz::kSplashH); // a picture of your own, in the same places
    for (size_t i = 0; i < mine.size(); i++) mine[i] = (uint16_t)(i * 31);
    auto own = good;
    CHECK(hz::splashPowerOn(own.data(), own.size(), mine.data()));
    CHECK((own[25] << 8 | own[26]) == mine[319] && (own[27] << 8 | own[28]) == mine[320 + 319]);
    CHECK(!memcmp(own.data(), good.data(), 25));

    const auto refused = [](std::vector<uint8_t> b) { const auto was = b; return !hz::splashPowerOn(b.data(), b.size()) && b == was; };
    CHECK(!hz::splashPowerOn(nullptr, 0));
    for (size_t n : {(size_t)0, (size_t)9, (size_t)10, (size_t)24, good.size() / 2, good.size() - 7}) CHECK(refused({good.begin(), good.begin() + n}));
    f = good, f[0] = 'X'; CHECK(refused(f));
    f = good, f[19 + 6 + 340 + 200 * 345 + 3] = 0; CHECK(refused(f)); // one row of another length
    f = good, f[19 + 5] = 0x2A; CHECK(refused(f));                    // no pixels command
    CHECK(refused(std::vector<uint8_t>(200000, 0x10)));
    puts("splash: ok");
}
