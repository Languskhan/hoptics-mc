// QR links and alert lines: good ones read, everything odd refused, nothing read out of bounds. MIT licence.
#include "zero_tools.h"
#include <cstdio>
#include <random>
using hz::Tools;
int main() {
    int fails = 0;
    std::string k, n, h, id, t;
    int ty;
    fails += !Tools::parseMeshcoreUri("meshcore://contact/add?name=Example+Contact&public_key=9cd8fcf22a47333b591d96a2b848b73f457b1bb1a3ea2453a885f9e5787765b1&type=1", k, n, h, ty) || k != "contact" || n != "Example Contact" || ty != 1;
    fails += !Tools::parseMeshcoreUri("meshcore://channel/add?name=Public&secret=8b3387e9c5cdea6ac9e5edbaa115cd72\n", k, n, h, ty) || k != "channel" || n != "Public";
    const char *bad[] = {"", "meshcore://", "http://x", "meshcore://contact/add?name=A&public_key=zz&type=1",
        "meshcore://contact/add?name=A&public_key=9cd8fcf22a47333b591d96a2b848b73f457b1bb1a3ea2453a885f9e5787765b1&type=9",
        "meshcore://contact/add?public_key=9cd8fcf22a47333b591d96a2b848b73f457b1bb1a3ea2453a885f9e5787765b1",
        "meshcore://channel/add?name=X&secret=8b3387e9c5cdea6ac9e5edbaa115cd7", "meshcore://channel/add?name=%0A%01&secret=8b3387e9c5cdea6ac9e5edbaa115cd72"};
    for (const char *b : bad) fails += Tools::parseMeshcoreUri(b, k, n, h, ty);
    fails += !Tools::alertLine("ALERT\turn:oid:1\tWX Wind Advisory until Fri 18:00 - Sacramento", id, t) || id != "urn:oid:1";
    fails += Tools::alertLine("source failed: timeout", id, t) + Tools::alertLine("ALERT\t\tx", id, t) + Tools::alertLine("ALERT\tid", id, t);
    std::mt19937 rng(11);
    const char al[] = "meshcore://contact/add?name=&public_key=type=secret%+0123456789abcdefALERT\t\n";
    for (int i = 0; i < 200000; i++) {
        std::string s; size_t len = rng() % 300;
        for (size_t j = 0; j < len; j++) s += al[rng() % (sizeof(al) - 1)];
        Tools::parseMeshcoreUri(s, k, n, h, ty); Tools::alertLine(s, id, t);
        if (n.size() > 31 || t.size() > 130) fails++;
    }
    printf(fails ? "%d FAILED\n" : "tools tests: ok\n", fails);
    return fails;
}
