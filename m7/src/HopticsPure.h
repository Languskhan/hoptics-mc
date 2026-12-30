// Hoptics M7: parsing for the forward filters and the mesh link, kept free of Arduino so it can be tested and fuzzed
// on a computer (m7/harness). Everything here treats its input as hostile: lengths are checked before every read,
// numbers are range-checked before they are stored, and nothing is written past the caller's buffers. MIT licence.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace hxp {

constexpr int kTypes = 16;      // MeshCore payload types 0-15
constexpr int kBlockMax = 16;   // blocked repeater IDs

inline int hexVal(char c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// whether the node must stay on its present network link (Ethernet or Wi-Fi): setup, a firmware upload, or the restart
// after one. An open dashboard alone is not a reason.
constexpr bool pinNetwork(bool hotspot, bool first_setup, bool uploading, bool restarting) {
  return hotspot || first_setup || uploading || restarting;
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

// ---- mesh link frames (v2): magic "HXL2" | kind (1: 0 packet, 1 heartbeat) | time (4, LE, UTC seconds) |
// counter (4, LE) | sender (4, the first bytes of its public key) | data length (1) | data | HMAC-SHA256(key, all of
// the above), first 16 bytes. A frame is accepted only with a good MAC, a time within kSkew of ours, and a counter
// not seen recently (the caller keeps that table). A heartbeat carries no data; a packet carries 1-255 bytes.
constexpr size_t kLinkHead = 4 + 1 + 4 + 4 + 4 + 1, kLinkMac = 16, kLinkPktMax = 255;
constexpr uint32_t kSkew = 120;
enum LinkKind : uint8_t { KIND_PACKET = 0, KIND_HEARTBEAT = 1 };
typedef void (*HmacFn)(const uint8_t key[32], const uint8_t* msg, size_t len, uint8_t out[32]);

inline bool macEqual(const uint8_t* a, const uint8_t* b, size_t n) {   // constant time
  uint8_t d = 0;
  for (size_t i = 0; i < n; i++) d |= a[i] ^ b[i];
  return d == 0;
}

struct LinkHdr { uint8_t kind; uint32_t sent, counter; uint8_t sender[4]; };

inline void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
inline uint32_t get32(const uint8_t* p) { uint32_t v = 0; for (int i = 0; i < 4; i++) v |= (uint32_t)p[i] << (8 * i); return v; }

// builds a frame into out (size cap); returns its length, 0 if it doesn't fit or isn't valid
inline size_t linkSeal(const uint8_t key[32], HmacFn hmac, const LinkHdr& h, const uint8_t* data, size_t len,
                       uint8_t* out, size_t cap) {
  if (!key || !hmac || !out || len > kLinkPktMax) return 0;
  if (h.kind == KIND_PACKET ? (len == 0 || !data) : (h.kind != KIND_HEARTBEAT || len != 0)) return 0;
  const size_t total = kLinkHead + len + kLinkMac;
  if (cap < total) return 0;
  memcpy(out, "HXL2", 4);
  out[4] = h.kind;
  put32(out + 5, h.sent);
  put32(out + 9, h.counter);
  memcpy(out + 13, h.sender, 4);
  out[17] = (uint8_t)len;
  if (len) memcpy(out + kLinkHead, data, len);
  uint8_t mac[32];
  hmac(key, out, kLinkHead + len, mac);
  memcpy(out + kLinkHead + len, mac, kLinkMac);
  return total;
}

enum LinkErr : uint8_t { LINK_OK = 0, LINK_SHORT, LINK_MAGIC, LINK_LEN, LINK_MAC, LINK_OLD };

// checks a received frame; on LINK_OK fills *h and sets *data / *len (pointing into buf)
inline LinkErr linkOpen(const uint8_t key[32], HmacFn hmac, uint32_t now, const uint8_t* buf, size_t n,
                        LinkHdr* h, const uint8_t** data, size_t* len) {
  if (!key || !hmac || !buf || !h || !data || !len || n < kLinkHead + kLinkMac) return LINK_SHORT;
  if (memcmp(buf, "HXL2", 4) != 0) return LINK_MAGIC;
  const uint8_t kind = buf[4];
  const size_t dl = buf[17];
  if (n != kLinkHead + dl + kLinkMac) return LINK_LEN;
  if (kind == KIND_PACKET ? dl == 0 : (kind != KIND_HEARTBEAT || dl != 0)) return LINK_LEN;
  uint8_t mac[32];
  hmac(key, buf, kLinkHead + dl, mac);
  if (!macEqual(mac, buf + kLinkHead + dl, kLinkMac)) return LINK_MAC;
  const uint32_t t = get32(buf + 5);
  const uint32_t diff = t > now ? t - now : now - t;
  if (now < 1700000000UL || diff > kSkew) return LINK_OLD;   // no clock yet, or a replay / badly set clock
  h->kind = kind;
  h->sent = t;
  h->counter = get32(buf + 9);
  memcpy(h->sender, buf + 13, 4);
  *data = dl ? buf + kLinkHead : nullptr;
  *len = dl;
  return LINK_OK;
}

// ---- regional duty-cycle law, from the transmit frequency and bandwidth. Returns the limit in tenths of a percent
// (1 = 0.1 %, 10 = 1 %, 100 = 10 %), or 0 where none applies here. Sub-bands of ETSI EN 300 220 / ERC REC 70-03
// Annex 1 (EU, UK and CEPT countries): 863-865 0.1 %, 865-868 1 %, 868.0-868.6 1 %, 868.7-869.2 0.1 %,
// 869.4-869.65 10 %, 869.7-870 1 %, 433.05-434.79 10 %. A signal that sits across sub-bands, or in a gap between
// them, gets the strictest limit nearby (0.1 %). Measured over one hour.
inline uint16_t dutyLimitPermille(float freq_mhz, float bw_khz) {
  if (!(freq_mhz > 0) || !(bw_khz > 0) || freq_mhz > 10000.0f || bw_khz > 2000.0f) return 1;   // nonsense: strictest
  const double lo = freq_mhz - bw_khz / 2000.0, hi = freq_mhz + bw_khz / 2000.0;
  struct Band { double lo, hi; uint16_t pm; };
  static const Band bands[] = {
    {433.05, 434.79, 100},
    {863.0, 865.0, 1}, {865.0, 868.0, 10}, {868.0, 868.6, 10}, {868.7, 869.2, 1},
    {869.4, 869.65, 100}, {869.7, 870.0, 10},
  };
  const bool in433 = hi > 433.05 && lo < 434.79, in868 = hi > 863.0 && lo < 870.0;
  if (!in433 && !in868) return 0;
  for (const Band& b : bands)
    if (lo >= b.lo - 1e-3 && hi <= b.hi + 1e-3) return b.pm;   // wholly inside one sub-band (1 kHz for float rounding)
  return 1;
}

// does the host name look like a shared or public broker the link must never use?
inline bool publicBroker(const char* host) {
  static const char* const kPublic[] = {"broker.hivemq.com", "test.mosquitto.org", "broker.emqx.io", "mqtt.eclipseprojects.io",
                                        "public.mqtthq.com", "mqtt.flespi.io", "broker.mqttdashboard.com", "mqtt-dashboard.com",
                                        "test.mosca.io", "iot.eclipse.org", "mqtt.fluux.io"};
  if (!host) return true;
  for (const char* p : kPublic) if (strcmp(host, p) == 0) return true;
  return false;
}

// a host name or IPv4 address: letters, digits, '-' and '.', 1-63 characters, no leading/trailing dot or dash
inline bool hostOk(const char* h) {
  if (!h) return false;
  const size_t n = strnlen(h, 64);
  if (n == 0 || n > 63 || h[0] == '.' || h[0] == '-' || h[n - 1] == '.' || h[n - 1] == '-') return false;
  for (size_t i = 0; i < n; i++) {
    const char c = h[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.')) return false;
    if (c == '.' && i + 1 < n && h[i + 1] == '.') return false;
  }
  return true;
}

// MQTT credentials: printable ASCII without spaces, quotes or backslashes (they're passed to the client as is)
inline bool credOk(const char* s, size_t min, size_t max) {
  if (!s) return false;
  const size_t n = strnlen(s, max + 1);
  if (n < min || n > max) return false;
  for (size_t i = 0; i < n; i++) if (s[i] <= ' ' || s[i] > '~' || s[i] == '"' || s[i] == '\\') return false;
  return true;
}

// a set of recent 32-bit hashes (ring); seen() is a linear scan, fine at these sizes
template <int N> struct Ring {
  uint32_t v[N] = {0};
  int head = 0;
  bool has(uint32_t x) const { if (!x) x = 1; for (int i = 0; i < N; i++) if (v[i] == x) return true; return false; }
  void add(uint32_t x) { if (!x) x = 1; v[head] = x; head = (head + 1) % N; }
};

// "2026-11-28T07:53:36Z" -> seconds since 1970 (0 if it doesn't look right)
inline uint32_t isoTime(const char* s) {
  int y, mo, d, h, mi, se;
  if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &se) != 6) return 0;
  if (y < 2020 || y > 2100 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 60) return 0;
  y -= mo <= 2;  // days from civil (Howard Hinnant)
  const int era = y / 400, yoe = y - era * 400;
  const int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  // the server picks the date: past 2038 this overflows a 32-bit long (the ESP32's), and 2100 still fits a uint32_t
  const int64_t days = (int64_t)era * 146097 + doe - 719468;
  return (uint32_t)(days * 86400 + h * 3600 + mi * 60 + se);
}

// Wrong admin passwords, counted for each address, so one device guessing can't lock the owner out from another.
// 5 wrong: 30 s, then 1, 2, 4 ... minutes up to about an hour, until that address gets it right or stays away 2 hours.
// When every place is taken, newcomers share one: many made-up addresses are no way around the wait.
struct LoginGuard {
  static constexpr int kN = 16;
  static constexpr uint32_t kForgetMs = 2UL * 3600UL * 1000UL;
  struct Who { uint32_t ip, seen, until; uint8_t used, fails, locks; } w[kN + 1] = {};
  Who* find(uint32_t ip) { for (int i = 0; i < kN; i++) if (w[i].used && w[i].ip == ip) return &w[i]; return nullptr; }
  static bool waiting(const Who& x, uint32_t now) { return x.until && (int32_t)(now - x.until) < 0; }
  void expire(uint32_t now) {
    for (Who& x : w) if (x.used && !waiting(x, now) && now - x.seen > kForgetMs) x = Who{};
  }
  Who* place(uint32_t ip) {   // this address's own place, a free one, or the shared last one
    if (Who* f = find(ip)) return f;
    for (int i = 0; i < kN; i++) if (!w[i].used) return &w[i];
    return &w[kN];
  }
  bool locked(uint32_t ip, uint32_t now) { expire(now); const Who* x = place(ip); return x->used && waiting(*x, now); }
  void wrong(uint32_t ip, uint32_t now) {
    Who* x = place(ip);
    x->used = 1; x->ip = ip; x->seen = now;
    if (++x->fails < 5) return;
    x->fails = 0;
    const uint8_t n = x->locks < 7 ? x->locks : 7;
    if (x->locks < 255) x->locks++;
    x->until = now + (30000UL << n);
    if (!x->until) x->until = 1;
  }
  void right(uint32_t ip) { if (Who* x = find(ip)) *x = Who{}; }
};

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


// The weekly restart's time zone: the offset from UTC now and up to 4 changes coming (daylight saving), worked out
// by the browser so the node needs no time-zone tables. Minutes east of UTC; times are RTC seconds, increasing.
//   "-480"  or  "-480,1804327200:-420,1825491600:-480"
constexpr int kTzChanges = 4;
struct TzPlan { int16_t off0; uint8_t n; uint32_t at[kTzChanges]; int16_t off[kTzChanges]; };

// a signed whole number of minutes, -840..840 (UTC-14 to UTC+14), nothing else in [s, s+n)
inline bool parseOffset(const char* s, size_t n, int16_t* out) {
  if (!s || n == 0) return false;
  const bool neg = s[0] == '-';
  uint32_t v;
  if (!parseUint(s + (neg ? 1 : 0), n - (neg ? 1 : 0), 0, 840, &v)) return false;
  *out = (int16_t)(neg ? -(int32_t)v : (int32_t)v);
  return true;
}

inline bool parseTzPlan(const char* s, TzPlan* out) {
  if (!s || !out) return false;
  const size_t n = strnlen(s, 96);
  if (n == 0 || n >= 96) return false;
  TzPlan p;
  memset(&p, 0, sizeof(p));
  size_t i = 0, j = 0;
  while (j < n && s[j] != ',') j++;
  if (!parseOffset(s, j, &p.off0)) return false;
  uint32_t last = 0;
  while (j < n) {   // at s[j] == ','
    if (p.n >= kTzChanges) return false;
    i = j + 1;
    size_t c = i;
    while (c < n && s[c] != ':' && s[c] != ',') c++;
    if (c >= n || s[c] != ':') return false;
    if (c - i == 0 || c - i > 10) return false;   // RTC seconds: 10 digits (parseUint takes 9 at most)
    uint64_t t = 0;
    for (size_t k = i; k < c; k++) {
      if (s[k] < '0' || s[k] > '9') return false;
      t = t * 10 + (uint64_t)(s[k] - '0');
    }
    if (t < 1700000000ULL || t > 4000000000ULL || t <= last) return false;
    j = c + 1;
    while (j < n && s[j] != ',') j++;
    int16_t o;
    if (!parseOffset(s + c + 1, j - c - 1, &o)) return false;
    p.at[p.n] = (uint32_t)t;
    p.off[p.n] = o;
    p.n++;
    last = (uint32_t)t;
  }
  *out = p;
  return true;
}

// the offset in force at time t (a plan read back from storage is checked again before it's trusted)
inline int tzOffsetAt(const TzPlan& p, uint32_t t) {
  int off = p.off0;
  const int n = p.n <= kTzChanges ? p.n : kTzChanges;
  for (int k = 0; k < n; k++) if (t >= p.at[k]) off = p.off[k];
  return off >= -840 && off <= 840 ? off : 0;
}

// true in the first half hour of `hour` on weekday `day` (0 = Sunday), local time = rtc + off_min
inline bool weeklyDue(uint32_t rtc, int off_min, int day, int hour) {
  const int64_t local = (int64_t)rtc + (int64_t)off_min * 60;
  if (local < 0) return false;
  const uint64_t l = (uint64_t)local;
  const int dow = (int)((l / 86400ULL + 4) % 7);   // 1970-01-01 was a Thursday
  return dow == day && (int)((l / 3600ULL) % 24) == hour && (int)((l / 60ULL) % 60) < 30;
}

// ---- HTTPS front door (HopticsTls.cpp): reading and rewriting the web server's reply headers for keep-alive
// case-insensitive "starts with" for a header line [l, l+n)
inline bool hasPrefix(const char* l, size_t n, const char* p) {
  const size_t pn = strlen(p);
  if (n < pn) return false;
  for (size_t i = 0; i < pn; i++) {
    char c = l[i];
    if (c >= 'A' && c <= 'Z') c += 32;
    if (c != p[i]) return false;
  }
  return true;
}
inline bool hasWord(const char* l, size_t n, const char* w) {   // case-insensitive substring
  const size_t wn = strlen(w);
  for (size_t i = 0; i + wn <= n; i++) if (hasPrefix(l + i, n - i, w)) return true;
  return false;
}

// h[0, n) is a whole reply header (status line to the blank line). Writes it to out without its Connection and
// Keep-Alive lines, adding keep-alive when the reply has one valid Content-Length (its end can then be counted:
// *clen) and close when not (no length, chunked, two lengths, a bad number). Returns the length written, 0 if it
// doesn't fit or isn't a whole header (the caller then passes the original on and closes). A 101 isn't rewritten:
// it returns 0 so the caller passes it on as it is.
inline size_t rewriteHeader(const char* h, size_t n, char* out, size_t cap, bool* keep, uint32_t* clen) {
  size_t o = 0, a = 0;
  bool first = true, bad = false;
  int lengths = 0;
  uint32_t cl = 0;
  *keep = false;
  *clen = 0;
  while (a < n) {
    size_t b = a;
    while (b + 1 < n && !(h[b] == '\r' && h[b + 1] == '\n')) b++;
    if (b + 1 >= n) return 0;   // no line end: not a whole header
    const size_t len = b - a;
    if (len == 0) break;       // the blank line
    const char* l = h + a;
    bool drop = false;
    if (first) {
      if (len < 12 || !hasPrefix(l, len, "http/1.")) return 0;
      if (l[9] == '1' && l[10] == '0' && l[11] == '1') return 0;   // 101: leave it alone
      first = false;
    } else if (hasPrefix(l, len, "connection:") || hasPrefix(l, len, "keep-alive:")) {
      drop = true;
    } else if (hasPrefix(l, len, "content-length:")) {
      lengths++;
      size_t k = 15, digits = 0;
      uint64_t v = 0;
      while (k < len && (l[k] == ' ' || l[k] == '\t')) k++;
      while (k < len && l[k] >= '0' && l[k] <= '9' && digits < 11) { v = v * 10 + (uint64_t)(l[k] - '0'); k++; digits++; }
      while (k < len && (l[k] == ' ' || l[k] == '\t')) k++;
      if (!digits || k != len || v > 0xFFFFFFFFULL) bad = true;
      else cl = (uint32_t)v;
    } else if (hasPrefix(l, len, "transfer-encoding:")) {
      bad = true;   // chunked or anything else: the end can't be counted here, so close after it
    }
    if (!drop) {
      if (o + len + 2 > cap) return 0;
      memcpy(out + o, l, len);
      o += len;
      out[o++] = '\r';
      out[o++] = '\n';
    }
    a = b + 2;
  }
  if (first) return 0;   // no status line
  *keep = lengths == 1 && !bad;
  *clen = *keep ? cl : 0;
  // the node closes a waiting connection after 15 s; tell the browser 10 so it never reuses one being closed
  static const char ka[] = "Connection: keep-alive\r\nKeep-Alive: timeout=10\r\n\r\n", cs[] = "Connection: close\r\n\r\n";
  const char* tail = *keep ? ka : cs;
  const size_t tl = strlen(tail);
  if (o + tl > cap) return 0;
  memcpy(out + o, tail, tl);
  return o + tl;
}

// end of the header in h[0, n): the index just past "\r\n\r\n", or 0
inline size_t headerEnd(const char* h, size_t n) {
  for (size_t i = 3; i < n; i++)
    if (h[i - 3] == '\r' && h[i - 2] == '\n' && h[i - 1] == '\r' && h[i] == '\n') return i + 1;
  return 0;
}

// An HTTP/1.1 chunked body, undone as it arrives. feed() takes raw bytes and writes the data to out, which may be the same
// buffer: it never writes more than it read. Sizes, extensions and trailers are bounded, and anything malformed is final.
struct Dechunk {
  enum State : uint8_t { SIZE, EXT, SIZE_LF, DATA, DATA_CR, DATA_LF, TRAIL, TRAIL_LF, DONE, BAD } state = SIZE;
  uint32_t left = 0;
  uint16_t extra = 0;    // bytes of extensions and trailers so far
  uint8_t digits = 0;
  bool blank = true;     // nothing on this trailer line yet
  size_t over = 0;       // bytes that came after the end
  size_t feed(const uint8_t* in, size_t n, uint8_t* out) {
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
      const uint8_t c = in[i];
      switch (state) {
        case SIZE: {
          const int v = hexVal((char)c);
          if (v >= 0 && digits < 7) { left = left << 4 | (uint32_t)v; digits++; }
          else if (digits && c == '\r') state = SIZE_LF;
          else if (digits && (c == ';' || c == ' ' || c == '\t')) state = EXT;
          else state = BAD;
          break;
        }
        case EXT:
          if (c == '\r') state = SIZE_LF;
          else if (++extra > 1024) state = BAD;
          break;
        case SIZE_LF:
          if (c != '\n') { state = BAD; break; }
          state = left ? DATA : TRAIL;
          blank = true;
          break;
        case DATA: {
          const size_t k = n - i < left ? n - i : left;
          if (out + o != in + i) memmove(out + o, in + i, k);
          o += k;
          left -= (uint32_t)k;
          i += k - 1;
          if (!left) state = DATA_CR;
          break;
        }
        case DATA_CR: state = c == '\r' ? DATA_LF : BAD; break;
        case DATA_LF:
          state = c == '\n' ? SIZE : BAD;
          digits = 0;
          break;
        case TRAIL:
          if (c == '\r') state = TRAIL_LF;
          else { blank = false; if (++extra > 1024) state = BAD; }
          break;
        case TRAIL_LF:
          state = c != '\n' ? BAD : blank ? DONE : TRAIL;
          blank = true;
          break;
        case DONE: over += n - i; return o;
        case BAD: return o;
      }
    }
    return o;
  }
};

