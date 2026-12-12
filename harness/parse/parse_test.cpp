// The web server's text helpers (hoptics/net/hx_parse): card paths from the page, %-escapes, and JSON read a field at a
// time, including what a hostile page could send. Run: bash harness/parse/run.sh (ASan/UBSan, exits non-zero on failure)
#include "hx_parse.h"
#include "hx_litecmd.h"
#include "hx_usbframe.h"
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

    { // the USB companion's port (hx_usbframe.h): the apps' frames and the setup lines on one cable, kept apart, and
      // never stuck whatever arrives
        using namespace hxusbframe;
        struct Run {
            Split sp;
            std::vector<std::vector<uint8_t>> frames;
            std::vector<std::string> lines;
            uint32_t ms = 0;
            // bytes as they come, 1 ms apart; a line is taken as soon as it is ready (as hx_lite.cpp does)
            void bytes(const std::string &s)
            {
                for (unsigned char c : s) {
                    const Got g = sp.feed(c, ++ms);
                    if (g == Got::FRAME)
                        frames.emplace_back(sp.frame, sp.frame + sp.frameLen());
                    if (g == Got::LINE) {
                        char b[200];
                        if (sp.takeLine(b, sizeof(b)))
                            lines.emplace_back(b);
                    }
                }
            }
            void quiet(uint32_t gap) { sp.idle(ms += gap); } // nothing waiting for this long
        };
        auto frame = [](const std::string &body) {
            std::string f = "<";
            f += (char)(body.size() & 0xFF);
            f += (char)(body.size() >> 8);
            return f + body;
        };
        {
            Run r;
            r.bytes(frame("\x01\x02\x03"));
            OK(r.frames.size() == 1 && r.frames[0] == std::vector<uint8_t>({1, 2, 3}));
            r.bytes("hx status\r\n");
            OK(r.lines.size() == 1 && r.lines[0] == "hx status");
            // a frame whose bytes look like text, and a line holding '<': each stays what it is
            r.bytes(frame(std::string("hx web on\n<\x00\x05", 13)));
            OK(r.frames.size() == 2 && r.frames[1].size() == 13 && r.lines.size() == 1);
            r.bytes("hx ssid a<b\n");
            OK(r.lines.size() == 2 && r.lines[1] == "hx ssid a<b" && r.frames.size() == 2);
            // interleaved without a gap, back to back
            r.bytes(frame("A") + "hx help\n" + frame("B") + frame("C"));
            OK(r.frames.size() == 5 && r.lines.size() == 3 && r.lines[2] == "hx help");
        }
        { // the longest frame the companion takes, and one past it (dropped whole, never cut short)
            Run r;
            r.bytes(frame(std::string(FRAME_MAX, 'x')));
            OK(r.frames.size() == 1 && r.frames[0].size() == FRAME_MAX);
            r.bytes(frame(std::string(FRAME_MAX + 1, 'y')) + frame("ok"));
            OK(r.frames.size() == 2 && r.frames[1] == std::vector<uint8_t>({'o', 'k'})); // and in step after it
        }
        { // lengths that can't be a frame: 0 and past MAX_IN. Waiting for '<' again at once, so the next frame is read
            Run r;
            r.bytes(std::string("<\x00\x00", 3) + frame("a"));
            OK(r.frames.size() == 1 && r.frames[0][0] == 'a');
            r.bytes(std::string("<\xff\xff") + frame("b"));
            OK(r.frames.size() == 2 && r.frames[1][0] == 'b');
            r.bytes(std::string("<\x01\x04") + frame("c")); // 1025
            OK(r.frames.size() == 3);
            OK(r.sp.dropped == 3);
        }
        { // a frame that stops part way (a pulled cable) is dropped after the gap, and the next one is read
            Run r;
            r.bytes(std::string("<\x10\x00", 3) + "abc");
            r.quiet(GAP_MS / 2);
            OK(r.sp.st == Split::BODY); // not yet: the rest may still come
            r.quiet(GAP_MS + 1);
            OK(r.sp.st == Split::IDLE && r.sp.dropped == 1);
            r.bytes(frame("next"));
            OK(r.frames.size() == 1 && r.frames[0].size() == 4);
            // a big promised length (under MAX_IN) only holds things up until the gap
            r.bytes(std::string("<\xff\x03"));
            r.quiet(GAP_MS + 1);
            r.bytes(frame("after"));
            OK(r.frames.size() == 2);
        }
        { // the gap is silence with nothing waiting, never time spent busy: a slow loop doesn't drop a frame
            Split sp;
            const std::string f = std::string("<\x03\x00", 3) + "xyz";
            uint32_t t = 0;
            OK(sp.feed((uint8_t)f[0], t) == Got::NOTHING);
            t += 5000; // the loop was away for five seconds; the bytes were waiting the whole time
            for (size_t i = 1; i + 1 < f.size(); i++)
                OK(sp.feed((uint8_t)f[i], t) == Got::NOTHING);
            OK(sp.feed((uint8_t)f.back(), t) == Got::FRAME && sp.frameLen() == 3);
        }
        { // lines: only "hx", printable, a password wiped, a half line dropped after the gap
            Run r;
            r.bytes("hello\nhxx\nset name x\r\n"); // "hxx" is ours to answer (hx_litecmd says UNKNOWN); the rest are not lines
            OK(r.lines.size() == 1 && r.lines[0] == "hxx");
            r.bytes("hx pass abc\x01" "def\n"); // a control byte: not typed, dropped
            OK(r.lines.size() == 1);
            for (char c : r.sp.line.buf)
                OK(c == 0);
            r.bytes("hx pass half");
            r.quiet(GAP_MS + 1);
            OK(r.sp.st == Split::IDLE);
            for (char c : r.sp.line.buf)
                OK(c == 0); // a half-typed password doesn't stay either
            r.bytes(std::string(500, 'h') + "x status\n"); // a run of 'h': only the last one starts the line
            OK(r.lines.size() == 2 && r.lines[1] == "hx status");
            r.bytes("hx " + std::string(300, 'z') + "\nhx newpin\n"); // too long: dropped whole, then read on
            OK(r.lines.size() == 3 && r.lines[2] == "hx newpin");
            r.bytes("h" + frame("F")); // an 'h' then a frame: the frame is still read
            OK(r.frames.size() == 1 && r.frames[0][0] == 'F');
        }
        { // a line waiting to be taken: the next line isn't started over it, and frames still come through
            Split sp;
            uint32_t t = 0;
            for (char c : std::string("hx status\n"))
                sp.feed((uint8_t)c, ++t);
            OK(sp.lineReady);
            int frames = 0;
            for (char c : std::string("hx newpin\n") + frame("q"))
                frames += sp.feed((uint8_t)c, ++t) == Got::FRAME;
            char b[8];
            OK(frames == 1 && sp.takeLine(b, sizeof(b)) && !strcmp(b, "hx stat")); // cut to fit the caller's buffer
            OK(!sp.takeLine(b, sizeof(b)) && !sp.takeLine(nullptr, 4) && !sp.takeLine(b, 0));
            for (char c : sp.line.buf)
                OK(c == 0);
        }
        { // anything at all, in any order, any gaps: in step afterwards (one clean frame after a gap is always read)
            uint32_t seed = 12345;
            auto rnd = [&]() { return seed = seed * 1103515245u + 12345u, (seed >> 16) & 0x7fff; };
            for (int trial = 0; trial < 2000; trial++) {
                Run r;
                const int len = rnd() % 600;
                std::string junk;
                for (int i = 0; i < len; i++)
                    junk += (char)(rnd() % 4 == 0 ? "<hx\n"[rnd() % 4] : rnd() & 0xFF);
                r.bytes(junk);
                if (r.sp.lineReady) {
                    char b[200];
                    r.sp.takeLine(b, sizeof(b));
                }
                r.quiet(GAP_MS + 1);
                OK(r.sp.st == Split::IDLE);
                const size_t before = r.frames.size();
                r.bytes(frame("sync"));
                OK(r.frames.size() == before + 1 && r.frames.back().size() == 4);
            }
        }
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
        OK(sb("{\"hash\":0}") && st.hash == 0);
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
    printf("hx_parse: %d checks passed\n", n);
    return 0;
}
