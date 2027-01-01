// The web server's text helpers (hoptics/net/hx_parse): card paths from the page, %-escapes, and JSON read a field at a
// time, including what a hostile page could send. Run: bash harness/parse/run.sh (ASan/UBSan, exits non-zero on failure)
#include "hx_parse.h"
#include "hx_reachpath.h"
#include "../../m7/src/HopticsPure.h"
#include "hx_text.h"
#include "hx_litecmd.h"
#include "hx_battery.h"
#include "hx_session.h"
#include "hx_cpu.h"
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
    { // the calibration: a full cell reads full afterwards, and a cell that isn't full is refused
        using hxbatt::calibrated;
        const float m = calibrated(2, 2, 3850); // full, but shown as 65 %
        OK(m > 2.1f && m < 2.2f && lroundf(3850 * m / 2) == hxbatt::FULL_MV);
        OK(fabsf(calibrated(2, m, hxbatt::FULL_MV) - m) < .0001f); // pressed again: no drift
        OK(calibrated(5.42f, 5.42f, 4400) < 5.42f);               // reads too high: down
        OK(calibrated(2, 2, 3600) == 0 && calibrated(2, 2, 5000) == 0); // too far off to be a full cell
        OK(calibrated(2, m, 3850) == 0);                           // calibrated, then pressed on a cell that ran down
        OK(calibrated(2.11f, 2.11f, 4700) == 0);                  // the T-Deck on USB: not the cell at all
        OK(calibrated(2, 2, 0) == 0 && calibrated(0, 0, 4100) == 0);    // no cell, or nothing to change
    }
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
        OK(parse("hx gps", a) == GPS && !a[0]);
        OK(parse("hx gps on", a) == UNKNOWN && parse("hx gpsx", a) == UNKNOWN && parse("hx gps ", a) == UNKNOWN);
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
        OK(parse("hx feed region SMF", a) == FEED_REGION && !strcmp(a, "SMF"));
        {
            char r[hxregion::TEXT_MAX];
            OK(feedRegion("smf", r) && !strcmp(r, "SMF"));
            OK(feedRegion(" smf, rno,,SFO ", r) && !strcmp(r, "SMF,RNO,SFO"));
            OK(feedRegion("all", r) && !r[0]);
            OK(feedRegion("AAA,BBB,CCC,DDD,EEE,FFF,GGG,HHH", r) && strlen(r) == 31); // 8 fill it
            for (const char *bad : {"", " ", ",", "S", "SM", "SMFX", "SMF,R", "S-F", "SMF;RNO", "SMF\"", "\xc3\x89MF", "AAA,BBB,CCC,DDD,EEE,FFF,GGG,HHH,III"})
                OK(!feedRegion(bad, r) && !r[0]);
            OK(!feedRegion(nullptr, r) && !r[0]);
            OK(hxregion::clean("", r) && !r[0]);
            OK(hxregion::has("SMF,RNO", "rno") && hxregion::has("SMF", "SMF") && !hxregion::has("SMF,RNO", "SFO"));
            OK(!hxregion::has("SMF,RNO", "") && !hxregion::has("SMF,RNO", "SMF,RNO") && !hxregion::has("", "SMF") && !hxregion::has("SMF,RNO", "F,R"));
        }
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
    OK(hxparse::value("4294967295", "4294967295" + 10, v) && hxparse::u32(v, 7) == 4294967295u);
    OK(hxparse::value("3000000000", "3000000000" + 10, v) && hxparse::u32(v, 7) == 3000000000u);
    OK(hxparse::value("4294967296", "4294967296" + 10, v) && hxparse::u32(v, 7) == 7);
    OK(hxparse::value("-1", "-1" + 2, v) && hxparse::u32(v, 7) == 7);
    OK(hxparse::value("1e999", "1e999" + 5, v) && hxparse::u32(v, 7) == 7);
    OK(hxparse::value("\"5\"", "\"5\"" + 3, v) && hxparse::u32(v, 7) == 7);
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
        // the attached GPS module: true or false, once, and never with anything else
        OK(sb("{\"gps\":true}") && st.gps == 1 && st.feed < 0 && st.hash < 0 && !st.hasName);
        OK(sb("{\"gps\":false}") && st.gps == 0);
        OK(sb("{\"feed\":true}") && st.gps < 0);
        OK(sb("{\"battFull\":true}") && st.battFull == 1 && st.gps < 0);
        OK(sb("{\"battFull\":false}") && st.battFull == 0);
        OK(!sb("{\"battFull\":1}") && !sb("{\"battFull\":true,\"battFull\":true}") && !sb("{\"battFull\":true,\"gps\":true}") && !sb("{\"hash\":1,\"battFull\":true}"));
        OK(!sb("{\"gps\":1}") && !sb("{\"gps\":\"true\"}") && !sb("{\"gps\":null}") && !sb("{\"gps\":true,\"gps\":false}") && !sb("{\"gps\":tru}"));
        OK(!sb("{\"gps\":true,\"feed\":true}") && !sb("{\"hash\":1,\"gps\":true}") && !sb("{\"name\":\"x\",\"gps\":false}") && st.gps < 0 && !st.hasName);
        OK(!sb("{}") && !sb("{\"other\":1}"));
        // the feed's server: alone or with feed, "" removes it, only plain characters
        OK(sb("{\"feedServer\":\"scope.sacmesh.org\"}") && st.hasServer && !strcmp(st.server, "scope.sacmesh.org") && st.feed < 0);
        OK(sb("{\"feedServer\":\"wss://scope.example.net:8443/ws\",\"feed\":true}") && st.hasServer && st.feed == 1);
        OK(sb("{\"feedServer\":\"\"}") && st.hasServer && !st.server[0]);
        OK(sb((std::string("{\"feedServer\":\"") + std::string(95, 'a') + "\"}").c_str()) && strlen(st.server) == 95);
        OK(!sb((std::string("{\"feedServer\":\"") + std::string(96, 'a') + "\"}").c_str()) && !st.hasServer && !st.server[0]);
        OK(!sb("{\"feedServer\":1}") && !sb("{\"feedServer\":null}") && !sb("{\"feedServer\":\"a\",\"feedServer\":\"b\"}"));
        OK(!sb("{\"feedServer\":\"\",\"feedServer\":\"b\"}") && !sb("{\"feedServer\":\"a b\"}") && !sb("{\"feedServer\":\"a\\\"b\"}"));
        OK(!sb("{\"feedServer\":\"a\\u000ab\"}") && !sb("{\"feedServer\":\"a\\\\b\"}") && !sb("{\"feedServer\":\"caf\xc3\xa9.org\"}"));
        OK(!sb("{\"feedServer\":\"a.org\",\"name\":\"x\"}") && !sb("{\"hash\":1,\"feedServer\":\"a.org\"}") && !st.hasServer && st.hash < 0);
        // the feed's region: alone, with the server or with feed; "" for all
        OK(sb("{\"feedRegion\":\"smf\"}") && st.hasRegion && !strcmp(st.region, "SMF") && !st.hasServer && st.feed < 0);
        OK(sb("{\"feedServer\":\"a.org\",\"feedRegion\":\"SMF, RNO\",\"feed\":true}") && st.hasServer && !strcmp(st.region, "SMF,RNO") && st.feed == 1);
        OK(sb("{\"feedRegion\":\"\"}") && st.hasRegion && !st.region[0]);
        OK(!sb("{\"feedRegion\":1}") && !sb("{\"feedRegion\":null}") && !sb("{\"feedRegion\":\"SM\"}") && !sb("{\"feedRegion\":\"SMF\\\"\"}"));
        OK(!sb("{\"feedRegion\":\"\",\"feedRegion\":\"SMF\"}") && !sb("{\"feedRegion\":\"SMF\",\"name\":\"x\"}") && !st.hasRegion && !st.region[0]);
        OK(!sb((std::string("{\"feedRegion\":\"") + std::string(200, ' ') + "SMF\"}").c_str()));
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
    { // POST /api/reach and the address it becomes: the same as the M7 dashboard's, for everything
        char k[12], a[440], u[hxreach::kReachPath], v[hxp::kReachPath];
        int d = 9;
        auto rb = [&](const std::string &j) { return hxparse::reachBody(j.data(), j.data() + j.size(), k, sizeof(k), a, sizeof(a), d); };
        bool same = true;
        auto path = [&](const char *kind, const char *arg, int days) {
            const bool x = hxreach::reachPath(kind, arg, days, u, sizeof(u)), y = hxp::reachPath(kind, arg, days, v, sizeof(v));
            same = same && x == y && !strcmp(u, v) && (x || !u[0]);
            return x;
        };
        const std::string key(64, 'a');
        OK(rb("{\"k\":\"packet\",\"a\":\"8f31c02a77de41b9\"}") && !strcmp(k, "packet") && !strcmp(a, "8f31c02a77de41b9") && d == 0);
        OK(rb("{\"k\":\"links\",\"a\":\"x\",\"d\":3}") && d == 3);
        OK(!rb("{}") && !k[0] && !a[0] && !rb("{\"k\":\"a\"}") && !rb("{\"k\":1,\"a\":\"b\"}") && !rb("{\"k\":\"a\",\"a\":\"b\",\"d\":8}") &&
           !rb("{\"k\":\"a\",\"k\":\"a\",\"a\":\"b\"}") && !rb("{\"k\":\"aaaaaaaaaaaaaaa\",\"a\":\"b\"}") && !rb("{\"k\":\"a\",\"a\":\"" + std::string(440, 'b') + "\"}"));
        OK(path("packet", "8f31c02a77de41b9", 0) && !strcmp(u, "/api/packets?hash=8f31c02a77de41b9&limit=1"));
        OK(path("links", key.c_str(), 3) && !path("links", key.c_str(), 0) && !path("links", key.c_str(), 8) && !path("links", key.c_str(), -200));
        OK(path("find", "Old Quarry&x=\r\n", 0) == false && path("find", "Old Quarry/../&x=1", 0) && !strcmp(u, "/api/nodes/search?q=Old%20Quarry%2F%2E%2E%2F%26x%3D1"));
        OK(path("hops", "A4,3E7B,8b06aa", 0) && !path("hops", "A4,", 0) && !path("hops", "A4&x", 0) && !path("observers", "x", 0) && path("observers", "", 0));
        srand(7);
        for (int i = 0; i < 200000; i++) { // anything at all: never past the end, always hex, letters, digits and the fixed parts
            static const char *kinds[] = {"packet", "traces", "adverts", "observers", "links", "hops", "find", "", "x"};
            char r[70];
            const int len = rand() % 69;
            for (int j = 0; j < len; j++)
                r[j] = rand() % 3 ? "0123456789abcdefABCDEF,"[rand() % 23] : (char)(1 + rand() % 255);
            r[len] = 0;
            if (path(kinds[rand() % 9], r, rand() % 12 - 2))
                OK(strspn(u, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/?=&%-_,") == strlen(u));
        }
        OK(same);
    }
    { // POST /api/trace
        uint8_t c[16];
        int k = 9;
        auto tb = [&](const std::string &j) { return hxparse::traceBody(j.data(), j.data() + j.size(), c, k); };
        OK(tb("{\"p\":\"a451a4\"}") && k == 3 && c[0] == 0xa4 && c[1] == 0x51 && c[2] == 0xa4);
        OK(tb("{\"p\":\"" + std::string(32, 'f') + "\"}") && k == 16);
        OK(!tb("{\"p\":\"" + std::string(34, 'f') + "\"}") && k == 0 && !tb("{\"p\":\"\"}") && !tb("{\"p\":\"a\"}") && !tb("{\"p\":\"zz\"}") && !tb("{\"p\":5}") && !tb("{}") &&
           !tb("{\"p\":\"a4\",\"p\":\"a4\"}") && !tb(""));
    }
    { // POST /api/chq: the Team tab's actions
        uint8_t op = 9; int n = 9; char t[64]; double la = 9, lo = 9;
        auto cb = [&](const char *j) { return hxparse::chqBody(j, j + strlen(j), op, n, t, sizeof(t), la, lo); };
        OK(cb("{\"op\":\"status\",\"n\":1}") && op == hxparse::CHQ_STATUS && n == 1 && !t[0]);
        OK(cb("{\"op\":\"help\",\"s\":\"fell at the ford\"}") && op == hxparse::CHQ_HELP && !strcmp(t, "fell at the ford"));
        OK(cb(" { \"x\":[1,{}], \"op\" : \"answer\" } ") && op == hxparse::CHQ_ANSWER && n == 0);
        OK(cb("{\"op\":\"quick\",\"n\":7}") && op == hxparse::CHQ_QUICK && n == 7);
        OK(cb("{\"op\":\"unmark\",\"s\":\"q1a\"}") && op == hxparse::CHQ_UNMARK && !strcmp(t, "q1a"));
        OK(cb("{\"op\":\"repeat\",\"n\":0}") && op == hxparse::CHQ_REPEAT && n == 0);
        OK(cb("{\"op\":\"mark\",\"n\":2,\"s\":\"Oak\"}") && op == hxparse::CHQ_MARK && std::isnan(la) && std::isnan(lo)); // at the radio
        OK(cb("{\"op\":\"mark\",\"n\":2,\"s\":\"Oak\",\"la\":38.67851,\"lo\":-121.2258}") && n == 2 && la == 38.67851 && lo == -121.2258);
        OK(cb("{\"op\":\"mark\",\"la\":-90,\"lo\":180}") && la == -90 && lo == 180);
        const char *place[] = {"\"la\":1", "\"lo\":1", "\"la\":90.1,\"lo\":1", "\"la\":1,\"lo\":-180.1", "\"la\":\"1\",\"lo\":1", "\"la\":true,\"lo\":1",
                               "\"la\":null,\"lo\":null", "\"la\":1e999,\"lo\":1", "\"la\":1,\"la\":2,\"lo\":1", "\"la\":1,\"lo\":[1]"};
        for (const char *q : place) { const std::string j = std::string("{\"op\":\"mark\",") + q + "}"; OK(!cb(j.c_str()) && op == hxparse::CHQ_NONE && std::isnan(la) && std::isnan(lo)); }
        OK(!cb("{\"op\":\"pos\",\"la\":1,\"lo\":1}") && !cb("{\"op\":\"help\",\"la\":1,\"lo\":1}")); // only a marker has a place
        const char *bad[] = {"{}", "{\"op\":\"join\"}", "{\"op\":\"leave\"}", "{\"op\":\"code\"}", "{\"op\":1}", "{\"op\":\"status\",\"n\":16}",
                             "{\"op\":\"status\",\"n\":-1}", "{\"op\":\"status\",\"n\":1.5}", "{\"op\":\"status\",\"n\":\"1\"}", "{\"op\":\"status\",\"n\":1e30}",
                             "{\"op\":\"status\",\"op\":\"help\"}", "{\"op\":\"help\",\"s\":1}", "{\"op\":\"statusX\"}", "{\"op\":\"STATUS\"}", "[\"status\"]", "",
                             "{\"op\":\"help\",\"s\":\"a\",\"s\":\"b\"}", "{\"op\":\"status\",\"n\":1,\"n\":2}"};
        for (const char *b : bad) { bool r = cb(b); if (r) printf("  chq accepted: %s\n", b); OK(!r && op == hxparse::CHQ_NONE && n == 0 && !t[0]); }
        std::string longs = "{\"op\":\"help\",\"s\":\"" + std::string(80, 'x') + "\"}";
        OK(!cb(longs.c_str()) && !t[0]);
        const char cut[] = "{\"op\":\"help\",\"s\":\"x\"}";
        for (size_t i = 0; i + 1 < sizeof(cut); i++)
            OK(!hxparse::chqBody(cut, cut + i, op, n, t, sizeof(t), la, lo) && op == hxparse::CHQ_NONE);
    }
    { // hx_text: mesh text made well-formed UTF-8 (channel messages, room posts, repeater answers)
        auto wf = [](const std::string &x) { // a strict check, written apart from the cleaner
            for (size_t i = 0; i < x.size();) {
                const unsigned char c = x[i];
                size_t l = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
                if (!l || i + l > x.size())
                    return false;
                uint32_t cp = l == 1 ? c : c & (0x7F >> l);
                for (size_t k = 1; k < l; k++) {
                    if (((unsigned char)x[i + k] & 0xC0) != 0x80)
                        return false;
                    cp = (cp << 6) | (x[i + k] & 0x3F);
                }
                const uint32_t mn[] = {0, 0, 0x80, 0x800, 0x10000};
                if (cp < mn[l] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF) || (l == 1 && cp < 0x20 && cp != '\n') || cp == 0x7f)
                    return false;
                i += l;
            }
            return true;
        };
        const std::string R = "\xEF\xBF\xBD";
        OK(hxtext::clean("hello", 100, true) == "hello");
        OK(hxtext::clean("caf\xC3\xA9 \xF0\x9F\x93\xA1 \xE2\x82\xAC", 100, true) == "caf\xC3\xA9 \xF0\x9F\x93\xA1 \xE2\x82\xAC");
        OK(hxtext::clean("a\xFF" "b", 100, true) == "a" + R + "b");
        OK(hxtext::clean("\xC0\xAF", 100, true) == R + R);                     // overlong '/'
        OK(hxtext::clean("\xE0\x80\xAF", 100, true) == R + R + R);             // overlong, 3 bytes
        OK(hxtext::clean("\xED\xA0\x80", 100, true) == R + R + R);             // a surrogate
        OK(hxtext::clean("\xF4\x90\x80\x80", 100, true) == R + R + R + R);     // past U+10FFFF
        OK(hxtext::clean("x\xF0\x9F\x93", 100, true) == "x" + R + R + R);       // cut off at the end
        OK(hxtext::clean("x\xF0\x9F\x93\xA1", 4, true) == "x" + R + R + R);     // ...or by max
        OK(hxtext::clean("a\tb\rc\nd\x1b" "e\x7f", 100, true) == "a b c\nd e ");
        OK(hxtext::clean("a\nb", 100, false) == "a b");
        OK(hxtext::clean("\xC2\x85" "x", 100, true) == " x");                  // a C1 control
        OK(hxtext::clean(nullptr, 100, true).empty() && hxtext::clean("abc", 0, true).empty());
        // every valid character comes through unchanged (but the C1 controls, and in a name the direction marks)
        int lost = 0;
        for (uint32_t cp = 0x20; cp <= 0x10FFFF; cp++) {
            if (cp == 0x7f || (cp >= 0x80 && cp <= 0x9F) || (cp >= 0xD800 && cp <= 0xDFFF))
                continue;
            char e[5] = {};
            if (cp < 0x80)
                e[0] = (char)cp;
            else if (cp < 0x800)
                e[0] = (char)(0xC0 | (cp >> 6)), e[1] = (char)(0x80 | (cp & 0x3F));
            else if (cp < 0x10000)
                e[0] = (char)(0xE0 | (cp >> 12)), e[1] = (char)(0x80 | ((cp >> 6) & 0x3F)), e[2] = (char)(0x80 | (cp & 0x3F));
            else
                e[0] = (char)(0xF0 | (cp >> 18)), e[1] = (char)(0x80 | ((cp >> 12) & 0x3F)), e[2] = (char)(0x80 | ((cp >> 6) & 0x3F)),
                e[3] = (char)(0x80 | (cp & 0x3F));
            lost += hxtext::clean(e, 4, true) != e;
        }
        OK(lost == 0);
        OK(hxtext::clean("a\xE2\x80\xAE" "b\xE2\x81\xA6" "c\xE2\x80\xA8" "d", 100, false) == "a b c d"); // no RTL override in a name
        OK(hxtext::clean("a\xE2\x80\xAE" "b", 100, true) == "a\xE2\x80\xAE" "b");                          // text keeps it
        char b[6];
        hxtext::cleanInto("ab\xF0\x9F\x93\xA1", 100, b, sizeof(b), false);
        OK(!strcmp(b, "ab"));                                                // not cut through the emoji
        hxtext::cleanInto("\xFF\xFF", 100, b, sizeof(b), false);
        OK(!strcmp(b, "\xEF\xBF\xBD"));
        hxtext::cleanInto("anything", 100, b, 1, false);
        OK(b[0] == 0);
        { // drawable: a name as a font can draw it (the Reach map's boxes)
            auto latin = [](uint32_t c) { return c < 0x180; };                              // like the 10 px font
            auto emoji = [](uint32_t c) { return c < 0x180 || (c >= 0x1F300 && c <= 0x1FAFF) || c == 0xFE0F; }; // 12 px
            const char *nz = "\xC6\x9D\xF0\x9D\x92\x9B\xF0\x9D\x9F\x9E\xE1\xB4\x8B \xC2\xB7 \xF0\x9F\xAA\xB4"; // Ɲ𝒛𝟞ᴋ · 🪴
            OK(hxtext::drawable(nz, latin) == "Nz6K");                          // the plant dropped, then the dot left over
            OK(hxtext::drawable(nz, emoji) == "Nz6K \xC2\xB7 \xF0\x9F\xAA\xB4");
            OK(hxtext::drawable("\xF0\x9F\x97\x9D\xEF\xB8\x8F Key", latin) == "Key");  // 🗝️: the emoji and its selector
            OK(hxtext::drawable("\xF0\x9F\x97\x9D\xEF\xB8\x8F Key", emoji) == "\xF0\x9F\x97\x9D\xEF\xB8\x8F Key");
            OK(hxtext::drawable("\xF0\x9D\x90\x81\xF0\x9D\x90\x8B\xF0\x9D\x90\x94\xF0\x9D\x90\x85\xF0\x9D\x90\x85\xF0\x9D\x90\x92", latin) == "BLUFFS");
            OK(hxtext::drawable("\xEF\xBC\xB3\xEF\xBC\xAD\xEF\xBC\xA6 \xE2\x93\x87\xF0\x9F\x85\xB4\xF0\x9F\x84\xBF", latin) == "SMF REP"); // full width, then Ⓡ, 🅴 and 🄿
            OK(hxtext::drawable("caf\xC3\xA9  \xE4\xB8\xAD\xE6\x96\x87", latin) == "caf\xC3\xA9");  // kept, spaces, CJK dropped
            OK(hxtext::drawable("\xF0\x9F\x90\xB3\xF0\x9F\x90\xB3", latin).empty());  // nothing left: the caller shows a code
            OK(hxtext::drawable("- X -", latin) == "X" && hxtext::drawable("\xC2\xB7", latin).empty());
            OK(hxtext::drawable("a\xC0\xAF" "b\xED\xA0\x80" "c\xF4\x90\x80\x80" "d\xF0\x9F", latin) == "abcd"); // malformed bytes go
            OK(hxtext::drawable(nullptr, latin).empty() && hxtext::drawable("a\tb\x7f", latin) == "ab");
            for (uint32_t c = 0x80; c < 0x110000; c++) { // every character it makes plain is printable ASCII
                const uint32_t a = hxtext::plainOf(c);
                OK(!a || (a > 0x20 && a < 0x7F));
            }
            for (int x = 0; x < 256; x++) // short hostile inputs come out well-formed
                for (int y = 0; y < 256; y++) {
                    const char s3[4] = {(char)x, (char)y, (char)0x80, 0};
                    OK(wf(hxtext::drawable(s3, latin)) && wf(hxtext::drawable(s3, emoji)));
                }
        }
        // every 1- and 2-byte input, and 3-byte ones from a spread of leads, come out well-formed
        for (int x = 0; x < 256; x++)
            for (int y = 0; y < 256; y++) {
                const char s2[3] = {(char)x, (char)y, 0};
                OK(wf(hxtext::clean(s2, 2, true)));
                for (int z : {0x00, 0x41, 0x80, 0x9F, 0xA0, 0xBF, 0xC0, 0xFF}) {
                    const char s3[5] = {(char)x, (char)y, (char)z, (char)0x80, 0};
                    OK(wf(hxtext::clean(s3, 4, true)));
                }
            }
    }
    printf("hx_parse: %d checks passed\n", n);
    return 0;
}