// ---- Reach: the lookups a page may ask a CoreScope server for. The page names one and gives a value; nothing it sends
// is copied into the address unless it is hex, or a name with every other byte percent-encoded.
constexpr size_t kReachPath = 480;   // 60 path codes of 3 bytes, with the commas and the address before them
constexpr int kReachHops = 60;

inline bool hexN(const char* s, size_t n) {
  if (!s || strnlen(s, n + 1) != n) return false;
  for (size_t i = 0; i < n; i++) if (hexVal(s[i]) < 0) return false;
  return true;
}

// packet, traces (hash, 16 hex) | hops (codes of 1-3 bytes, commas between) | find (name) | links (key, days 1-7) |
// adverts (key, 64 hex) | observers. False, and out empty, for anything else.
inline bool reachPath(const char* kind, const char* arg, int days, char* out, size_t cap) {
  if (!out || !cap) return false;
  out[0] = 0;
  if (!kind || !arg || cap < kReachPath) return false;
  size_t o = 0;
  const auto put = [&](const char* s) { const size_t n = strlen(s); if (o + n + 1 > cap) return false; memcpy(out + o, s, n + 1); o += n; return true; };
  const auto fail = [&]() { out[0] = 0; return false; };
  if (!strcmp(kind, "packet")) return (hexN(arg, 16) && put("/api/packets?hash=") && put(arg) && put("&limit=1")) || fail();
  if (!strcmp(kind, "traces")) return (hexN(arg, 16) && put("/api/traces/") && put(arg)) || fail();
  if (!strcmp(kind, "adverts")) return (hexN(arg, 64) && put("/api/packets?node=") && put(arg) && put("&type=4&limit=25")) || fail();
  if (!strcmp(kind, "observers")) return (!arg[0] && put("/api/observers")) || fail();
  if (!strcmp(kind, "links")) {
    const char d[2] = {(char)('0' + days), 0};
    return (days >= 1 && days <= 7 && hexN(arg, 64) && put("/api/nodes/") && put(arg) && put("/reach?days=") && put(d)) || fail();
  }
  if (!strcmp(kind, "hops")) {
    if (!put("/api/resolve-hops?hops=")) return fail();
    int codes = 0;
    for (const char* p = arg;;) {
      size_t n = 0;
      while (n < 7 && hexVal(p[n]) >= 0) n++;
      if ((n != 2 && n != 4 && n != 6) || ++codes > kReachHops) return fail();
      char c[8];
      memcpy(c, p, n);
      c[n] = 0;
      if ((codes > 1 && !put(",")) || !put(c)) return fail();
      p += n;
      if (!*p) return true;
      if (*p++ != ',') return fail();
    }
  }
  if (!strcmp(kind, "find")) {
    const size_t n = strnlen(arg, 65);
    if (n < 2 || n > 64 || !put("/api/nodes/search?q=")) return fail();
    for (size_t i = 0; i < n; i++) {
      const uint8_t c = (uint8_t)arg[i];
      if (c < 0x20 || c == 0x7f) return fail();
      const bool plain = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_';
      const char e[4] = {plain ? (char)c : '%', plain ? '\0' : "0123456789ABCDEF"[c >> 4], "0123456789ABCDEF"[c & 15], 0};
      if (!put(e)) return fail();
    }
    return true;
  }
  return fail();
}

}  // namespace hxp
