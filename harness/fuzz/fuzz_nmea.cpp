// libFuzzer: the check in front of the GPS reader (hoptics/hal/hx_nmea.h) on random bytes, under ASan/UBSan, raw and with
// a right checksum added (so the fields get fuzzed too). What it lets through must be safe for MicroNMEA, which reads
// fixed widths: this checks that again in its own way. Run: bash harness/fuzz/run.sh [seconds]
#include "hx_nmea.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>

static void must(bool ok)
{
    if (!ok)
        __builtin_trap();
}
static void degrees(const std::string &v, const std::string &h, size_t w, double most)
{
    if (v.empty() && h.empty())
        return;
    must(h.size() == 1 && v.size() >= w + 2 && (v.size() == w + 2 || v[w + 2] == '.'));
    const double min = atof(v.c_str() + w);
    must(min < 60 && atoi(v.substr(0, w).c_str()) + min / 60 <= most);
}
static void accepted(const std::string &l)
{
    must(l.size() >= 10 && l.size() <= 99 && l[0] == '$' && l[l.size() - 3] == '*' && l[6] == ',');
    std::vector<std::string> f(1);
    for (char c : l.substr(1, l.size() - 4))
        if (c == ',')
            f.push_back("");
        else
            f.back() += c;
    const std::string id = f[0].substr(2);
    if (id != "GGA" && id != "RMC")
        return;
    const bool gga = id == "GGA";
    must(f.size() >= 12 && f.size() <= 15 && (f[1].empty() || f[1].size() >= 9));
    const size_t at = gga ? 2 : 3;
    degrees(f[at], f[at + 1], 2, 90);
    degrees(f[at + 2], f[at + 3], 3, 180);
    if (gga ? f[6] != "0" : f[2] == "A")
        must(!f[at].empty() && !f[at + 2].empty()); // a fix always has a position
    for (size_t i = 7; i <= 9; i++)
        must(fabs(atof(f[i].c_str())) * 1000 < 2147483647.0 || (!gga && i == 9)); // what MicroNMEA multiplies fits
}
static void run(const char *p, size_t n)
{
    hxnmea::Gate g;
    for (size_t i = 0; i < n; i++)
        if (g.feed(p[i]) == hxnmea::Gate::Good)
            accepted(g.line());
    if (g.feed('\n') == hxnmea::Gate::Good)
        accepted(g.line());
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    run((const char *)data, size);
    static const char *const IDS[] = {"GNGGA,", "GPRMC,", ""};
    const std::string b = std::string(IDS[size % 3]) + std::string((const char *)data, size);
    uint8_t x = 0;
    for (char c : b)
        x ^= (uint8_t)c;
    char t[4];
    snprintf(t, sizeof(t), "*%02X", x);
    const std::string l = "$" + b + t;
    run(l.data(), l.size());
    return 0;
}
