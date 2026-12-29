// Hoptics Zero: hostile-input tests for the radio link parsers. Build and run with test/run_parse.sh (ASan/UBSan).
// MIT licence, see LICENSE.
#include "hx_link.h"
#include "hx_mt.h"
#include "zero_model.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <unistd.h>

using namespace hz;

static int fails = 0;
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                         \
            fails++;                                                                                                   \
        }                                                                                                              \
    } while (0)

int main()
{
    // SHA-256 known answers
    uint8_t h[32];
    sha256((const uint8_t *)"abc", 3, h);
    CHECK(h[0] == 0xba && h[1] == 0x78 && h[31] == 0xad);
    sha256((const uint8_t *)"", 0, h);
    CHECK(h[0] == 0xe3 && h[31] == 0x55);
    const char *l56 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"; // 56 bytes: the two-block tail
    sha256((const uint8_t *)l56, 56, h);
    CHECK(h[0] == 0x24 && h[1] == 0x8d && h[31] == 0xc1);

    // framer: whole, split, junk, absurd lengths
    {
        Framer f;
        int got = 0;
        auto cb = [&](const uint8_t *, size_t n) { got += (int)n; };
        const uint8_t a[] = {'x', 'y', '>', 2, 0, 7, 8, '>', 1};
        f.feed(a, sizeof(a), cb);
        CHECK(got == 2);
        const uint8_t b[] = {0, 9};
        f.feed(b, sizeof(b), cb);
        CHECK(got == 3);
        const uint8_t c[] = {'>', 0xff, 0xff, '>', 0, 0, '>', 1, 0, 5};
        f.feed(c, sizeof(c), cb);
        CHECK(got == 4);
    }
    // safeText: control characters out, never half a UTF-8 character
    {
        char o[8];
        const uint8_t t[] = {'a', 0x01, 'b', 0xE2, 0x82, 0xAC, 'c', 'd', 'e'};
        safeText(o, sizeof(o), t, sizeof(t));
        CHECK(!strcmp(o, "ab\xE2\x82\xAC" "cd"));
        const uint8_t u[] = {'a', 'b', 'c', 'd', 'e', 0xE2, 0x82, 0xAC};
        safeText(o, 7, u, sizeof(u)); // room for 6: the euro sign doesn't fit and is dropped whole
        CHECK(!strcmp(o, "abcde"));
    }
    // decodePacket: a good advert
    {
        uint8_t raw[200] = {};
        size_t i = 0;
        raw[i++] = (0x04 << 2) | 1;
        raw[i++] = 2; // two one-byte hops
        raw[i++] = 0xAA;
        raw[i++] = 0xBB;
        for (int k = 0; k < 32; k++)
            raw[i++] = (uint8_t)k;
        i += 4 + 64;
        raw[i++] = 0x92;
        int32_t la = 38690000, lo = -121170000;
        memcpy(raw + i, &la, 4);
        memcpy(raw + i + 4, &lo, 4);
        i += 8;
        memcpy(raw + i, "Folsom", 6);
        i += 6;
        hx::Packet p;
        CHECK(decodePacket(raw, i, p));
        CHECK(p.type == hx::PktType::Advert && p.pathLen == 2 && p.hasPos && p.lat == la && !strcmp(p.from, "Folsom"));
        // every truncation of it is either refused or decoded without reading past the end (ASan watches)
        for (size_t n = 0; n < i; n++) {
            uint8_t *cut = (uint8_t *)malloc(n ? n : 1);
            memcpy(cut, raw, n);
            hx::Packet q;
            decodePacket(cut, n, q);
            free(cut);
        }
        const uint8_t badPath[] = {0x05, 0xFF, 1, 2, 3};
        CHECK(!decodePacket(badPath, sizeof(badPath), p));
    }
    // the model: random and truncated frames of every code (no UI attached, no link up)
    {
        ZeroModel m("/tmp/hz-parse-test");
        m.addLink("cap", "tcp:127.0.0.1:1"); // never polled: frames are fed straight in
        m.addLink("usb0", "serial:/dev/null");
        m.injectFrame(7, (const uint8_t *)"\x88", 1); // a link that doesn't exist
        std::mt19937 rng(1234);
        for (int round = 0; round < 200000; round++) {
            const size_t n = rng() % 200;
            uint8_t *f = (uint8_t *)malloc(n ? n : 1);
            for (size_t k = 0; k < n; k++)
                f[k] = (uint8_t)rng();
            if (n)
                f[0] = (uint8_t)(rng() % 3 == 0 ? 0x80 + rng() % 16 : rng() % 26);
            m.injectFrame(0, f, n);
            m.injectFrame(1, f, n);
            free(f);
        }
        CHECK(m.contactCount() <= 2000);
        // data file names can't leave the data directory
        CHECK(!m.saveData("../x", "a"));
        CHECK(!m.saveData("a/b", "a"));
        CHECK(!m.saveData(".hidden", "a"));
        CHECK(m.saveData("chats.json", "{}"));
        std::string back;
        CHECK(m.loadData("chats.json", back) && back == "{}");
        // radio settings outside what the companion allows never leave the Zero (link down: refused anyway)
        hx::Radio r;
        r.freq = 5000;
        CHECK(!m.setRadio(r));
        CHECK(m.joinHashChannel("#Bad Name") == -1);
    }
    // the radio's other settings from its self info: read when the frame is whole, out-of-range modes clamped, a cut
    // frame changes nothing, and an auto-add answer nobody asked for is ignored
    {
        ZeroModel m("/tmp/hz-parse-test");
        m.addLink("cap", "tcp:127.0.0.1:1");
        int32_t v = -1;
        CHECK(!m.getSetting("multi_acks", v) && !m.getSetting("tel_loc", v) && !m.getSetting("add_chat", v));
        std::vector<uint8_t> si = {0x05, 1, 22, 22};
        si.insert(si.end(), 32, 0xAB);                                       // public key
        for (int k = 0; k < 8; k++) si.push_back(0);                         // lat, lon
        si.push_back(1);                                                     // multi acks
        si.push_back(1);                                                     // share position
        si.push_back((uint8_t)(3 | (1 << 2) | (2 << 4)));                    // telemetry: base 3 (junk), loc 1, env 2
        si.push_back(1);                                                     // manual add
        for (int k = 0; k < 8; k++) si.push_back(0);                         // freq, bw
        si.push_back(9), si.push_back(5);                                    // sf, cr
        std::vector<uint8_t> cut(si.begin(), si.begin() + 40);
        m.injectFrame(0, si.data(), si.size()); // nothing asked: ignored
        CHECK(!m.getSetting("multi_acks", v));
        m.awaitForTest(false);
        m.injectFrame(0, cut.data(), cut.size());
        CHECK(!m.getSetting("multi_acks", v));
        m.awaitForTest(false);
        m.injectFrame(0, si.data(), si.size());
        CHECK(m.getSetting("multi_acks", v) && v == 1);
        CHECK(m.getSetting("adv_loc", v) && v == 1);
        CHECK(m.getSetting("tel_base", v) && v == 2); // clamped to "anyone"
        CHECK(m.getSetting("tel_loc", v) && v == 1);
        CHECK(m.getSetting("tel_env", v) && v == 2);
        CHECK(m.getSetting("add_mode", v) && v == 2); // manual, auto-add config unknown
        const uint8_t aa[] = {25, 0xFF, 200};
        m.injectFrame(0, aa, sizeof(aa));
        CHECK(!m.getSetting("add_chat", v) && !m.getSetting("add_hops", v));
        m.awaitForTest(true);
        m.injectFrame(0, aa, 2); // cut
        CHECK(!m.getSetting("add_chat", v));
        m.awaitForTest(true);
        m.injectFrame(0, aa, sizeof(aa));
        CHECK(m.getSetting("add_chat", v) && v == 1);
        CHECK(m.getSetting("add_full", v) && v == 1);
        CHECK(m.getSetting("add_hops", v) && v == 64); // clamped
        CHECK(m.getSetting("add_mode", v) && v == 1);
        CHECK(!m.getSetting("gps", v)); // no GPS has spoken
        CHECK(!m.setSetting("multi_acks", 0)); // link down: refused
        CHECK(!m.setSetting(nullptr, 0) && !m.getSetting(nullptr, v));
    }
    // GPS sentences: good ones read, bad checksums and junk refused
    {
        Gps g("off");
        const char *rmc = "$GNRMC,201530.00,A,3840.2000,N,12110.2000,W,0.1,0.0,041226,,,A*7C";
        // work the right checksum out here, so the test sentence stays readable
        uint8_t cs = 0;
        std::string body(rmc + 1, strchr(rmc, '*'));
        for (char c : body) cs ^= (uint8_t)c;
        char good[128];
        snprintf(good, sizeof(good), "$%s*%02X", body.c_str(), cs);
        CHECK(g.line(good, strlen(good), 1000));
        CHECK(g.state().fix && g.state().lat == 38670000 && g.state().lon == -121170000);
        CHECK(!g.line(rmc, strlen(rmc), 1000) || cs == 0x7C);
        const char *junk[] = {"$", "$GPGGA*", "$GPGGA,,,,*ZZ", "$GPRMC,1,A,9999.9,N,1,E*00", "hello"};
        for (const char *j : junk)
            g.line(j, strlen(j), 1000);
        std::mt19937 rng(9);
        for (int i = 0; i < 100000; i++) {
            char b[100];
            size_t n = rng() % sizeof(b);
            for (size_t k = 0; k < n; k++) b[k] = (char)(rng() % 96 + 32);
            if (n) b[0] = '$';
            g.line(b, n, 1000);
        }
    }
    // packet log lines are written without trouble (names with quotes and backslashes)
    {
        ZeroModel m("/tmp/hz-parse-test");
        m.addLink("cap", "tcp:127.0.0.1:1");
        uint8_t raw[160] = {(0x04 << 2) | 1, 0};
        size_t i = 2 + 32 + 4 + 64;
        raw[i++] = 0x81;
        memcpy(raw + i, "Q\"uo\\te", 7);
        i += 7;
        std::vector<uint8_t> f = {0x88, 20, (uint8_t)-90};
        f.insert(f.end(), raw, raw + i);
        m.injectFrame(0, f.data(), f.size());
    }
    // Meshtastic: a built text packet decodes back; random and cut protobufs never read out of bounds
    {
        std::vector<uint8_t> tr = mtText("hello mesh", 0xFFFFFFFFu, 0, 77);
        // ToRadio.packet (field 1) -> the MeshPacket inside
        Pb r(tr.data(), tr.size());
        uint32_t f, wt;
        uint64_t v;
        const uint8_t *sub = nullptr;
        size_t sl = 0;
        CHECK(r.next(f, wt, v, sub, sl) && f == 1 && wt == 2);
        MtPacket p;
        CHECK(mtDecodePacket(sub, sl, p) && p.port == 1 && p.text == "hello mesh" && p.to == 0xFFFFFFFFu && p.id == 77);
        std::mt19937 rng(77);
        MtLink link("mt0", "mt-serial:/dev/null"); // never opened: frames fed straight in
        for (int i = 0; i < 200000; i++) {
            const size_t n = rng() % 120;
            std::vector<uint8_t> b(n ? n : 1);
            for (auto &x : b)
                x = (uint8_t)rng();
            mtDecodePacket(b.data(), n, p);
            MtNodeInfo ni;
            mtDecodeNodeInfo(b.data(), n, ni);
            if (i % 3 == 0 && n >= 4) {
                b[0] = 0x94, b[1] = 0xC3, b[2] = 0, b[3] = (uint8_t)(n - 4);
            }
            link.feed(b.data(), n);
        }
        for (size_t k = 0; k < sl; k++) // every cut of a good packet
            mtDecodePacket(sub, k, p);
    }
    // names are cut between whole characters, never through an emoji (it showed as a square)
    {
        const char *e = "ab\xF0\x9F\x9F\xA6" "cd"; // "ab", U+1F7E6, "cd"
        CHECK(utf8Cut(e, 2) == "ab" && utf8Cut(e, 3) == "ab" && utf8Cut(e, 5) == "ab" && utf8Cut(e, 6) == "ab\xF0\x9F\x9F\xA6");
        CHECK(utf8Cut(e, 100) == e && utf8Cut("", 4).empty() && utf8Cut("\x80\x80\x80", 1).empty());
    }
    // a NaN or infinite SNR from a Meshtastic radio reads as 0 (found by the fuzzer: it reached an int cast)
    {
        const uint8_t nan[] = {0x45, 0x00, 0x00, 0xC0, 0x7F}, inf[] = {0x45, 0x00, 0x00, 0x80, 0x7F};
        MtPacket a, b;
        mtDecodePacket(nan, sizeof(nan), a);
        mtDecodePacket(inf, sizeof(inf), b);
        CHECK(a.snr == 0 && b.snr == 0);
    }
    // a serial port that isn't there is reported once, not on every retry (unplugged, it wrote a line every 5 s)
    {
        fflush(stderr);
        const int keep = dup(2);
        FILE *cap = tmpfile();
        CHECK(keep >= 0 && cap);
        if (keep >= 0 && cap) {
            dup2(fileno(cap), 2);
            {
                MtLink mt("mt0", "mt-serial:/dev/hoptics-test-no-such-port");
                CompanionLink usb("usb0", "serial:/dev/hoptics-test-no-such-port");
                for (uint32_t ms = 0; ms < 600000; ms += 1000) { // ten minutes of retries
                    mt.poll(ms);
                    usb.poll(ms);
                }
                CHECK(!mt.up() && !usb.up());
            }
            fflush(stderr);
            dup2(keep, 2);
            rewind(cap);
            int said = 0;
            char row[256];
            while (fgets(row, sizeof(row), cap))
                said += strstr(row, "can't open") != nullptr;
            CHECK(said == 2); // one line for each link
        }
        if (keep >= 0)
            close(keep);
        if (cap)
            fclose(cap);
    }
    printf(fails ? "%d FAILED\n" : "parse tests: ok\n", fails);
    return fails ? 1 : 0;
}
