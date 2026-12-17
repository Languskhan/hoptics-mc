// The city locator on a PC under ASan/UBSan: made-up places (a square with a hole, a place in two pieces, a CDP),
// files that lie about themselves (truncated, wrong counts, coordinates off the globe, extreme values that would
// overflow 32-bit sums, trailing bytes), the name steadying, and, when CITY_FILES points at a folder of real state
// files, every one of them loads and a few known points come out right.
#include "hx_city.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <string>
#include <vector>

static int fails = 0;
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                         \
            fails++;                                                                                                   \
        }                                                                                                              \
    } while (0)

namespace
{
using Ring = std::vector<std::pair<double, double>>; // (lat, lon) in degrees

void u8(std::vector<uint8_t> &b, unsigned v) { b.push_back((uint8_t)v); }
void u16(std::vector<uint8_t> &b, unsigned v) { b.push_back(v & 255), b.push_back((v >> 8) & 255); }
void i32(std::vector<uint8_t> &b, int32_t v)
{
    const uint32_t u = (uint32_t)v;
    for (int i = 0; i < 4; i++)
        b.push_back((u >> (8 * i)) & 255);
}
int32_t e6(double d) { return (int32_t)(d * 1e6 + (d < 0 ? -0.5 : 0.5)); }

void place(std::vector<uint8_t> &b, const char *name, int kind, const std::vector<Ring> &rings)
{
    double a = 1e9, c = 1e9, bb = -1e9, d = -1e9;
    for (auto &r : rings)
        for (auto &p : r)
            a = std::min(a, p.first), bb = std::max(bb, p.first), c = std::min(c, p.second), d = std::max(d, p.second);
    u8(b, kind);
    u8(b, strlen(name));
    b.insert(b.end(), name, name + strlen(name));
    i32(b, e6(a)), i32(b, e6(c)), i32(b, e6(bb)), i32(b, e6(d));
    u16(b, rings.size());
    for (auto &r : rings) {
        u16(b, r.size());
        for (auto &p : r)
            i32(b, e6(p.first)), i32(b, e6(p.second));
    }
}
std::vector<uint8_t> header(unsigned n)
{
    std::vector<uint8_t> b = {'W', 'C', 'T', 'Y', 1, 0};
    u16(b, n);
    return b;
}
Ring box(double la0, double lo0, double la1, double lo1) { return {{la0, lo0}, {la0, lo1}, {la1, lo1}, {la1, lo0}}; }

std::string at(double la, double lo)
{
    char b[64];
    return hxcity::lookup(e6(la), e6(lo), b, sizeof b) ? b : "";
}

// the made-up map: Donut (a square with a hole), Twin (two separate squares), Hamlet (a CDP inside Donut's hole)
std::vector<uint8_t> sample(void)
{
    auto b = header(3);
    place(b, "Donut", hxcity::City, {box(38, -121, 39, -120), box(38.4, -120.6, 38.6, -120.4)});
    place(b, "Twin", hxcity::City, {box(40, -122, 40.1, -121.9), box(40.5, -122, 40.6, -121.9)});
    place(b, "Hamlet", hxcity::Cdp, {box(38.45, -120.55, 38.55, -120.45)});
    return b;
}

void testSample(void)
{
    auto f = sample();
    CHECK(hxcity::load(f.data(), f.size()));
    CHECK(hxcity::count() == 3);
    CHECK(at(38.2, -120.8) == "Donut");
    CHECK(at(38.42, -120.58) == "");  // in the hole, outside Hamlet
    CHECK(at(38.5, -120.5) == "Hamlet"); // in the hole, inside Hamlet
    CHECK(at(40.05, -121.95) == "Twin");
    CHECK(at(40.55, -121.95) == "Twin");
    CHECK(at(40.3, -121.95) == ""); // between Twin's pieces, inside its bounding box
    CHECK(at(0, 0) == "");
    uint8_t k = 9;
    char nm[64];
    CHECK(hxcity::lookup(e6(38.5), e6(-120.5), nm, sizeof nm, &k) && k == hxcity::Cdp);
    // a small output buffer: cut and terminated
    char tiny[4];
    CHECK(hxcity::lookup(e6(38.2), e6(-120.8), tiny, sizeof tiny) && !strcmp(tiny, "Don"));
    CHECK(hxcity::lookup(e6(38.2), e6(-120.8), nullptr, 0));
    // points off the globe are outside everything
    CHECK(!hxcity::lookup(INT32_MAX, INT32_MIN, nm, sizeof nm) && nm[0] == 0);
    hxcity::unload();
    CHECK(!hxcity::loaded() && at(38.2, -120.8) == "");
}

void testHostile(void)
{
    auto good = sample();
    // every truncation of a good file is refused
    for (size_t n = 0; n < good.size(); n++)
        CHECK(!hxcity::load(good.data(), n));
    // trailing bytes
    auto t = good;
    t.push_back(0);
    CHECK(!hxcity::load(t.data(), t.size()));
    // wrong magic, version, zero or too many places
    auto m = good;
    m[0] = 'X';
    CHECK(!hxcity::load(m.data(), m.size()));
    m = good, m[4] = 2;
    CHECK(!hxcity::load(m.data(), m.size()));
    m = good, m[6] = 0, m[7] = 0;
    CHECK(!hxcity::load(m.data(), m.size()));
    m = good, m[6] = 0xff, m[7] = 0xff;
    CHECK(!hxcity::load(m.data(), m.size()));
    CHECK(!hxcity::load(nullptr, 100));
    // a bad kind, an empty name, a name longer than the limit
    {
        auto b = header(1);
        place(b, "X", 7, {box(1, 1, 2, 2)});
        CHECK(!hxcity::load(b.data(), b.size()));
        b = header(1);
        place(b, "", 0, {box(1, 1, 2, 2)});
        CHECK(!hxcity::load(b.data(), b.size()));
        std::string longName(64, 'a');
        b = header(1);
        place(b, longName.c_str(), 0, {box(1, 1, 2, 2)});
        CHECK(!hxcity::load(b.data(), b.size()));
    }
    // coordinates off the globe, in a point and in a bounding box
    {
        auto b = header(1);
        place(b, "Far", 0, {{{1, 1}, {1, 2}, {95, 2}}});
        CHECK(!hxcity::load(b.data(), b.size()));
        b = header(1);
        place(b, "Far", 0, {{{1, 1}, {1, 200}, {2, 2}}});
        CHECK(!hxcity::load(b.data(), b.size()));
    }
    // a box whose min is above its max
    {
        auto b = header(1);
        u8(b, 0), u8(b, 1), b.push_back('Z');
        i32(b, 2000000), i32(b, 0), i32(b, 1000000), i32(b, 1000000);
        u16(b, 0);
        CHECK(!hxcity::load(b.data(), b.size()));
    }
    // a ring that claims more points than the file holds
    {
        auto b = header(1);
        place(b, "Ring", 0, {box(1, 1, 2, 2)});
        b[b.size() - 4 * 8 - 2] = 0xff; // the ring's point count
        CHECK(!hxcity::load(b.data(), b.size()));
    }
    // the corners of the globe: the 64-bit differences mustn't overflow, and the answer is still right
    {
        auto b = header(1);
        place(b, "World", 0, {box(-90, -180, 90, 180)});
        CHECK(hxcity::load(b.data(), b.size()));
        CHECK(at(10, 10) == "World");
        CHECK(at(-89.9, 179.9) == "World");
        hxcity::unload();
    }
    // control characters in a name are shown as '?'
    {
        auto b = header(1);
        place(b, "A\nB\x1b", 0, {box(1, 1, 2, 2)});
        CHECK(hxcity::load(b.data(), b.size()));
        CHECK(at(1.5, 1.5) == "A?B?");
        hxcity::unload();
    }
    // degenerate rings (0 and 1 points) load and match nothing
    {
        auto b = header(1);
        place(b, "Dot", 0, {Ring{}, Ring{{1, 1}}});
        CHECK(!hxcity::load(b.data(), b.size()) || at(1, 1) == "");
        hxcity::unload();
    }
    // a failed load leaves nothing loaded
    CHECK(hxcity::load(good.data(), good.size()));
    CHECK(!hxcity::load(t.data(), t.size()));
    CHECK(!hxcity::loaded() && at(38.2, -120.8) == "");
}

void testSteady(void)
{
    hxcity::Steady s;
    CHECK(s.feed("Roseville") && !strcmp(s.shown(), "Roseville")); // the first answer shows at once
    CHECK(!s.feed("Roseville"));
    CHECK(!s.feed("Citrus Heights")); // seen once: not yet
    CHECK(!s.feed("Roseville"));      // back again: the change is forgotten
    CHECK(!s.feed("Citrus Heights"));
    CHECK(s.feed("Citrus Heights") && !strcmp(s.shown(), "Citrus Heights"));
    CHECK(!s.feed(""));
    CHECK(s.feed(nullptr) && !strcmp(s.shown(), "")); // outside every place
    std::string longName(200, 'x');                    // longer than any file can hold: cut, never overrun
    CHECK(!s.feed(longName.c_str()));
    CHECK(s.feed(longName.c_str()) && strlen(s.shown()) == hxcity::MAX_NAME);
    s.reset();
    CHECK(!s.feed("")); // after a reset, outside everything is already what shows
}

std::vector<uint8_t> readFile(const std::string &p)
{
    std::vector<uint8_t> v;
    FILE *f = fopen(p.c_str(), "rb");
    if (!f)
        return v;
    uint8_t b[65536];
    size_t n;
    while ((n = fread(b, 1, sizeof b, f)) > 0)
        v.insert(v.end(), b, b + n);
    fclose(f);
    return v;
}

// the real files: every one loads; a few places we know
void testRealFiles(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d) {
        printf("CITY_FILES %s: can't open\n", dir);
        fails++;
        return;
    }
    int files = 0;
    while (dirent *e = readdir(d)) {
        const std::string n = e->d_name;
        if (n.size() < 4 || n.substr(n.size() - 4) != ".bin")
            continue;
        auto v = readFile(std::string(dir) + "/" + n);
        const bool ok = hxcity::load(v.data(), v.size());
        if (!ok)
            printf("FAIL loading %s\n", n.c_str());
        CHECK(ok);
        if (ok && n == "cities-california.bin") {
            CHECK(at(38.6779, -121.2258) == "Orangevale");
            CHECK(at(38.5816, -121.4944) == "Sacramento");
            CHECK(at(38.7521, -121.2880) == "Roseville");
            CHECK(at(37.7749, -122.4194) == "San Francisco");
            CHECK(at(36.0, -119.0) == ""); // farmland, no place
            printf("california: %d places\n", hxcity::count());
        }
        if (ok && n == "cities-texas.bin")
            CHECK(at(30.2672, -97.7431) == "Austin");
        hxcity::unload();
        files++;
    }
    closedir(d);
    printf("%d real files loaded\n", files);
    CHECK(files > 0);
}
} // namespace

int main(void)
{
    testSample();
    testHostile();
    testSteady();
    if (const char *dir = getenv("CITY_FILES"))
        testRealFiles(dir);
    printf(fails ? "%d FAILED\n" : "PASS\n", fails);
    return fails ? 1 : 0;
}
