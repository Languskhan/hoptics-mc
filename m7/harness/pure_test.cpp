// Host tests for m7/src/HopticsPure.h: the forward-filter and mesh-link parsers, with hostile input.
// Build: g++ -std=c++17 -O1 -g -fsanitize=address,undefined -I../src pure_test.cpp && ./a.out
#include "HopticsPure.h"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

static int fails = 0, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

// a stand-in MAC for the tests (not cryptographic): mixes the key and every byte
static void fakeHmac(const uint8_t key[32], const uint8_t* m, size_t n, uint8_t out[32]) {
  uint32_t h = 2166136261u;
  for (int i = 0; i < 32; i++) h = (h ^ key[i]) * 16777619u;
  for (size_t i = 0; i < n; i++) h = (h ^ m[i]) * 16777619u;
  for (int i = 0; i < 32; i++) { h = (h ^ (uint32_t)i) * 16777619u; out[i] = (uint8_t)(h >> 24); }
}

int main() {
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
    hxp::dutyLimitPermille((float)(rng() % 2000000) / 1000.0f, (float)(rng() % 3000) / 10.0f);
  }
  printf("pure_test: %d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
