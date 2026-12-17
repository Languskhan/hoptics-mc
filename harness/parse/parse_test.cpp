// The web server's text helpers (hoptics/net/hx_parse): card paths from the page, %-escapes, and JSON read a field at a
// time, including what a hostile page could send. Run: bash harness/parse/run.sh (ASan/UBSan, exits non-zero on failure)
#include "hx_parse.h"
#include "hx_litecmd.h"
#include "hx_battery.h"
#include "hx_session.h"
#include "hx_cpu.h"
#include "hx_usbtap.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int n = 0;
#define OK(c)                                                                                                              \
    do {                                                                                                                   \
        if (!(c)) {                                                                                                        \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c);                                                           \
            return 1;                                                                                                      \
        }                                                                                                                  \
        n++;                                                                                                               \
    } while (0)

static std::string clean(const char *in, size_t cap = 256)
{
    std::vector<char> b(cap);
    return hxparse::cleanPath(in, b.data(), cap) ? std::string(b.data()) : std::string("!");
}

int main()
{
    { // the battery watcher (hx_battery.h): warn, then power down, but never on a board that has no cell to protect
        using namespace hxbatt;
        const uint16_t EMPTY = 3400, LOW = 3650;
        auto run = [&](Watch &w, uint16_t mv, int times) { // what it decided over that run of readings
            Act last = Act::None;
            int warns = 0, downs = 0;
            for (int i = 0; i < times; i++) {
                last = w.feed(mv);
                warns += last == Act::Warn;
                downs += last == Act::Shutdown;
            }
            return std::make_pair(warns, downs);
        };
        { // a cell seen healthy, then drained: one warning, then it powers down and keeps saying so
            Watch w(EMPTY, LOW, 8);
            OK(run(w, 4000, 3) == std::make_pair(0, 0));
            OK(run(w, 3500, 7) == std::make_pair(0, 0)); // low, but not for long enough yet
            OK(run(w, 3500, 1) == std::make_pair(1, 0)); // the eighth
            OK(run(w, 3500, 20) == std::make_pair(0, 0)); // warned once, not over and over
            OK(run(w, 3300, 7) == std::make_pair(0, 0)); // under empty, not for long enough
            OK(run(w, 3300, 1) == std::make_pair(0, 1));
            OK(run(w, 3300, 3) == std::make_pair(0, 3)); // still due, every reading
        }
        { // a board on USB with no battery: a steady middling reading from a floating pin, never seen healthy
            Watch w(EMPTY, LOW, 8);
            OK(run(w, 3200, 500) == std::make_pair(0, 0));
            OK(!w.healthy);
            Watch w2(EMPTY, LOW, 8); // or a steady low one
            OK(run(w2, 2900, 500) == std::make_pair(0, 0));
            Watch w3(EMPTY, LOW, 8); // or none at all / the pin reading nothing
            OK(run(w3, 0, 500) == std::make_pair(0, 0));
            OK(run(w3, NO_CELL_MV, 500) == std::make_pair(0, 0));
            Watch w4(EMPTY, LOW, 8); // or USB holding it above a full cell
            OK(run(w4, 4400, 500) == std::make_pair(0, 0));
            OK(run(w4, CHARGING_MV, 500) == std::make_pair(0, 0));
        }
        { // transmitting sags the cell for a moment: a dip between healthy readings decides nothing
            Watch w(EMPTY, LOW, 8);
            for (int i = 0; i < 100; i++) {
                OK(w.feed(3900) == Act::None);
                OK(w.feed(3100) == Act::None); // the sag
            }
            OK(w.healthy && w.lowRuns <= 1 && w.emptyRuns <= 1); // never builds up: each healthy reading clears it
        }
        { // plugged in part way down: the count starts again, and it can warn again on the next drain
            Watch w(EMPTY, LOW, 8);
            run(w, 4000, 1);
            OK(run(w, 3500, 8) == std::make_pair(1, 0));
            OK(run(w, 4100, 1) == std::make_pair(0, 0)); // charged
            OK(run(w, 3500, 8) == std::make_pair(1, 0)); // and later, low again
        }
        { // right on the lines: at the mark is not under it
            Watch w(EMPTY, LOW, 8);
            OK(run(w, LOW, 50) == std::make_pair(0, 0)); // low is "under LOW"
            OK(w.healthy);
            OK(run(w, LOW - 1, 8) == std::make_pair(1, 0));
            OK(run(w, EMPTY, 50) == std::make_pair(0, 0)); // empty is "under EMPTY"
            OK(run(w, EMPTY - 1, 8) == std::make_pair(0, 1));
            Watch w2(EMPTY, LOW, 8); // just inside the believable window at each end
            OK(run(w2, NO_CELL_MV + 1, 50) == std::make_pair(0, 0)); // never seen healthy
            OK(run(w2, CHARGING_MV - 1, 1) == std::make_pair(0, 0));
            OK(w2.healthy);
        }
        { // one reading apart from the rest doesn't carry it: the run has to be unbroken
            Watch w(EMPTY, LOW, 2);
            run(w, 4000, 1);
            OK(w.feed(3300) == Act::None);
            OK(w.feed(3900) == Act::None);
            OK(w.feed(3300) == Act::None);
            OK(w.feed(3300) == Act::Shutdown); // two in a row
        }
    }

    { // the bare boards' USB commands (hx_litecmd.h): only "hx ..." lines are ours, and text is taken whole
        using namespace hxlitecmd;
        const char *a;
        OK(parse("hx status", a) == STATUS && !a[0]);
        OK(parse("hx", a) == HELP);
        OK(parse("hx ", a) == HELP);
        OK(parse("hx help", a) == HELP);
        OK(parse("hx web on", a) == WEB_ON);
        OK(parse("hx web off", a) == WEB_OFF);
        OK(parse("hx newpin", a) == NEWPIN);
        OK(parse("hx ssid My Net  2", a) == SSID && !strcmp(a, "My Net  2")); // spaces are part of the name
        OK(parse("hx pass  pw with space ", a) == PASS && !strcmp(a, " pw with space "));
        OK(parse("hx pass", a) == PASS && !a[0]); // an open network
        OK(parse("hx ssid", a) == SSID && !okSsid(a));
        OK(parse("hx tz -480", a) == TZ && !strcmp(a, "-480"));
        OK(parse("hx feed on", a) == FEED_ON && !a[0]);
        OK(parse("hx feed off", a) == FEED_OFF && !a[0]);
        OK(parse("hx feed server scope.sacmesh.org", a) == FEED_SERVER && !strcmp(a, "scope.sacmesh.org"));
        OK(parse("hx feed", a) == UNKNOWN && parse("hx feed onx", a) == UNKNOWN && parse("hx feed on now", a) == UNKNOWN);
        OK(parse("hx feed server", a) == FEED_SERVER && !okFeedServer(a));
        OK(okFeedServer("scope.sacmesh.org") && okFeedServer("wss://scope.example.net:8443/ws"));
        {
            char longest[96], tooLong[97];
            memset(longest, 'a', 95), longest[95] = 0;
            memset(tooLong, 'a', 96), tooLong[96] = 0;
            OK(okFeedServer(longest) && !okFeedServer(tooLong));
        }
        for (const char *bad : {"", " scope.sacmesh.org", "scope sacmesh", "scope.sacmesh.org ", "a\tb", "a\x7f", "caf\xc3\xa9.org", "a\"b\x01"})
            OK(!okFeedServer(bad));
        OK(!okFeedServer(nullptr));
        int tz = 99;
        OK(tzMinutes("-480", tz) && tz == -480);
        OK(tzMinutes("330", tz) && tz == 330);
        OK(tzMinutes("+345", tz) && tz == 345);
        OK(tzMinutes("0", tz) && tz == 0);
        OK(tzMinutes("-720", tz) && tz == -720);
        OK(tzMinutes("840", tz) && tz == 840);
        tz = 7;
        for (const char *bad : {"", "-", "+", "841", "-721", "8400", "99999999999999999999", "7", "-8h", " 60", "60 ", "6 0", "0x3c", "1e2", "--60"})
            OK(!tzMinutes(bad, tz) && tz == 7);
        OK(!tzMinutes(nullptr, tz));
        for (const char *other : {"", "h", "hxstatus", "status", " hx status", "HX status", "set name x", "\x01\x02"})
            OK(parse(other, a) == NONE);
        OK(parse(nullptr, a) == NONE);
        for (const char *bad : {"hx statusx", "hx web", "hx web on ", "hx status now", "hx  status", "hx ssidX", "hx newpin 1"})
            OK(parse(bad, a) == UNKNOWN);
        OK(okSsid("a") && okSsid("12345678901234567890123456789012") && okSsid("Caf\xc3\xa9"));
        OK(!okSsid("") && !okSsid("123456789012345678901234567890123") && !okSsid("a\tb") && !okSsid("a\x7f") && !okSsid(nullptr));
        OK(okPass("") && okPass("12345678") && okPass(std::string(63, 'x').c_str()));
        OK(!okPass("1234567") && !okPass(std::string(64, 'x').c_str()) && !okPass("12345678\x1b") && !okPass(nullptr));
        // lines: ended by CR or LF, empty ones skipped, an over-long one dropped whole (never cut and run)
        Line l;
        auto type = [&](const std::string &s) {
            int ready = 0;
            for (char c : s)
                if (l.feed(c))
                    ready++, l.clear();
            return ready;
        };
        OK(type("hx status") == 0 && !strcmp(l.buf, "hx status"));
        OK(l.feed('\r') && !strcmp(l.buf, "hx status"));
        l.clear();
        OK(!l.buf[0] && l.n == 0);
        OK(!l.feed('\n')); // the LF after a CR
        OK(type("\r\n\n\r") == 0);
        OK(type("hx status\nhx help\r\n") == 2);
        OK(type(std::string(111, 'a') + "\n") == 1); // the longest that fits
        OK(type(std::string(112, 'a') + "\n") == 0); // one more: dropped
        OK(type(std::string(5000, 'a') + "hx web on\n") == 0 && !l.buf[0]); // its tail is not a command
        OK(type("hx web on\n") == 1);                                       // and the next line is read as usual
        Line w;
        for (char c : std::string("hx pass secret99"))
            w.feed(c);
        w.clear();
        for (char c : w.buf)
            OK(c == 0); // a password doesn't stay in the buffer
    }
    // paths: the root, plain names, slashes tidied
    OK(clean("/") == "/");
    OK(clean("//") == "/");
    OK(clean("/maps/osm/12") == "/maps/osm/12");
    OK(clean("/maps//osm/") == "/maps/osm");
    OK(clean("/Caf\xc3\xa9 notes.txt") == "/Caf\xc3\xa9 notes.txt"); // UTF-8 names are fine
    OK(clean("/.hidden") == "/.hidden");
    // ...and everything that could leave the card or name another file
    for (const char *bad : {"", "maps", "../x", "/..", "/../x", "/a/../../b", "/a/./b", "/.", "/a/..", "/a.", "/a ", "/a\\b",
                            "/c:/x", "/a*", "/a?", "/a\"b", "/a<b", "/a>b", "/a|b", "/a\nb", "/a\tb", "/a\x7f", "/a\x01"})
        OK(clean(bad) == "!");
    OK(clean("/abcdef", 7) == "!"); // doesn't fit (with its NUL)
    OK(clean("/abcde", 7) == "/abcde");
    std::string longName = "/" + std::string(256, 'a');
    OK(clean(longName.c_str(), 400) == "!");
    longName.pop_back();
    OK(clean(longName.c_str(), 400) == longName);
    OK(!strcmp(hxparse::baseName("/a/b.txt"), "b.txt") && !strcmp(hxparse::baseName("/"), ""));

    // %-escapes
    char d[32];
    OK(hxparse::urlDecode("%2Fmaps%2Fa%20b", d, sizeof(d)) && !strcmp(d, "/maps/a b"));
    OK(hxparse::urlDecode("a+b", d, sizeof(d)) && !strcmp(d, "a+b"));
    OK(!hxparse::urlDecode("%2", d, sizeof(d)) && !hxparse::urlDecode("%zz", d, sizeof(d)) && !hxparse::urlDecode("a%00b", d, sizeof(d)));
    OK(!hxparse::urlDecode("abcd", d, 4) && hxparse::urlDecode("abc", d, 4));
    // an escaped ".." is still refused once decoded
    OK(hxparse::urlDecode("%2F..%2Fx", d, sizeof(d)) && clean(d) == "!");

    // JSON: an object's fields in order, nested values skipped whole, strings with escapes inside
    const char *js = " {\"a\":1, \"s\":\"x\\\"}y\", \"o\":{\"k\":[1,{\"z\":\"]\"}]}, \"t\":true, \"n\":null, \"f\":-2.5e1, \"e\":[]} tail";
    const char *p = js;
    std::vector<std::string> keys;
    double f = 0;
    char s[16] = "";
    OK(hxparse::object(p, js + strlen(js), [&](const hxparse::Value &k, const hxparse::Value &v) {
        keys.emplace_back(k.p, k.n);
        if (hxparse::is(k, "f"))
            f = hxparse::number(v, 0);
        if (hxparse::is(k, "s"))
            hxparse::text(v, s, sizeof(s));
        if (hxparse::is(k, "o"))
            assert(v.kind == 'o' && v.n == strlen("{\"k\":[1,{\"z\":\"]\"}]}"));
    }));
    OK(keys.size() == 7 && keys[2] == "o" && keys[6] == "e");
    OK(f == -25 && !strcmp(s, "x\"}y"));
    OK(!strcmp(p, " tail"));
    // arrays of objects (the backup's contacts)
    const char *arr = "[{\"i\":0},{\"i\":1} , {\"i\":2}]";
    p = arr;
    int sum = 0, count = 0;
    OK(hxparse::array(p, arr + strlen(arr), [&](const hxparse::Value &v) {
        const char *q = v.p;
        hxparse::object(q, v.p + v.n, [&](const hxparse::Value &k, const hxparse::Value &x) {
            if (hxparse::is(k, "i"))
                sum += (int)hxparse::number(x, 0);
        });
        count++;
    }));
    OK(count == 3 && sum == 3);
    // broken or hostile JSON is refused, never read past its end
    for (const char *bad : {"{", "{\"a\"}", "{\"a\":}", "{\"a\":1,}", "{\"a\":\"x}", "{a:1}", "{\"a\":1 \"b\":2}", "[1,2", "{\"a\":[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]}"}) {
        const char *q = bad;
        OK(!hxparse::object(q, bad + strlen(bad), [](const hxparse::Value &, const hxparse::Value &) {}));
    }
    {
        const char cut[] = {'{', '"', 'a', '"', ':', '"', '\\'}; // ends inside an escape: no read past the end
        const char *q = cut;
        OK(!hxparse::object(q, cut + sizeof(cut), [](const hxparse::Value &, const hxparse::Value &) {}));
    }
    // numbers and hex
    hxparse::Value v;
    OK(hxparse::value("12abc", "12abc" + 5, v) && hxparse::number(v, -1) == 12);
    OK(hxparse::value("1e999x", "1e999x" + 6, v) && std::isinf(hxparse::number(v, 0)));
    uint8_t h[2];
    OK(hxparse::value("\"0aFf\"", "\"0aFf\"" + 6, v) && hxparse::hex(v, h, 2) && h[0] == 0x0a && h[1] == 0xff);
    OK(hxparse::value("\"0aFg\"", "\"0aFg\"" + 6, v) && !hxparse::hex(v, h, 2));
    OK(!hxparse::hex(v, h, 1));
    // text: escapes, emoji, too long
    char t[8];
    OK(hxparse::jsonText("a\\nb\\u00e9\"", t, sizeof(t)) && !strcmp(t, "a b\xc3\xa9"));
    OK(hxparse::jsonText("\\ud83d\\ude00\"", t, sizeof(t)) && !strcmp(t, "\xf0\x9f\x98\x80"));
    OK(!hxparse::jsonText("abcdefgh\"", t, sizeof(t)) && !hxparse::jsonText("abc", t, sizeof(t)));
    // a \u without four hex digits is refused, and never eats the closing quote to read on past the string
    char w[32];
    OK(!hxparse::jsonText("\\u\"}, \"pin\":\"1\"", w, sizeof(w)));
    OK(!hxparse::jsonText("\\u12\"", w, sizeof(w)) && !hxparse::jsonText("\\u12g4\"", w, sizeof(w)) && !hxparse::jsonText("\\u", w, sizeof(w)));
    // half a surrogate pair becomes U+FFFD, not broken UTF-8
    OK(hxparse::jsonText("\\ud83dx\"", w, sizeof(w)) && !strcmp(w, "\xef\xbf\xbdx"));
    OK(hxparse::jsonText("\\ude00\"", w, sizeof(w)) && !strcmp(w, "\xef\xbf\xbd"));
    // whole numbers in a range: anything a cast can't hold gives the default
    OK(hxparse::value("42", "42" + 2, v) && hxparse::integer(v, 0, 255, -1) == 42);
    OK(hxparse::value("300", "300" + 3, v) && hxparse::integer(v, 0, 255, -1) == -1);
    OK(hxparse::value("1e30", "1e30" + 4, v) && hxparse::integer(v, -2147483647L, 2147483647L, 7) == 7);
    OK(hxparse::value("-1e999", "-1e999" + 6, v) && hxparse::integer(v, -100, 100, 7) == 7);
    OK(hxparse::value("\"5\"", "\"5\"" + 3, v) && hxparse::integer(v, 0, 9, -1) == -1);
    OK(hxparse::value("true", "true" + 4, v) && hxparse::integer(v, 0, 9, -1) == 1);
    // Host: this node on the local network, never a name on the internet (DNS rebinding)
    for (const char *good : {"192.168.1.40", "192.168.1.40:80", "[fe80::1]", "[fe80::1]:80", "hoptics-1a2b", "hoptics-1a2b.local",
                             "HOPTICS-1A2B.LOCAL", "hoptics-1a2b.local.", "node.lan", "node.home", "node.home.arpa", "n.internal",
                             "n.localdomain", "", (const char *)nullptr})
        OK(hxparse::localHost(good));
    for (const char *bad : {"evil.com", "evil.com:80", "192.168.1.40.evil.com", ".local", "x.local.evil.com",
                            "hoptics.localhost.evil.com", "a b.local", "a\".local", ":80",
                            "a-very-long-name-that-goes-on-and-on-and-on-past-sixty-four-chars.local"})
        OK(!hxparse::localHost(bad));

    // writing: what the page shows can only ever be a string
    std::string o;
    hxparse::jsonString(o, "a\"b\\c<d>&\n");
    OK(o == "\"a\\\"b\\\\c\\u003cd\\u003e\\u0026\\u000a\"");
    // a round trip through both
    p = o.c_str();
    OK(hxparse::value(p, p + o.size(), v) && hxparse::text(v, s, sizeof(s)) && !strcmp(s, "a\"b\\c<d>& "));

    // the processor's speed: a web page handshake runs at 240 MHz whatever the screen; otherwise the start-up speed
    // with the screen lit, 80 MHz with it dark, and never faster than the start-up speed for the screen alone
    {
        using hxcpu::wanted;
        OK(wanted(240, true, 0) == 240);  // a kit or handheld, screen lit
        OK(wanted(240, false, 0) == 80);  // its screen dark
        OK(wanted(240, false, 1) == 240); // dark, a browser connecting: full speed for the handshake
        OK(wanted(240, false, 3) == 240); // several at once
        OK(wanted(80, true, 0) == 80);    // a bare board (MeshCore's 80 MHz), its small screen on
        OK(wanted(80, false, 0) == 80);   // and off: stays at 80
        OK(wanted(80, false, 1) == 240);  // a bare board's handshake gets the speed too
        OK(wanted(80, true, 2) == 240);
        OK(wanted(40, false, 0) == 40);   // a board started slower than 80 is never sped up by the screen going dark
        OK(wanted(160, true, 0) == 160);
        OK(wanted(160, false, 0) == 80);
    }

    // web sign-ins across a restart: saved with the time they have left, brought back with that and no more
    {
        const uint32_t L = 12u * 3600 * 1000;
        // saved: a session used a minute ago, one idle for 11 hours, one idle for exactly 12 hours, one idle for 30 hours
        OK(hxsession::remaining(1000000, 1000000 - 60000, L) == L - 60000);
        OK(hxsession::remaining(1000000000, 1000000000 - 11u * 3600 * 1000, L) == 3600u * 1000);
        OK(hxsession::remaining(1000000000, 1000000000 - L, L) == 0);
        OK(hxsession::remaining(1000000000, 1000000000 - 30u * 3600 * 1000, L) == 0);
        // millis() wrapping between the last use and the save changes nothing
        OK(hxsession::remaining(5000, 0xFFFFFFFFu - 9999, L) == L - 15000);
        // restored at 3 s into the new boot: the live one keeps its time, the expired ones (saved as 0) don't come back
        uint32_t last = 0;
        OK(hxsession::restoredLast(3000, 3600u * 1000, L, last) && hxsession::remaining(3000, last, L) == 3600u * 1000);
        OK(hxsession::remaining(3000 + 3600u * 1000 - 1, last, L) == 1); // and runs out on schedule, not 12 hours on
        OK(hxsession::remaining(3000 + 3600u * 1000, last, L) == 0);
        OK(!hxsession::restoredLast(3000, 0, L, last));
        OK(!hxsession::restoredLast(3000, L + 1, L, last)); // a corrupt value is no session
        OK(hxsession::restoredLast(3000, L, L, last) && last == 3000); // saved the moment it was made: a full 12 hours
    }
    // ---- POST /api/remote and /api/send bodies (the page's, and anything else a signed-in browser sends)
    {
        auto rb = [](const char *j, uint8_t &a, uint8_t *k, char *t, size_t tn) { return hxparse::remoteBody(j, j + strlen(j), a, k, t, tn); };
        uint8_t a = 99, k[6] = {};
        char t[16];
        OK(rb("{\"a\":\"login\",\"k\":\"0011aabbccdd\",\"pw\":\"secret\"}", a, k, t, sizeof(t)) && a == hxparse::RA_LOGIN &&
           k[0] == 0x00 && k[2] == 0xaa && k[5] == 0xdd && !strcmp(t, "secret"));
        OK(rb("{\"a\":\"cmd\",\"k\":\"0011AABBCCDD\",\"x\":\"get name\"}", a, k, t, sizeof(t)) && a == hxparse::RA_CMD && !strcmp(t, "get name"));
        OK(rb("{\"a\":\"close\"}", a, k, t, sizeof(t)) && a == hxparse::RA_CLOSE); // the only one without a key
        OK(!rb("{\"a\":\"status\"}", a, k, t, sizeof(t)) && a == hxparse::RA_NONE);
        OK(!rb("{\"a\":\"reboot\",\"k\":\"0011aabbccdd\"}", a, k, t, sizeof(t))); // not an action
        OK(!rb("{\"a\":\"loginX\",\"k\":\"0011aabbccdd\"}", a, k, t, sizeof(t)));      // too long for the name
        OK(!rb("{\"a\":\"status\",\"k\":\"0011aabbcc\"}", a, k, t, sizeof(t)));       // a short key
        OK(!rb("{\"a\":\"status\",\"k\":\"0011aabbccddee\"}", a, k, t, sizeof(t)));   // a long one
        OK(!rb("{\"a\":\"status\",\"k\":\"0011aabbccdz\"}", a, k, t, sizeof(t)));     // not hex
        OK(!rb("{\"a\":\"status\",\"k\":12345}", a, k, t, sizeof(t)));                  // not a string
        OK(!rb("{\"a\":1,\"k\":\"0011aabbccdd\"}", a, k, t, sizeof(t)));
        OK(!rb("[\"login\"]", a, k, t, sizeof(t)) && !rb("", a, k, t, sizeof(t)) && !rb("{", a, k, t, sizeof(t)));
        OK(!rb("{\"a\":\"login\",\"k\":\"0011aabbccdd\",\"pw\":\"0123456789abcdef\"}", a, k, t, sizeof(t)) && !t[0]); // too long: wiped
        OK(!rb("{\"a\":\"login\",\"k\":\"0011aabbccdd\",\"pw\":\"abc", a, k, t, sizeof(t)) && !t[0]);                   // never ends: wiped
        const char cut[] = "{\"a\":\"cmd\",\"k\":\"0011aabbccdd\",\"x\":\"ver\"}";
        for (size_t i = 0; i + 1 < sizeof(cut); i++) // every cut short body: refused, nothing read past its end
            OK(!hxparse::remoteBody(cut, cut + i, a, k, t, sizeof(t)));

        auto sb = [](const char *j, int &c, bool &room, uint8_t *k, char *t, size_t tn, bool &tl) { return hxparse::sendBody(j, j + strlen(j), c, room, k, t, tn, tl); };
        int c = 7;
        bool room = true, tl = true;
        OK(sb("{\"c\":0,\"text\":\"hi\"}", c, room, k, t, sizeof(t), tl) && c == 0 && !room && !strcmp(t, "hi"));
        OK(sb("{\"c\":255,\"text\":\"hi\"}", c, room, k, t, sizeof(t), tl) && c == 255);
        OK(sb("{\"r\":\"a1b2c3d4e5f6\",\"text\":\"post\"}", c, room, k, t, sizeof(t), tl) && room && c == -1 && k[0] == 0xa1 && k[5] == 0xf6);
        OK(!sb("{\"c\":256,\"text\":\"hi\"}", c, room, k, t, sizeof(t), tl) && !tl); // must not wrap to Public
        OK(!sb("{\"c\":-1,\"text\":\"hi\"}", c, room, k, t, sizeof(t), tl) && !tl);
        OK(!sb("{\"c\":1.5,\"text\":\"hi\"}", c, room, k, t, sizeof(t), tl) && !tl);
        OK(!sb("{\"c\":1e30,\"text\":\"hi\"}", c, room, k, t, sizeof(t), tl) && !tl);
        OK(!sb("{\"c\":\"1\",\"text\":\"hi\"}", c, room, k, t, sizeof(t), tl) && !tl);
        OK(!sb("{\"c\":1,\"r\":\"a1b2c3d4e5f6\",\"text\":\"hi\"}", c, room, k, t, sizeof(t), tl) && !tl); // both
        OK(!sb("{\"text\":\"hi\"}", c, room, k, t, sizeof(t), tl) && !tl);                                    // neither
        OK(!sb("{\"r\":\"a1b2\",\"text\":\"hi\"}", c, room, k, t, sizeof(t), tl) && !tl);
        OK(!sb("{\"c\":1,\"text\":\"0123456789abcdef\"}", c, room, k, t, sizeof(t), tl) && tl);             // too long
        OK(!sb("{\"c\":1,\"text\":\"\"}", c, room, k, t, sizeof(t), tl) && tl);                             // empty
        OK(!sb("{\"c\":1}", c, room, k, t, sizeof(t), tl) && tl);
        const char cut2[] = "{\"r\":\"a1b2c3d4e5f6\",\"text\":\"post\"}";
        for (size_t i = 0; i + 1 < sizeof(cut2); i++)
            OK(!hxparse::sendBody(cut2, cut2 + i, c, room, k, t, sizeof(t), tl));
    }
    { // POST /api/settings
        hxparse::Settings st;
        auto sb = [&st](const char *j) { return hxparse::settingsBody(j, j + strlen(j), st); };
        OK(sb("{\"name\":\"BLUFFS RADIOCORE RC32\"}") && st.hasName && !st.hasRadio && st.hash < 0 && !strcmp(st.name, "BLUFFS RADIOCORE RC32"));
        OK(sb("{\"radio\":{\"freq\":909.875,\"bw\":62.5,\"sf\":9,\"cr\":5,\"tx\":22},\"hash\":1}") && st.hasRadio && !st.hasName &&
           fabs(st.freq - 909.875f) < 1e-3 && st.bw == 62.5f && st.sf == 9 && st.cr == 5 && st.tx == 22 && st.hash == 1);
        OK(sb("{\"hash\":0}") && st.hash == 0 && st.feed < 0);
        OK(sb("{\"feed\":true}") && st.feed == 1 && !st.hasName && !st.hasRadio && st.hash < 0); // the feed alone is enough
        OK(sb("{\"feed\":false}") && st.feed == 0);
        OK(sb("{\"hash\":1,\"feed\":true}") && st.hash == 1 && st.feed == 1);
        OK(!sb("{\"feed\":1}") && !sb("{\"feed\":\"true\"}") && !sb("{\"feed\":null}") && !sb("{\"feed\":true,\"feed\":false}"));
        OK(!sb("{\"feed\":true,\"hash\":9}") && st.feed < 0); // all or nothing
        OK(sb("{\"hash\":2,\"other\":[1,{\"x\":2}]}") && st.hash == 2); // unknown top-level fields are left alone
        OK(sb("{\"radio\":{\"freq\":869.618,\"bw\":62.50,\"sf\":8,\"cr\":8,\"tx\":-9}}") && st.tx == -9);
        OK(sb("{\"radio\":{\"freq\":2400,\"bw\":812.5,\"sf\":8,\"cr\":5,\"tx\":10}}") == false);       // not a bandwidth we take
        OK(!sb("{}"));                                                                                   // nothing to do
        OK(!sb("{\"name\":\"\"}") && !st.hasName);                                                       // empty
        OK(!sb("{\"name\":\"   \"}"));                                                                  // only spaces
        OK(!sb("{\"name\":\"0123456789012345678901234567890123\"}"));                                  // 34 bytes
        OK(sb("{\"name\":\"0123456789012345678901234567890\"}"));                                      // 31 bytes fits
        OK(!sb("{\"name\":5}") && !sb("{\"name\":null}") && !sb("{\"name\":\"a\",\"name\":\"b\"}"));
        OK(!sb("{\"name\":\"ok\",\"hash\":3}") && !st.hasName);                                        // all or nothing
        OK(!sb("{\"hash\":1.5}") && !sb("{\"hash\":-1}") && !sb("{\"hash\":\"1\"}") && !sb("{\"hash\":1e30}") && !sb("{\"hash\":1,\"hash\":2}"));
        OK(!sb("{\"radio\":{\"freq\":909.875,\"bw\":62.5,\"sf\":9,\"cr\":5}}"));                       // tx missing
        OK(!sb("{\"radio\":{\"freq\":909.875,\"bw\":62.5,\"sf\":9,\"cr\":5,\"tx\":22,\"tx\":30}}"));   // twice
        OK(!sb("{\"radio\":{\"freq\":909.875,\"bw\":62.5,\"sf\":9,\"cr\":5,\"tx\":22,\"x\":1}}"));     // unknown
        OK(!sb("{\"radio\":{\"freq\":1e400,\"bw\":62.5,\"sf\":9,\"cr\":5,\"tx\":22}}"));
        OK(!sb("{\"radio\":{\"freq\":100,\"bw\":62.5,\"sf\":9,\"cr\":5,\"tx\":22}}"));
        OK(!sb("{\"radio\":{\"freq\":909.875,\"bw\":63,\"sf\":9,\"cr\":5,\"tx\":22}}"));
        OK(!sb("{\"radio\":{\"freq\":909.875,\"bw\":62.5,\"sf\":13,\"cr\":5,\"tx\":22}}"));
        OK(!sb("{\"radio\":{\"freq\":909.875,\"bw\":62.5,\"sf\":9.5,\"cr\":5,\"tx\":22}}"));
        OK(!sb("{\"radio\":{\"freq\":909.875,\"bw\":62.5,\"sf\":9,\"cr\":4,\"tx\":22}}"));
        OK(!sb("{\"radio\":{\"freq\":909.875,\"bw\":62.5,\"sf\":9,\"cr\":5,\"tx\":31}}"));
        OK(!sb("{\"radio\":{\"freq\":\"909.875\",\"bw\":62.5,\"sf\":9,\"cr\":5,\"tx\":22}}"));
        OK(!sb("{\"radio\":[909.875,62.5,9,5,22]}") && !sb("{\"radio\":{}}") && !sb("[]") && !sb("nonsense"));
        const char cut[] = "{\"name\":\"BLUFFS\",\"radio\":{\"freq\":909.875,\"bw\":62.5,\"sf\":9,\"cr\":5,\"tx\":22},\"hash\":1}";
        for (size_t i = 0; i + 1 < sizeof(cut); i++)
            OK(!hxparse::settingsBody(cut, cut + i, st)); // any cut is refused, and nothing is read past it
        OK(hxparse::settingsBody(cut, cut + sizeof(cut) - 1, st) && st.hasName && st.hasRadio && st.hash == 1);
    }
    { // POST /api/advert
        bool fl = true;
        auto ab = [&fl](const char *j) { return hxparse::advertBody(j, j + strlen(j), fl); };
        OK(ab("{\"flood\":true}") && fl);
        OK(ab("{\"flood\":false}") && !fl);
        OK(ab(" { \"x\":1, \"flood\" : true } ") && fl);
        OK(!ab("{}") && !fl && !ab("{\"flood\":1}") && !ab("{\"flood\":\"true\"}") && !ab("{\"flood\":null}"));
        OK(!ab("{\"flood\":true,\"flood\":false}") && !fl && !ab("[true]") && !ab("{\"flood\":tru}") && !ab(""));
        const char cut[] = "{\"flood\":true}";
        for (size_t i = 0; i + 1 < sizeof(cut); i++)
            OK(!hxparse::advertBody(cut, cut + i, fl) && !fl);
    }
    { // the USB companion's shared cable (hx_usbtap.h): app frames pass untouched, hx lines go to hx_lite
        struct Run {
            hxusb::Split s;
            std::string app, cmd;
            uint32_t t = 1000;
            void feed(const std::string &b, uint32_t gap = 1)
            {
                for (unsigned char c : b)
                    s.take(c, t += gap, [this](uint8_t x) { app += (char)x; }, [this](uint8_t x) { cmd += (char)x; });
            }
        };
        auto frame = [](const std::string &body) { return std::string("<") + (char)(body.size() & 255) + (char)(body.size() >> 8) + body; };
        {
            Run r;
            const std::string f = frame(std::string("hx status\n<\0\xff", 14));
            r.feed(f);
            OK(r.app == f && r.cmd.empty()); // a frame is opaque, whatever bytes it holds
        }
        {
            Run r;
            r.feed("hx status\r\n");
            OK(r.app.empty() && r.cmd == "hx status\n");
            r.feed("hx pass a<b>c\n"); // a '<' inside an hx line stays in it
            OK(r.app.empty() && r.cmd == "hx status\nhx pass a<b>c\n");
        }
        {
            Run r;
            r.feed("junk h<");
            OK(r.app == "<" && r.cmd.empty() && r.s.state == hxusb::Split::HDR); // "h" then '<': a frame after all
            r.feed(std::string("\0\0", 2));
            OK(r.s.state == hxusb::Split::IDLE && r.app == std::string("<\0\0", 3)); // an empty frame
            r.feed("hxx status\nhh hx web on\n");
            OK(r.cmd == "hx web on\n");
        }
        {
            Run r;
            r.feed("hx ssid half");
            r.t += 1500; // a second of quiet ends the line, and the frame after it is the app's
            r.feed(frame("A"));
            OK(r.cmd == "hx ssid half\n" && r.app == frame("A"));
        }
        { // a stray '<' (or a junk length) then a second of quiet: the half frame is over, the hx line after it is read
            Run r;
            r.feed("<");
            OK(r.s.state == hxusb::Split::HDR);
            r.t += 1500;
            r.feed("hx web on\n");
            OK(r.cmd == "hx web on\n" && r.s.state == hxusb::Split::IDLE);
            Run q;
            q.feed(std::string("<\xff\xff", 3)); // 64 KB promised
            OK(q.s.state == hxusb::Split::BODY);
            q.t += 1001;
            q.feed("hx status\n");
            OK(q.cmd == "hx status\n" && q.s.state == hxusb::Split::IDLE);
            q.feed(frame("Z"));
            OK(q.app == std::string("<\xff\xff", 3) + frame("Z"));
            Run k; // a gap of exactly the limit doesn't end it
            k.feed("<");
            k.t += 999;
            k.feed("x"); // 1000 ms after the last byte
            OK(k.s.state == hxusb::Split::LEN1);
        }
        {
            Run r;
            r.feed("hx " + std::string(400, 'a') + "\n" + frame("BC"));
            OK(r.cmd.size() == 301 && r.cmd.back() == '\n'); // cut at 300, the rest dropped
            OK(r.app == frame("BC"));
        }
        { // random mixes: every frame arrives whole and in order, every hx line arrives as sent
            uint32_t seed = 12345;
            auto rnd = [&seed](uint32_t m) { seed = seed * 1103515245u + 12345u; return (seed >> 8) % m; };
            for (int round = 0; round < 3000; round++) {
                Run r;
                std::string wantApp, wantCmd;
                for (int k = 0, parts = 1 + rnd(8); k < parts; k++) {
                    const uint32_t kind = rnd(3);
                    if (kind == 0) {
                        std::string body;
                        for (uint32_t i = 0, n = rnd(200); i < n; i++)
                            body += (char)rnd(256);
                        const std::string f = frame(body);
                        r.feed(f), wantApp += f;
                    } else if (kind == 1) {
                        std::string line = "hx ";
                        for (uint32_t i = 0, n = rnd(40); i < n; i++)
                            line += (char)(0x20 + rnd(95));
                        r.feed(line + "\n"), wantCmd += line + "\n";
                    } else { // junk between frames: no '<', and nothing that could start "hx "
                        std::string j;
                        for (uint32_t i = 0, n = rnd(10); i < n; i++) {
                            char c = (char)rnd(256);
                            j += (c == '<' || c == 'h') ? '.' : c;
                        }
                        r.feed(j);
                    }
                }
                if (r.app != wantApp || r.cmd != wantCmd) {
                    OK(false);
                    break;
                }
            }
            OK(true);
        }
        { // replies going out (hx_usbtap.h Guard): whole frames or nothing, and a port nobody reads never stalls the loop
            struct Port {
                size_t cap = 256, used = 0;
                bool reading = false;
                size_t budget = (size_t)-1; // bytes the app reads before it stops
                uint32_t t = 0;
                std::string sent;
            };
            auto frame = [](uint16_t len, char fill) {
                std::string f = {'>', (char)(len & 0xFF), (char)(len >> 8)};
                return std::make_pair(f, std::string(len, fill));
            };
            auto send = [](hxusb::Guard &g, Port &p, const std::string &hdr, const std::string &body) {
                auto room = [&] { return p.cap - p.used; };
                bool over = false;
                auto out = [&](const uint8_t *b, size_t n) {
                    over |= n > p.cap - p.used; // never more than fits: the driver would wait
                    p.used += n;
                    p.sent.append((const char *)b, n);
                };
                auto now = [&] { return p.t; };
                auto nap = [&] {
                    p.t++;
                    if (p.reading) { // the app reads 64 bytes a ms
                        const size_t k = std::min<size_t>(std::min<size_t>(64, p.used), p.budget);
                        p.used -= k, p.budget -= k;
                    }
                };
                const size_t a = g.write((const uint8_t *)hdr.data(), hdr.size(), room, out, now, nap);
                const size_t b = g.write((const uint8_t *)body.data(), body.size(), room, out, now, nap);
                return a == hdr.size() && b == body.size() && !over;
            };
            { // an app that reads: every frame goes out whole, in order
                hxusb::Guard g;
                Port p;
                p.reading = true;
                std::string want;
                for (int i = 0; i < 20; i++) {
                    auto f = frame(176, (char)('a' + i));
                    OK(send(g, p, f.first, f.second));
                    want += f.first + f.second;
                }
                OK(p.sent == want && g.dropped == 0 && !g.stalled && g.pending == 0 && g.skip == 0);
            }
            { // nobody reads: the first frame that doesn't fit waits WAIT_MS once, the rest are dropped at once
                hxusb::Guard g;
                Port p;
                auto f = frame(176, 'x');
                OK(send(g, p, f.first, f.second)); // fits
                const std::string first = p.sent;
                const uint32_t t0 = p.t;
                OK(send(g, p, f.first, f.second)); // no room: waits, then gives up
                OK(g.stalled && g.dropped == 1 && p.t - t0 == hxusb::Guard::WAIT_MS && p.sent == first);
                const uint32_t t1 = p.t;
                for (int i = 0; i < 50; i++)
                    OK(send(g, p, f.first, f.second));
                OK(p.t == t1 && g.dropped == 51 && p.sent == first && g.skip == 0); // no more waiting, no half frames
                auto small = frame(10, 's'); // a small one still fits in what's left
                OK(send(g, p, small.first, small.second) && p.sent == first + small.first + small.second);
                OK(!g.stalled);
                p.used = 0; // the computer reads again: frames go out whole
                OK(send(g, p, f.first, f.second) && p.sent == first + small.first + small.second + f.first + f.second);
            }
            // every frame in what went out is whole: '>', length, then that many bytes of one fill
            auto frames = [](const std::string &s, std::string &fills) {
                size_t i = 0;
                while (i < s.size()) {
                    if (s[i] != '>' || s.size() - i < 3)
                        return false;
                    const size_t len = (uint8_t)s[i + 1] | ((size_t)(uint8_t)s[i + 2] << 8);
                    if (len > s.size() - i - 3)
                        return false;
                    const std::string body = s.substr(i + 3, len);
                    if (len && body != std::string(len, body[0]))
                        return false;
                    fills += len ? body[0] : '0';
                    i += 3 + len;
                }
                return true;
            };
            { // a driver smaller than a frame (Station G2, TinyUSB CDC: 64 bytes) and an app that reads: in pieces
                hxusb::Guard g;
                Port p;
                p.cap = 64, p.reading = true;
                std::string want;
                for (int i = 0; i < 20; i++) {
                    auto f = frame(i % 2 ? 176 : 20, (char)('a' + i));
                    const uint32_t t0 = p.t;
                    OK(send(g, p, f.first, f.second));
                    OK(p.t - t0 <= hxusb::Guard::FRAME_MS);
                    want += f.first + f.second;
                }
                OK(p.sent == want && g.dropped == 0 && !g.stalled && g.pending == 0 && g.owed == 0);
            }
            { // the same driver and nobody reads: the header waits once, then drops; nothing half sent
                hxusb::Guard g;
                Port p;
                p.cap = 64;
                g.cap = 64;
                p.used = 64;
                auto f = frame(176, 'x');
                const uint32_t t0 = p.t;
                OK(send(g, p, f.first, f.second) && p.sent.empty() && g.stalled && g.dropped == 1);
                OK(p.t - t0 == hxusb::Guard::WAIT_MS);
                OK(send(g, p, f.first, f.second) && p.t - t0 == hxusb::Guard::WAIT_MS && g.dropped == 2 && g.skip == 0);
                p.used = 0; // read again
                p.reading = true;
                OK(send(g, p, f.first, f.second) && p.sent == f.first + f.second && !g.stalled);
            }
            { // the app stops reading in the middle of a frame in pieces: the rest is owed, finished first, framing kept
                hxusb::Guard g;
                Port p;
                p.cap = 64, p.reading = true, p.budget = 100;
                auto f = frame(176, 'y');
                const uint32_t t0 = p.t;
                OK(send(g, p, f.first, f.second));
                OK(p.t - t0 <= hxusb::Guard::FRAME_MS && g.owed > 0 && g.stalled && p.sent.size() == 164);
                auto s2 = frame(10, 'z'); // can't go out in the middle: dropped whole, at once
                const uint32_t t1 = p.t;
                OK(send(g, p, s2.first, s2.second) && p.t == t1 && g.dropped == 1 && g.skip == 0);
                OK(g.write((const uint8_t *)"text", 4, [&] { return p.cap - p.used; }, [&](const uint8_t *b, size_t n) {
                    p.used += n, p.sent.append((const char *)b, n); }, [&] { return p.t; }, [&] { p.t++; }) == 4 && g.dropped == 2);
                p.budget = (size_t)-1, p.used = 0; // reads again: the owed bytes go first (as from pump())
                while (g.owed) {
                    g.drain([&] { return p.cap - p.used; }, [&](const uint8_t *b, size_t n) { p.used += n, p.sent.append((const char *)b, n); });
                    p.used = 0;
                }
                OK(p.sent == f.first + f.second);
                OK(send(g, p, s2.first, s2.second) && send(g, p, f.first, f.second));
                std::string fills;
                OK(frames(p.sent, fills) && fills == "yzy");
            }
            { // random drivers, frame sizes and reading: whatever goes out is whole frames, in order
                uint32_t seed = 777;
                auto rnd = [&seed](uint32_t m) { seed = seed * 1103515245u + 12345u; return (seed >> 8) % m; };
                for (int round = 0; round < 500; round++) {
                    hxusb::Guard g;
                    Port p;
                    p.cap = rnd(2) ? 64 : 256, p.reading = rnd(4) != 0, p.budget = rnd(3) ? (size_t)-1 : rnd(2000);
                    std::string sentFills;
                    bool ok = true;
                    for (int i = 0; i < 30 && ok; i++) {
                        auto f = frame((uint16_t)rnd(200), (char)('A' + i));
                        ok = send(g, p, f.first, f.second);
                        if (rnd(5) == 0)
                            g.drain([&] { return p.cap - p.used; }, [&](const uint8_t *b, size_t n) { p.used += n, p.sent.append((const char *)b, n); });
                    }
                    p.reading = true, p.budget = (size_t)-1;
                    for (int i = 0; i < 20 && g.owed; i++) {
                        p.used = 0;
                        g.drain([&] { return p.cap - p.used; }, [&](const uint8_t *b, size_t n) { p.used += n, p.sent.append((const char *)b, n); });
                    }
                    std::string fills;
                    if (!ok || g.owed || !frames(p.sent, fills)) {
                        OK(false);
                        break;
                    }
                    for (size_t j = 1; j < fills.size(); j++) // in order (an empty frame shows as '0')
                        if (fills[j] != '0' && fills[j - 1] != '0' && fills[j] <= fills[j - 1]) {
                            OK(false);
                            break;
                        }
                }
                OK(true);
            }
            { // odd writes: one byte at a time through a frame, other text, empty writes
                hxusb::Guard g;
                Port p;
                auto room = [&] { return p.cap - p.used; };
                auto out = [&](const uint8_t *b, size_t n) {
                    p.used += n;
                    p.sent.append((const char *)b, n);
                };
                auto now = [&] { return p.t; };
                auto nap = [&] { p.t++; };
                OK(g.write(nullptr, 5, room, out, now, nap) == 0);
                const uint8_t h[3] = {'>', 4, 0};
                OK(g.write(h, 3, room, out, now, nap) == 3 && g.pending == 4);
                for (char c : std::string("abcd"))
                    OK(g.write((const uint8_t *)&c, 1, room, out, now, nap) == 1);
                OK(p.sent == std::string(">\4\0abcd", 7) && g.pending == 0);
                p.used = p.cap - 2;
                OK(g.write((const uint8_t *)"xyz", 3, room, out, now, nap) == 3 && g.dropped == 1 && p.t == 0); // never waits
                const uint8_t big[3] = {'>', 0xFF, 0xFF}; // a length past anything real: dropped, its body skipped
                OK(g.write(big, 3, room, out, now, nap) == 3 && g.skip == 0xFFFF && g.stalled);
                std::string junk(70000, 'j');
                OK(g.write((const uint8_t *)junk.data(), junk.size(), room, out, now, nap) == junk.size());
                OK(g.skip == 0 && p.sent == std::string(">\4\0abcd", 7));
            }
        }
    }
    { // the shared cable end to end (PR #66 review): pump() and resync() as in hx_usbtap.cpp, MeshCore's reader as in
      // its ArduinoSerialInterface::checkRecvFrame (MeshCore a292187: no timeout, waits for the whole length)
        struct McReader {
            enum { IDLE, HDR, LEN1, BODY } st = IDLE;
            uint16_t len = 0, rx = 0;
            std::vector<std::string> frames;
            std::string buf;
            void enable() { st = IDLE; } // what usb_serial_interface.enable() does to the reader
            void byte(uint8_t c)
            {
                switch (st) {
                case IDLE:
                    if (c == '<')
                        st = HDR;
                    break;
                case HDR:
                    len = c, st = LEN1;
                    break;
                case LEN1:
                    len |= (uint16_t)(c << 8), rx = 0, buf.clear();
                    st = len ? BODY : IDLE;
                    break;
                case BODY:
                    if (rx < 176)
                        buf += (char)c;
                    if (++rx >= len)
                        frames.push_back(buf), st = IDLE;
                    break;
                }
            }
        };
        struct Cable {
            hxusb::Split s;
            std::string app, cmd, in; // in: bytes waiting in the USB driver
            McReader mc;
            uint32_t t = 5000;
            void loop() // one firmware loop: loopCore()'s resync, then the reader pulls through pump()
            {
                if (s.cut) { // hxusb::resync()
                    s.cut = false, app.clear();
                    mc.enable();
                }
                size_t i = 0;
                for (;; i++) { // as pump(): idle() first, even with nothing waiting
                    s.idle(t, [this](uint8_t x) { cmd += (char)x; });
                    if (s.cut || i >= in.size())
                        break;
                    s.take((uint8_t)in[i], t, [this](uint8_t x) { app += (char)x; }, [this](uint8_t x) { cmd += (char)x; });
                }
                in.erase(0, i);
                for (unsigned char c : app)
                    mc.byte(c);
                app.clear();
            }
        };
        auto frame = [](const std::string &body) { return std::string("<") + (char)(body.size() & 255) + (char)(body.size() >> 8) + body; };
        { // a stray '<' and a junk length, a second of quiet, then 20 good frames: every one reaches MeshCore
            Cable c;
            c.in = std::string("<\xff\x7f", 3);
            c.loop();
            OK(c.mc.st == McReader::BODY && c.s.state == hxusb::Split::BODY);
            for (int i = 0; i < 1500; i++) // the loop runs on with nothing coming in
                c.t++, c.loop();
            OK(c.s.state == hxusb::Split::IDLE && c.mc.st == McReader::IDLE && !c.s.cut);
            for (int k = 0; k < 20; k++) {
                c.in += frame(std::string("\x16\x03", 2) + (char)k);
                c.t += 10, c.loop();
            }
            OK(c.mc.frames.size() == 20);
            for (int k = 0; k < 20; k++)
                OK(c.mc.frames[k] == std::string("\x16\x03", 2) + (char)k);
        }
        { // the same when the first good frame is already waiting as the second runs out: it isn't eaten either
            Cable c;
            c.in = std::string("<\x10", 2);
            c.loop();
            c.t += 1001;
            c.in = frame("AB") + "hx status\n" + frame("CD");
            c.loop(), c.loop(), c.loop();
            OK(c.mc.frames.size() == 2 && c.mc.frames[0] == "AB" && c.mc.frames[1] == "CD" && c.cmd == "hx status\n");
        }
        { // a frame that is only slow (under a second between bytes) is never cut
            Cable c;
            for (char b : frame("slow")) {
                c.in += b;
                c.t += 999, c.loop();
            }
            OK(c.mc.frames.size() == 1 && c.mc.frames[0] == "slow" && !c.s.cut);
        }
        // the app's replies, and hx_lite holding its reply while a frame is owed (hx_lite.cpp loop)
        struct Wire {
            size_t cap = 64, used = 0;
            uint32_t t = 0;
            std::string sent;
        } w;
        auto room = [&w] { return w.cap - w.used; };
        auto out = [&w](const uint8_t *b, size_t k) { w.used += k, w.sent.append((const char *)b, k); };
        auto now = [&w] { return w.t; };
        auto nap = [&w] { w.t++; };
        { // a reply asked for while a tail is owed goes out only after the frame is complete
            hxusb::Guard g;
            const uint8_t h[3] = {'>', 150, 0};
            const std::string body(150, 'A');
            g.write(h, 3, room, out, now, nap);
            g.write((const uint8_t *)body.data(), body.size(), room, out, now, nap);
            OK(g.owed > 0 && g.owing());
            bool held = true; // a whole "hx status" line came in
            const std::string reply = "hx: ok\n";
            for (int i = 0; i < 10; i++) { // loops: the computer reads 64 bytes between them
                w.used = 0, w.t++;
                g.stale(w.t);
                g.drain(room, out);
                if (held && !g.owing()) {
                    held = false;
                    out((const uint8_t *)reply.data(), reply.size()); // Serial.printf, straight to the cable
                }
            }
            OK(!held && w.sent == std::string(h, h + 3) + body + reply);
        }
        { // a tail nobody reads for a second turns to zeros: a new session never gets the old frame's bytes, and the
          // length still holds, so the next frame is read whole
            hxusb::Guard g;
            w = Wire();
            const uint8_t h[3] = {'>', 150, 0};
            const std::string body(150, 'B');
            g.write(h, 3, room, out, now, nap);
            g.write((const uint8_t *)body.data(), body.size(), room, out, now, nap);
            const size_t head = w.sent.size(), owed = g.owed;
            OK(owed > 0 && head + owed == 153);
            for (uint32_t i = 0; i < hxusb::Guard::STALE_MS; i++) // a second, not yet over it
                g.stale(++w.t);
            OK(!g.blanked && g.owe[0] == 'B');
            g.stale(++w.t);
            g.stale(++w.t);
            OK(g.blanked && g.owed == owed);
            for (size_t i = 0; i < owed; i++)
                OK(g.owe[i] == 0);
            while (g.owed) {
                w.used = 0;
                g.drain(room, out);
            }
            OK(w.sent == std::string(h, h + 3) + std::string(150 - owed, 'B') + std::string(owed, '\0'));
            g.stale(++w.t);
            OK(!g.blanked && !g.owing());
            const uint8_t h2[3] = {'>', 2, 0};
            w.used = 0;
            g.write(h2, 3, room, out, now, nap);
            g.write((const uint8_t *)"ok", 2, room, out, now, nap);
            OK(w.sent.substr(153) == std::string(">\2\0ok", 5));
        }
        { // a tail that keeps going out, however slowly, is never zeroed
            hxusb::Guard g;
            w = Wire();
            const uint8_t h[3] = {'>', 150, 0};
            const std::string body(150, 'C');
            g.write(h, 3, room, out, now, nap);
            g.write((const uint8_t *)body.data(), body.size(), room, out, now, nap);
            while (g.owed) {
                for (int i = 0; i < 900; i++)
                    g.stale(++w.t);
                w.used = w.cap - 1; // one byte of room every 0.9 s
                g.drain(room, out);
                g.stale(++w.t);
                OK(!g.blanked);
            }
            OK(w.sent == std::string(h, h + 3) + body);
        }
    }
    printf("hx_parse: %d checks passed\n", n);
    return 0;
}
