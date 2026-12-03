// Hoptics M7: parsing for the forward filters and the mesh link, kept free of Arduino so it can be tested and fuzzed
// on a computer (m7/harness). Everything here treats its input as hostile: lengths are checked before every read,
// numbers are range-checked before they are stored, and nothing is written past the caller's buffers. MIT licence.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace hxp {

constexpr int kTypes = 16;      // MeshCore payload types 0-15
constexpr int kBlockMax = 16;   // blocked repeater IDs

inline int hexVal(char c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// a whole decimal number lo..hi, nothing else in [s, s+n)
inline bool parseUint(const char* s, size_t n, uint32_t lo, uint32_t hi, uint32_t* out) {
  if (!s || n == 0 || n > 9) return false;
  uint32_t v = 0;
  for (size_t i = 0; i < n; i++) {
    if (s[i] < '0' || s[i] > '9') return false;
    v = v * 10 + (uint32_t)(s[i] - '0');
  }
  if (v < lo || v > hi) return false;
  *out = v;
  return true;
}

inline bool parseUintZ(const char* s, uint32_t lo, uint32_t hi, uint32_t* out) {
  return s && parseUint(s, strnlen(s, 16), lo, hi, out);
}

// "6,0,20,..." : up to 16 per-type caps (floods per minute, 0 = no cap). Missing entries are 0.
inline bool parseCaps(const char* s, uint8_t caps[kTypes]) {
  uint8_t tmp[kTypes] = {0};
  if (!s) return false;
  const size_t n = strnlen(s, 128);
  if (n >= 128) return false;
  size_t start = 0;
  int idx = 0;
  for (size_t i = 0; i <= n; i++) {
    if (i == n || s[i] == ',') {
      if (idx >= kTypes) return false;
      uint32_t v = 0;
      if (i > start && !parseUint(s + start, i - start, 0, 250, &v)) return false;
      tmp[idx++] = (uint8_t)v;
      start = i + 1;
    }
  }
  memcpy(caps, tmp, sizeof(tmp));
  return true;
}

// "a1,b2c3" : repeater IDs of 1 to 3 bytes (2, 4 or 6 hex characters), at most 16. Empty clears the list.
inline bool parseBlock(const char* s, uint8_t ids[kBlockMax][3], uint8_t lens[kBlockMax], uint8_t* count) {
  if (!s) return false;
  const size_t n = strnlen(s, 160);
  if (n >= 160) return false;
  uint8_t tid[kBlockMax][3] = {{0}}, tlen[kBlockMax] = {0};
  int c = 0;
  size_t start = 0;
  for (size_t i = 0; i <= n; i++) {
    if (i == n || s[i] == ',') {
      const size_t len = i - start;
      if (len) {
        if (c >= kBlockMax || (len != 2 && len != 4 && len != 6)) return false;
        for (size_t j = 0; j < len; j += 2) {
          const int a = hexVal(s[start + j]), b = hexVal(s[start + j + 1]);
          if (a < 0 || b < 0) return false;
          tid[c][j / 2] = (uint8_t)(a << 4 | b);
        }
        tlen[c++] = (uint8_t)(len / 2);
      }
      start = i + 1;
    }
  }
  memcpy(ids, tid, sizeof(tid));
  memcpy(lens, tlen, sizeof(tlen));
  *count = (uint8_t)c;
  return true;
}

// does the ID stored at [id, id+id_len) start with one of the blocked prefixes? (compares only the shorter length)
inline bool blocked(const uint8_t* id, uint8_t id_len, const uint8_t ids[kBlockMax][3], const uint8_t lens[kBlockMax], uint8_t count) {
  if (!id || id_len == 0) return false;
  for (uint8_t i = 0; i < count && i < kBlockMax; i++) {
    const uint8_t l = lens[i] < id_len ? lens[i] : id_len;
    if (l && memcmp(id, ids[i], l) == 0) return true;
  }
  return false;
}

// a link key: exactly 64 hex characters -> 32 bytes
inline bool parseKey(const char* s, uint8_t key[32]) {
  if (!s || strnlen(s, 65) != 64) return false;
  uint8_t k[32];
  for (int i = 0; i < 32; i++) {
    const int a = hexVal(s[i * 2]), b = hexVal(s[i * 2 + 1]);
    if (a < 0 || b < 0) return false;
    k[i] = (uint8_t)(a << 4 | b);
  }
  memcpy(key, k, 32);
  return true;
}

// ---- mesh link frames: magic "HXL1" | time (4, LE, UTC seconds) | counter (4, LE) | packet length (1) | packet |
// HMAC-SHA256(key, everything before it), first 16 bytes. A frame is accepted only with a good MAC, a time within
// kSkew of ours, and a counter not seen recently (the caller keeps that table).
constexpr size_t kLinkHead = 4 + 4 + 4 + 1, kLinkMac = 16, kLinkPktMax = 255;
constexpr uint32_t kSkew = 120;
typedef void (*HmacFn)(const uint8_t key[32], const uint8_t* msg, size_t len, uint8_t out[32]);

inline bool macEqual(const uint8_t* a, const uint8_t* b, size_t n) {   // constant time
  uint8_t d = 0;
  for (size_t i = 0; i < n; i++) d |= a[i] ^ b[i];
  return d == 0;
}

// builds a frame into out (size cap); returns its length, 0 if it doesn't fit
inline size_t linkSeal(const uint8_t key[32], HmacFn hmac, uint32_t now, uint32_t counter, const uint8_t* pkt, size_t pkt_len,
                       uint8_t* out, size_t cap) {
  if (!key || !hmac || !pkt || !out || pkt_len == 0 || pkt_len > kLinkPktMax) return 0;
  const size_t total = kLinkHead + pkt_len + kLinkMac;
  if (cap < total) return 0;
  memcpy(out, "HXL1", 4);
  for (int i = 0; i < 4; i++) { out[4 + i] = (uint8_t)(now >> (8 * i)); out[8 + i] = (uint8_t)(counter >> (8 * i)); }
  out[12] = (uint8_t)pkt_len;
  memcpy(out + kLinkHead, pkt, pkt_len);
  uint8_t mac[32];
  hmac(key, out, kLinkHead + pkt_len, mac);
  memcpy(out + kLinkHead + pkt_len, mac, kLinkMac);
  return total;
}

enum LinkErr : uint8_t { LINK_OK = 0, LINK_SHORT, LINK_MAGIC, LINK_LEN, LINK_MAC, LINK_OLD };

// checks a received frame; on LINK_OK sets *pkt / *pkt_len (pointing into buf) and *counter, *sent
inline LinkErr linkOpen(const uint8_t key[32], HmacFn hmac, uint32_t now, const uint8_t* buf, size_t len,
                        const uint8_t** pkt, size_t* pkt_len, uint32_t* counter, uint32_t* sent) {
  if (!key || !hmac || !buf || len < kLinkHead + 1 + kLinkMac) return LINK_SHORT;
  if (memcmp(buf, "HXL1", 4) != 0) return LINK_MAGIC;
  const size_t pl = buf[12];
  if (pl == 0 || len != kLinkHead + pl + kLinkMac) return LINK_LEN;
  uint8_t mac[32];
  hmac(key, buf, kLinkHead + pl, mac);
  if (!macEqual(mac, buf + kLinkHead + pl, kLinkMac)) return LINK_MAC;
  uint32_t t = 0, c = 0;
  for (int i = 0; i < 4; i++) { t |= (uint32_t)buf[4 + i] << (8 * i); c |= (uint32_t)buf[8 + i] << (8 * i); }
  const uint32_t diff = t > now ? t - now : now - t;
  if (now < 1700000000UL || diff > kSkew) return LINK_OLD;   // no clock yet, or a replay / badly set clock
  *pkt = buf + kLinkHead;
  *pkt_len = pl;
  *counter = c;
  *sent = t;
  return LINK_OK;
}

// per-minute token bucket: cap tokens a minute, refilled continuously. state in milli-tokens.
struct Bucket { uint32_t milli; uint32_t at_ms; };
inline bool bucketTake(Bucket& b, uint32_t cap_per_min, uint32_t now_ms) {
  if (cap_per_min == 0) return true;
  const uint32_t full = cap_per_min * 1000UL;
  if (b.at_ms == 0) { b.milli = full; b.at_ms = now_ms | 1; }   // a new bucket starts full
  const uint32_t dt = now_ms - b.at_ms;   // wraps correctly
  b.at_ms = now_ms;
  const uint64_t add = (uint64_t)dt * cap_per_min / 60UL;   // milli-tokens: cap per 60000 ms
  b.milli = (uint32_t)((uint64_t)b.milli + add > full ? full : b.milli + add);
  if (b.milli < 1000) return false;
  b.milli -= 1000;
  return true;
}

}  // namespace hxp
