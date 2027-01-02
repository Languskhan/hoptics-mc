// libFuzzer: the web server's text helpers (hoptics/net/hx_parse) on random input, under ASan/UBSan. Everything here
// reads what a browser or a backup file sends. Run: bash harness/fuzz/run.sh [seconds]
#include "hx_parse.h"
#include <cmath>
#include "hx_reachpath.h"
#include "hx_text.h"
#include "hx_litecmd.h"
#include "hx_battery.h"
#include <stdint.h>
#include <string.h>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    std::string s((const char *)data, size); // NUL-terminated copy, as the server makes of a body
    const char *p = s.c_str(), *end = p + size;
    char out[256];
    hxparse::urlDecode(p, out, sizeof(out));
    if (hxparse::cleanPath(p, out, sizeof(out)))
        hxparse::baseName(out);
    hxparse::localHost(p);
    hxparse::jsonText(p, out, sizeof(out));
    hxparse::jsonText(p, out, 1);
    std::string o;
    hxparse::jsonString(o, p);
    { // mesh text: what comes out is well-formed, never longer than 3 bytes for each byte in, and the cut copy fits
        const std::string c = hxtext::clean(p, size, (size & 1) != 0);
        if (c.size() > 3 * size || hxtext::clean(c.c_str(), c.size(), true) != c)
            __builtin_trap();
        for (unsigned char ch : c)
            if (ch == 0)
                __builtin_trap();
        char f[33];
        hxtext::cleanInto(p, size, f, sizeof(f), false);
        if (strlen(f) >= sizeof(f) || hxtext::clean(f, sizeof(f), false) != f)
            __builtin_trap(); // already clean, so cleaning again changes nothing
    }
    // the page's requests: /api/remote and /api/send, into buffers the size the server uses and a tiny one
    {
        uint8_t act = 0, key[6];
        char t[168], small[2];
        int ch = 0;
        bool room = false, tooLong = false;
        hxparse::remoteBody(p, end, act, key, t, sizeof(t));
        hxparse::remoteBody(p, end, act, key, small, sizeof(small));
        hxparse::sendBody(p, end, ch, room, key, t, sizeof(t), tooLong);
        bool fl = false;
        hxparse::advertBody(p, end, fl);
        { // Reach: a lookup, the address it becomes, and a trace's route
            char k[12], a[440], u[hxreach::kReachPath];
            int d;
            if (hxparse::reachBody(p, end, k, sizeof(k), a, sizeof(a), d) && hxreach::reachPath(k, a, d, u, sizeof(u)) && strncmp(u, "/api/", 5))
                __builtin_trap();
            hxreach::reachPath("find", p, 0, u, sizeof(u));
            hxreach::reachPath("hops", p, 0, u, sizeof(u));
            uint8_t c[16];
            int n;
            if (hxparse::traceBody(p, end, c, n) && (n < 1 || n > 16))
                __builtin_trap();
        }
        { // the Team tab's actions: what it takes is always in range and terminated
            uint8_t op; int num; char ct[64]; double la, lo;
            if (hxparse::chqBody(p, end, op, num, ct, sizeof(ct), la, lo) && (std::isnan(la) != std::isnan(lo) || la < -90 || la > 90 || lo < -180 || lo > 180 || (!std::isnan(la) && op != hxparse::CHQ_MARK) ||
                 op == hxparse::CHQ_NONE || op > hxparse::CHQ_REPEAT || num < 0 || num > 15 ||
                                                                       strnlen(ct, sizeof(ct)) >= sizeof(ct)))
                __builtin_trap();
        }
        hxparse::Settings st;
        if (hxparse::settingsBody(p, end, st)) { // what it takes is always in range and terminated
            if (st.hasName && (!st.name[0] || strnlen(st.name, sizeof(st.name)) >= sizeof(st.name)))
                __builtin_trap();
            if (st.hasRadio && (!(st.freq >= 150 && st.freq <= 2500) || st.sf < 5 || st.sf > 12 || st.cr < 5 || st.cr > 8 || st.tx < -9 || st.tx > 30))
                __builtin_trap();
            if (strnlen(st.server, sizeof(st.server)) >= sizeof(st.server) || (st.hasServer && (st.hasName || st.hasRadio || st.hash >= 0)))
                __builtin_trap();
            for (const char *c = st.server; *c; c++) // it goes into the page's policy header and JSON: plain characters only
                if ((unsigned char)*c <= 0x20 || (unsigned char)*c >= 0x7f || *c == '"' || *c == '\\')
                    __builtin_trap();
            for (const char *c = st.region; *c; c++) // into JSON as it is
                if (!((*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == ','))
                    __builtin_trap();
            if (st.hash > 2 || (!st.hasName && !st.hasRadio && !st.hasServer && !st.hasRegion && st.hash < 0 && st.feed < 0 && st.gps < 0 && st.battFull < 0))
                __builtin_trap();
            if (st.gps > 1 || (st.gps >= 0 && (st.hasName || st.hasRadio || st.hasServer || st.hasRegion || st.hash >= 0 || st.feed >= 0)))
                __builtin_trap();
        }
        hxparse::sendBody(p, end, ch, room, key, small, sizeof(small), tooLong);
        if (hxparse::sendBody(p, end, ch, room, key, t, sizeof(t), tooLong) && !room && (ch < 0 || ch > 255))
            __builtin_trap(); // a channel out of range must never get through
    }
    // a backup: objects inside arrays inside an object, each field read the way webRestore reads it
    const char *q = p;
    hxparse::object(q, end, [&](const hxparse::Value &k, const hxparse::Value &v) {
        (void)k;
        uint8_t key[32];
        hxparse::text(v, out, sizeof(out));
        hxparse::number(v, 0);
        hxparse::integer(v, -1000, 1000, 0);
        hxparse::hex(v, key, 16);
        if (v.kind == 'a') {
            const char *r = v.p;
            hxparse::array(r, v.p + v.n, [&](const hxparse::Value &e) {
                const char *t = e.p;
                if (e.kind == 'o')
                    hxparse::object(t, e.p + e.n, [&](const hxparse::Value &, const hxparse::Value &x) { hxparse::text(x, out, 32); });
            });
        }
    });
    q = p;
    hxparse::array(q, end, [](const hxparse::Value &) {});
    { // the battery watcher (hx_battery.h): any run of readings, in pairs of bytes
        hxbatt::Watch w(3400, 3650, 8);
        for (size_t i = 0; i + 1 < size; i += 2)
            w.feed((uint16_t)((data[i] << 8) | data[i + 1]));
    }
    // the bare boards' USB port (hx_litecmd.h): any bytes, a line at a time
    hxlitecmd::Line line;
    for (size_t i = 0; i < size; i++)
        if (line.feed((char)data[i])) {
            const char *arg;
            const hxlitecmd::Cmd c = hxlitecmd::parse(line.buf, arg);
            int tz;
            hxlitecmd::tzMinutes(arg, tz);
            if (c == hxlitecmd::FEED_SERVER)
                (void)hxlitecmd::okFeedServer(arg);
            if (c == hxlitecmd::SSID || c == hxlitecmd::PASS)
                (void)(hxlitecmd::okSsid(arg) + hxlitecmd::okPass(arg));
            line.clear();
        }
    return 0;
}
