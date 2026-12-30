// Host tests for m7/src/HopticsPure.h: the forward-filter and mesh-link parsers, with hostile input.
// Build: g++ -std=c++17 -O1 -g -fsanitize=address,undefined -I../src pure_test.cpp && ./a.out
#include "HopticsPure.h"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include <string>

static int fails = 0, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

// a stand-in MAC for the tests (not cryptographic): mixes the key and every byte
static void fakeHmac(const uint8_t key[32], const uint8_t* m, size_t n, uint8_t out[32]) {
  uint32_t h = 2166136261u;
  for (int i = 0; i < 32; i++) h = (h ^ key[i]) * 16777619u;
  for (size_t i = 0; i < n; i++) h = (h ^ m[i]) * 16777619u;
  for (int i = 0; i < 32; i++) { h = (h ^ (uint32_t)i) * 16777619u; out[i] = (uint8_t)(h >> 24); }
}

static void loginGuard() {
  hxp::LoginGuard g;
  uint32_t t = 0xFFFFF000u;   // the clock wraps part way through
  for (int i = 0; i < 4; i++) { g.wrong(1, t); CHECK(!g.locked(1, t)); }
  g.wrong(1, t);
  CHECK(g.locked(1, t) && g.locked(1, t + 29999) && !g.locked(1, t + 30001));
  CHECK(!g.locked(2, t));                       // the owner, at another address, still gets in
  t += 30001;
  for (int i = 0; i < 5; i++) g.wrong(1, t);
  CHECK(g.locked(1, t + 59999) && !g.locked(1, t + 60001));   // twice as long the second time
  g.right(1);
  CHECK(!g.locked(1, t));
  for (int i = 0; i < 4; i++) g.wrong(1, t);
  CHECK(!g.locked(1, t));                       // and the count starts again after a right one
  hxp::LoginGuard h;                            // many made-up addresses: the ones past the table share a wait
  for (uint32_t ip = 1; ip <= 16; ip++) h.wrong(ip, 1000);
  for (uint32_t ip = 100; ip < 105; ip++) h.wrong(ip, 1000);
  CHECK(h.locked(999, 1001) && !h.locked(3, 1001));
  CHECK(!h.locked(999, 1000 + 3 * 3600 * 1000));   // forgotten after a while
  hxp::LoginGuard m;                            // the wait stops growing at about an hour
  t = 1;
  for (int k = 0; k < 300; k++) { for (int i = 0; i < 5; i++) m.wrong(7, t); CHECK(m.locked(7, t) && !m.locked(7, t + (30000u << 7) + 1)); t += (30000u << 7) + 1; }
}

// dates in a server's reply: right up to 2100 (a 32-bit long runs out in 2038), 0 for anything else
static void isoTime() {
  const struct { const char* s; uint32_t t; } c[] = {{"2026-12-25T07:00:00Z", 1798182000u}, {"2038-01-19T03:14:08Z", 2147483648u}, {"2099-01-01T00:00:00Z", 4070908800u}, {"2100-12-31T23:59:59Z", 4133980799u}, {"2101-01-01T00:00:00Z", 0u}, {"9999-12-31T23:59:59Z", 0u}, {"2019-12-31T23:59:59Z", 0u}, {"2026-13-01T00:00:00Z", 0u}};
  for (const auto& x : c) CHECK(hxp::isoTime(x.s) == x.t);
  CHECK(!hxp::isoTime(nullptr) && !hxp::isoTime("") && !hxp::isoTime("soon"));
}

int main() {
  loginGuard();
  isoTime();
  uint32_t v;
  CHECK(hxp::parseUintZ("0", 0, 50, &v) && v == 0);
  CHECK(hxp::parseUintZ("50", 0, 50, &v) && v == 50);
  CHECK(!hxp::parseUintZ("51", 0, 50, &v));
  CHECK(!hxp::parseUintZ("-1", 0, 50, &v));
  CHECK(!hxp::parseUintZ("", 0, 50, &v));
  CHECK(!hxp::parseUintZ("4294967296", 0, 0xFFFFFFFF, &v));
  CHECK(!hxp::parseUintZ("1 ", 0, 5, &v));
  CHECK(!hxp::parseUintZ(nullptr, 0, 5, &v));

  uint8_t caps[16];
  CHECK(hxp::parseCaps("", caps) && caps[0] == 0);
  CHECK(hxp::parseCaps("6,0,20", caps) && caps[0] == 6 && caps[2] == 20 && caps[3] == 0);
  CHECK(hxp::parseCaps(",,,,4", caps) && caps[4] == 4);
  CHECK(!hxp::parseCaps("251", caps));
  CHECK(!hxp::parseCaps("1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17", caps));
  CHECK(!hxp::parseCaps("a", caps));

  uint8_t ids[16][3], lens[16], n = 99;
  CHECK(hxp::parseBlock("", ids, lens, &n) && n == 0);
  CHECK(hxp::parseBlock("a1,B2c3,0a0b0c", ids, lens, &n) && n == 3 && lens[1] == 2 && ids[1][0] == 0xb2 && ids[2][2] == 0x0c);
  CHECK(!hxp::parseBlock("abc", ids, lens, &n));
  CHECK(!hxp::parseBlock("zz", ids, lens, &n));
  CHECK(!hxp::parseBlock("0a0b0c0d", ids, lens, &n));
  CHECK(!hxp::parseBlock("a1,a1,a1,a1,a1,a1,a1,a1,a1,a1,a1,a1,a1,a1,a1,a1,a1", ids, lens, &n));
  hxp::parseBlock("a1,b2c3", ids, lens, &n);
  const uint8_t p1[] = {0xa1, 0x00, 0x00}, p2[] = {0xb2, 0xc3, 0x99}, p3[] = {0xb2, 0x00, 0x00};
  CHECK(hxp::blocked(p1, 1, ids, lens, n));
  CHECK(hxp::blocked(p2, 3, ids, lens, n));
  CHECK(!hxp::blocked(p3, 2, ids, lens, n));
  CHECK(hxp::blocked(p3, 1, ids, lens, n));   // a 1-byte path ID can only be compared on its one byte
  CHECK(!hxp::blocked(nullptr, 1, ids, lens, n));

  uint8_t key[32];
  CHECK(hxp::parseKey("00112233445566778899aabbccddeeff00112233445566778899AABBCCDDEEFF", key) && key[15] == 0xff);
  CHECK(!hxp::parseKey("0011", key));
  CHECK(!hxp::parseKey("g0112233445566778899aabbccddeeff00112233445566778899aabbccddeeff", key));
  CHECK(!hxp::parseKey("00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff0", key));

  // link frames (v2)
  const uint32_t now = 1790000000u;
  uint8_t pkt[40];
  for (int i = 0; i < 40; i++) pkt[i] = (uint8_t)i;
  uint8_t fr[400];
  hxp::LinkHdr h = {hxp::KIND_PACKET, now, 7, {1, 2, 3, 4}};
  size_t fl = hxp::linkSeal(key, fakeHmac, h, pkt, sizeof(pkt), fr, sizeof(fr));
  CHECK(fl == hxp::kLinkHead + 40 + hxp::kLinkMac);
  hxp::LinkHdr g; const uint8_t* op; size_t ol;
  CHECK(hxp::linkOpen(key, fakeHmac, now + 30, fr, fl, &g, &op, &ol) == hxp::LINK_OK && ol == 40 && g.counter == 7 &&
        g.sender[3] == 4 && g.kind == hxp::KIND_PACKET && !memcmp(op, pkt, 40));
  CHECK(hxp::linkOpen(key, fakeHmac, now + 500, fr, fl, &g, &op, &ol) == hxp::LINK_OLD);
  CHECK(hxp::linkOpen(key, fakeHmac, 1000, fr, fl, &g, &op, &ol) == hxp::LINK_OLD);   // no clock yet
  uint8_t key2[32]; memcpy(key2, key, 32); key2[0] ^= 1;
  CHECK(hxp::linkOpen(key2, fakeHmac, now, fr, fl, &g, &op, &ol) == hxp::LINK_MAC);
  for (size_t i = 0; i < fl; i++) {   // every single-byte change is refused
    fr[i] ^= 0x40;
    CHECK(hxp::linkOpen(key, fakeHmac, now, fr, fl, &g, &op, &ol) != hxp::LINK_OK);
    fr[i] ^= 0x40;
  }
  CHECK(hxp::linkOpen(key, fakeHmac, now, fr, fl - 1, &g, &op, &ol) == hxp::LINK_LEN);
  CHECK(hxp::linkOpen(key, fakeHmac, now, fr, 5, &g, &op, &ol) == hxp::LINK_SHORT);
  CHECK(hxp::linkSeal(key, fakeHmac, h, pkt, 0, fr, sizeof(fr)) == 0);       // a packet frame needs data
  CHECK(hxp::linkSeal(key, fakeHmac, h, pkt, 40, fr, 50) == 0);               // doesn't fit
  hxp::LinkHdr hb = {hxp::KIND_HEARTBEAT, now, 8, {9, 9, 9, 9}};
  CHECK(hxp::linkSeal(key, fakeHmac, hb, pkt, 3, fr, sizeof(fr)) == 0);       // a heartbeat carries nothing
  fl = hxp::linkSeal(key, fakeHmac, hb, nullptr, 0, fr, sizeof(fr));
  CHECK(fl == hxp::kLinkHead + hxp::kLinkMac);
  CHECK(hxp::linkOpen(key, fakeHmac, now, fr, fl, &g, &op, &ol) == hxp::LINK_OK && g.kind == hxp::KIND_HEARTBEAT && ol == 0);
  hxp::LinkHdr bad = {7, now, 1, {0}};
  CHECK(hxp::linkSeal(key, fakeHmac, bad, nullptr, 0, fr, sizeof(fr)) == 0);  // unknown kind

  // duty-cycle law by frequency and bandwidth
  CHECK(hxp::dutyLimitPermille(869.525f, 250) == 100);   // EU narrow/standard presets: sub-band P, 10 %
  CHECK(hxp::dutyLimitPermille(869.618f, 62.5f) == 100);
  CHECK(hxp::dutyLimitPermille(869.6f, 250) == 1);       // spills out of P: strictest
  CHECK(hxp::dutyLimitPermille(868.1f, 125) == 10);      // sub-band M, 1 %
  CHECK(hxp::dutyLimitPermille(869.0f, 125) == 1);       // sub-band N, 0.1 %
  CHECK(hxp::dutyLimitPermille(866.0f, 125) == 10);
  CHECK(hxp::dutyLimitPermille(864.0f, 125) == 1);
  CHECK(hxp::dutyLimitPermille(869.3f, 62.5f) == 1);     // gap between N and P
  CHECK(hxp::dutyLimitPermille(433.875f, 250) == 100);
  CHECK(hxp::dutyLimitPermille(910.525f, 250) == 0);     // US / AU 915: no duty-cycle rule enforced here
  CHECK(hxp::dutyLimitPermille(0, 250) == 1);
  CHECK(hxp::dutyLimitPermille(869.525f, 0) == 1);
  CHECK(hxp::dutyLimitPermille(1e30f, 250) == 1);

  // link server names
  CHECK(hxp::hostOk("mqtt.example.org") && hxp::hostOk("10.0.0.5"));
  CHECK(!hxp::hostOk("") && !hxp::hostOk("-a.com") && !hxp::hostOk("a..com") && !hxp::hostOk("A.com") && !hxp::hostOk("a b"));
  CHECK(!hxp::hostOk("a/b") && !hxp::hostOk("x:1") && !hxp::hostOk(nullptr));
  CHECK(hxp::publicBroker("broker.hivemq.com") && !hxp::publicBroker("mqtt.example.org"));
  CHECK(hxp::credOk("bluffs", 1, 48) && !hxp::credOk("a b", 1, 48) && !hxp::credOk("", 1, 48) && !hxp::credOk("x\"y", 1, 48));
  CHECK(!hxp::credOk("short", 8, 64));

  hxp::Ring<4> ring;
  ring.add(5); ring.add(0);
  CHECK(ring.has(5) && ring.has(0) && !ring.has(6));
  for (int i = 10; i < 14; i++) ring.add(i);
  CHECK(!ring.has(5));

  // token bucket: starts full, then refills at cap a minute
  hxp::Bucket b = {0, 0};
  int got = 0;
  for (int i = 0; i < 20; i++) got += hxp::bucketTake(b, 6, 1000);
  CHECK(got == 6);
  CHECK(!hxp::bucketTake(b, 6, 5000));
  CHECK(hxp::bucketTake(b, 6, 11100));      // ten seconds later: one more
  CHECK(hxp::bucketTake(b, 0, 11100));      // no cap
  hxp::Bucket w = {0, 0};                     // across millis() wrapping
  for (int i = 0; i < 6; i++) CHECK(hxp::bucketTake(w, 6, 0xFFFFF000u));
  CHECK(!hxp::bucketTake(w, 6, 0xFFFFF100u));
  CHECK(hxp::bucketTake(w, 6, 0x00002000u));  // about 12 s later, past the wrap


  // weekly restart time-zone plan
  {
    hxp::TzPlan tp;
    CHECK(hxp::parseTzPlan("-480", &tp) && tp.off0 == -480 && tp.n == 0);
    CHECK(hxp::parseTzPlan("-480,1804327200:-420,1825491600:-480", &tp) && tp.n == 2 && tp.at[0] == 1804327200u && tp.off[0] == -420 && tp.off[1] == -480);
    CHECK(hxp::tzOffsetAt(tp, 1804327199u) == -480 && hxp::tzOffsetAt(tp, 1804327200u) == -420 && hxp::tzOffsetAt(tp, 1825491600u) == -480);
    CHECK(hxp::parseTzPlan("330", &tp) && tp.off0 == 330);
    CHECK(!hxp::parseTzPlan("", &tp));
    CHECK(!hxp::parseTzPlan("-841", &tp));
    CHECK(!hxp::parseTzPlan("841", &tp));
    CHECK(!hxp::parseTzPlan("--5", &tp));
    CHECK(!hxp::parseTzPlan("-480,", &tp));
    CHECK(!hxp::parseTzPlan("-480,1804327200", &tp));
    CHECK(!hxp::parseTzPlan("-480,1804327200:", &tp));
    CHECK(!hxp::parseTzPlan("-480,1825491600:-420,1804327200:-480", &tp));   // not increasing
    CHECK(!hxp::parseTzPlan("-480,1600000000:-420", &tp));                   // before 2023
    CHECK(!hxp::parseTzPlan("-480,1804327200:-420,1804327300:-480,1804327400:-420,1804327500:-480,1804327600:-420", &tp));  // 5 changes
    CHECK(!hxp::parseTzPlan("-480,18043x7200:-420", &tp));
    hxp::TzPlan bad;
    memset(&bad, 0xff, sizeof(bad));
    CHECK(hxp::tzOffsetAt(bad, 1800000000u) == -1 || hxp::tzOffsetAt(bad, 1800000000u) == 0);  // garbage stays bounded
    // Sunday 2027-03-14 03:10 local (UTC-7 after the change) = 10:10 UTC
    CHECK(hxp::weeklyDue(1805019000u, -420, 0, 3));
    CHECK(!hxp::weeklyDue(1805019000u, -480, 0, 3));
    CHECK(!hxp::weeklyDue(1805019000u + 1800, -420, 0, 3));   // 03:40: past the half hour
    CHECK(!hxp::weeklyDue(0, -840, 0, 0));
  }

  // HTTPS front door: reply headers rewritten for keep-alive
  {
    char out[1100];
    bool keep = false;
    uint32_t clen = 0;
    const char* h1 = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 12\r\nConnection: close\r\n\r\n";
    size_t n1 = strlen(h1);
    CHECK(hxp::headerEnd(h1, n1) == n1);
    size_t o = hxp::rewriteHeader(h1, n1, out, sizeof(out), &keep, &clen);
    std::string r1(out, o);
    CHECK(o && keep && r1.find("Connection: close") == std::string::npos && r1.find("Connection: keep-alive\r\n") != std::string::npos &&
          r1.compare(r1.size() - 4, 4, "\r\n\r\n") == 0 && r1.find("Content-Length: 12\r\n") != std::string::npos);
    CHECK(clen == 12);
    const char* h2 = "HTTP/1.1 200 OK\r\ntransfer-encoding: Chunked\r\nCONNECTION: Close\r\n\r\n";   // chunked: close
    o = hxp::rewriteHeader(h2, strlen(h2), out, sizeof(out), &keep, &clen);
    CHECK(o && !keep && clen == 0 && std::string(out, o).find("CONNECTION") == std::string::npos);
    const char* h7 = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nContent-Length: 9\r\n\r\n";   // two lengths: close
    o = hxp::rewriteHeader(h7, strlen(h7), out, sizeof(out), &keep, &clen);
    CHECK(o && !keep);
    const char* h8 = "HTTP/1.1 200 OK\r\nContent-Length: 5x\r\n\r\n";
    o = hxp::rewriteHeader(h8, strlen(h8), out, sizeof(out), &keep, &clen);
    CHECK(o && !keep);
    const char* h9 = "HTTP/1.1 200 OK\r\nContent-Length: 99999999999\r\n\r\n";
    o = hxp::rewriteHeader(h9, strlen(h9), out, sizeof(out), &keep, &clen);
    CHECK(o && !keep);
    const char* h10 = "HTTP/1.1 204 No Content\r\nContent-Length:0\r\n\r\n";
    o = hxp::rewriteHeader(h10, strlen(h10), out, sizeof(out), &keep, &clen);
    CHECK(o && keep && clen == 0 && std::string(out, o).find("timeout=10") != std::string::npos);
    CHECK(hxp::rewriteHeader("garbage\r\n\r\n", 11, out, sizeof(out), &keep, &clen) == 0);
    const char* h3 = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n";   // no length: must close
    o = hxp::rewriteHeader(h3, strlen(h3), out, sizeof(out), &keep, &clen);
    CHECK(o && !keep && std::string(out, o).find("Connection: close\r\n\r\n") != std::string::npos);
    const char* h4 = "HTTP/1.1 101 Switching Protocols\r\nContent-Length: 0\r\nUpgrade: websocket\r\n\r\n";
    o = hxp::rewriteHeader(h4, strlen(h4), out, sizeof(out), &keep, &clen);
    CHECK(o == 0 && !keep);   // 101 passed on unchanged by the caller
    const char* h5 = "HTTP/1.1 200 OK\r\nContent-Length: 5";   // not whole
    CHECK(hxp::headerEnd(h5, strlen(h5)) == 0);
    CHECK(hxp::rewriteHeader(h5, strlen(h5), out, sizeof(out), &keep, &clen) == 0 && !keep);
    CHECK(hxp::rewriteHeader(h1, n1, out, 20, &keep, &clen) == 0);   // doesn't fit
    const char* h6 = "HTTP/1.1 308 Permanent Redirect\r\nLocation: https://x/\r\nContent-Length: 11\r\nKeep-Alive: timeout=5\r\n\r\n";
    o = hxp::rewriteHeader(h6, strlen(h6), out, sizeof(out), &keep, &clen);
    CHECK(o && keep && std::string(out, o).find("timeout=5") == std::string::npos);
    CHECK(hxp::headerEnd("\r\n\r\n", 4) == 4 && hxp::headerEnd("ab", 2) == 0 && hxp::headerEnd("", 0) == 0);
  }
  // random hostile input: nothing may crash or read out of bounds (ASan/UBSan watch)
  std::mt19937 rng(1);
  for (int it = 0; it < 200000; it++) {
    const size_t len = rng() % 320;
    std::vector<uint8_t> buf(len ? len : 1);
    for (auto& x : buf) x = (uint8_t)rng();
    if (len >= 4 && rng() % 2) memcpy(buf.data(), "HXL2", 4);
    if (len >= 18 && rng() % 2) buf[17] = (uint8_t)(len - hxp::kLinkHead - hxp::kLinkMac);
    if (len >= 5 && rng() % 2) buf[4] = (uint8_t)(rng() % 3);
    hxp::linkOpen(key, fakeHmac, now, buf.data(), len, &g, &op, &ol);
    std::string s(len % 200, ' ');
    for (auto& ch : s) ch = "0123456789abcdefg,-x "[rng() % 21];
    hxp::parseCaps(s.c_str(), caps);
    hxp::parseBlock(s.c_str(), ids, lens, &n);
    hxp::parseKey(s.c_str(), key2);
    hxp::parseUintZ(s.c_str(), 0, 100, &v);
    hxp::hostOk(s.c_str());
    hxp::credOk(s.c_str(), 1, 64);
    {
      std::string hh(len % 300, ' ');
      for (auto& ch : hh) ch = "HTP/1. 2010\r\n:CcLlKkAa-"[rng() % 24];
      if (rng() % 3 == 0 && hh.size() > 4) hh.replace(hh.size() - 4, 4, "\r\n\r\n");
      char ob[200];
      bool kk;
      uint32_t cl2;
      const size_t he = hxp::headerEnd(hh.data(), hh.size());
      if (he > hh.size()) fails++;
      const size_t ol = hxp::rewriteHeader(hh.data(), he ? he : hh.size(), ob, sizeof(ob), &kk, &cl2);
      if (ol > sizeof(ob)) fails++;
    }
    {
      std::string z(len % 100, ' ');
      for (auto& ch : z) ch = "0123456789,:-8"[rng() % 14];
      hxp::TzPlan fz;
      if (hxp::parseTzPlan(z.c_str(), &fz)) { const int o = hxp::tzOffsetAt(fz, (uint32_t)rng()); if (o < -840 || o > 840) fails++; }
    }
    hxp::dutyLimitPermille((float)(rng() % 2000000) / 1000.0f, (float)(rng() % 3000) / 10.0f);
  }
  {  // Reach: only the known lookups, and nothing from the page reaches the address unchecked
    char p[hxp::kReachPath];
    const char* H = "8F31c02a77de41b9";
    const std::string K(64, 'a');
    CHECK(hxp::reachPath("packet", H, 0, p, sizeof(p)) && !strcmp(p, "/api/packets?hash=8F31c02a77de41b9&limit=1"));
    CHECK(hxp::reachPath("traces", H, 0, p, sizeof(p)) && !strcmp(p, "/api/traces/8F31c02a77de41b9"));
    CHECK(hxp::reachPath("links", K.c_str(), 3, p, sizeof(p)) && std::string(p) == "/api/nodes/" + K + "/reach?days=3");
    CHECK(hxp::reachPath("adverts", K.c_str(), 0, p, sizeof(p)));
    CHECK(hxp::reachPath("observers", "", 0, p, sizeof(p)));
    CHECK(hxp::reachPath("hops", "A4,7C21,0A1b2C", 0, p, sizeof(p)) && !strcmp(p, "/api/resolve-hops?hops=A4,7C21,0A1b2C"));
    CHECK(hxp::reachPath("find", "Bob's G2/../&x=1", 0, p, sizeof(p)) && !strcmp(p, "/api/nodes/search?q=Bob%27s%20G2%2F%2E%2E%2F%26x%3D1"));
    for (const char* bad : {"", "8F31", "8F31c02a77de41b9a", "8F31c02a77de41bg", "../../../../../e", "8F31c02a77de41b?"}) CHECK(!hxp::reachPath("traces", bad, 0, p, sizeof(p)) && !p[0]);
    for (const char* bad : {"", ",", "A4,", ",A4", "A", "A4A", "A4A4A4A4", "A4 ,B5", "A4,,B5", "A4&x"}) CHECK(!hxp::reachPath("hops", bad, 0, p, sizeof(p)) && !p[0]);
    for (int d : {-1, 0, 8, 300}) CHECK(!hxp::reachPath("links", K.c_str(), d, p, sizeof(p)));
    for (const char* bad : {"", "a", "a\nb", "a\x7f"}) CHECK(!hxp::reachPath("find", bad, 0, p, sizeof(p)));
    CHECK(!hxp::reachPath("find", std::string(65, 'x').c_str(), 0, p, sizeof(p)));
    CHECK(hxp::reachPath("find", std::string(64, '\xff').c_str(), 0, p, sizeof(p)));
    CHECK(!hxp::reachPath("stats", "", 0, p, sizeof(p)) && !hxp::reachPath("", "", 0, p, sizeof(p)) && !hxp::reachPath("packet", H, 0, p, 100));
    std::string many = "A1B2C3", more;
    for (int i = 1; i < 60; i++) many += ",A1B2C3";
    CHECK(hxp::reachPath("hops", many.c_str(), 0, p, sizeof(p)));
    CHECK(!hxp::reachPath("hops", (many + ",A1").c_str(), 0, p, sizeof(p)));
    const char* kinds[] = {"packet", "traces", "adverts", "observers", "links", "hops", "find"};
    for (int it = 0; it < 200000; it++) {
      std::string a(rng() % 90, ' ');
      for (auto& ch : a) ch = "0123456789abcdefABCDEF,,%/?&.g\n\xc3"[rng() % 32];
      if (hxp::reachPath(kinds[rng() % 7], a.c_str(), (int)(rng() % 10), p, sizeof(p)))
        if (strncmp(p, "/api/", 5) || strlen(p) >= sizeof(p) || strpbrk(p, " \n#") || strstr(p, "..")) fails++;
    }
  }
  {   // chunked bodies: any split, in place; then damaged ones, which must stay inside their buffer
    const auto run = [&](const std::string& in, size_t step, std::string& got) {
      hxp::Dechunk d;
      got.clear();
      for (size_t i = 0; i < in.size(); i += step) {
        const size_t n = std::min(step, in.size() - i);
        std::vector<uint8_t> b(in.begin() + i, in.begin() + i + n);
        const size_t w = d.feed(b.data(), n, b.data());
        if (w > n) { fails++; break; }
        got.append((const char*)b.data(), w);
      }
      return d;
    };
    std::string g;
    const std::string ok = "5\r\nhello\r\n1;x=y\r\n!\r\n00A\r\n0123456789\r\n0\r\nX-T: 1\r\n\r\n";
    for (size_t s = 1; s <= ok.size(); s++) { const auto d = run(ok, s, g); CHECK(d.state == hxp::Dechunk::DONE && !d.over && g == "hello!0123456789"); }
    CHECK(run("0\r\n\r\nHTTP/1.1", 99, g).over == 8 && g.empty());
    CHECK(run("5\r\nhel", 99, g).state == hxp::Dechunk::DATA);
    for (const char* bad : {"\r\n", "g\r\n", "-1\r\n", "5\nhello", "12345678\r\n", "2\r\nabc\r\n", "2\r\nab\n0", ";\r\n", " 5\r\n"}) CHECK(run(bad, 3, g).state == hxp::Dechunk::BAD);
    CHECK(run("1;" + std::string(1100, 'x'), 64, g).state == hxp::Dechunk::BAD);
    CHECK(run("0\r\n" + std::string(1100, 'x'), 64, g).state == hxp::Dechunk::BAD);
    for (int it = 0; it < 100000; it++) {
      std::string a = ok;
      for (int k = 0; k < 3; k++) a[rng() % a.size()] = "0123fF\r\n;x \xff"[rng() % 12];
      run(a, 1 + rng() % 20, g);
      if (g.size() > a.size()) fails++;
    }
  }
  // the dashboard being open must not hold the node on Wi-Fi while Ethernet is up; setup, an upload and a restart must
  CHECK(!hxp::pinNetwork(false, false, false, false));
  CHECK(hxp::pinNetwork(true, false, false, false));
  CHECK(hxp::pinNetwork(false, true, false, false));
  CHECK(hxp::pinNetwork(false, false, true, false));
  CHECK(hxp::pinNetwork(false, false, false, true));
  printf("pure_test: %d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
