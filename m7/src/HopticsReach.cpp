// Reach's server lookups: the page can't ask a CoreScope server itself (they refuse other sites), so the node asks for it.
//
// The page never gives an address. It names one of a few lookups and a hash, key, list of path codes or name; those are
// checked here and the URL is built from them, on the server the owner set for the region (none by default). One
// lookup runs at a time, on the region task, over the connection it shares with the region list (regionGet below), so
// there is never a second TLS client. The reply is handed to the page once, as
// it came, as JSON; the page checks every field (hoptics/web/reach.js). It is held in PSRAM and dropped after a minute.
#include "HopticsData.h"
#include "HopticsPure.h"
#include <helpers/NetworkLink.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <time.h>
#include <new>

extern const uint8_t rootca_crt_bundle_start[] asm("_binary_src_certs_x509_crt_bundle_bin_start") __attribute__((weak));
extern const uint8_t rootca_crt_bundle_end[] asm("_binary_src_certs_x509_crt_bundle_bin_end") __attribute__((weak));

namespace hx {
namespace {

constexpr size_t kCap = 256 * 1024;        // the longest reply taken (the observer list of a big server is ~110 KB)
constexpr uint32_t kKeepMs = 60000;        // a reply nobody fetched
constexpr uint32_t kWaitMs = 45000;        // for a reply to start (a reach report can take a busy server most of a minute)

enum State : uint8_t { IDLE, QUEUED, BUSY, DONE, FAILED };
SemaphoreHandle_t mu;
State state;
uint32_t job;                              // the current lookup's number, given to the page
char path[hxp::kReachPath];                // what to ask for (after the server's address)
char err[64];
char* body;                                // PSRAM
size_t body_len;
uint32_t at;                               // when the state last changed

struct RLock {
  RLock() { xSemaphoreTake(mu, portMAX_DELAY); }
  ~RLock() { xSemaphoreGive(mu); }
};

void drop() {   // under the lock
  heap_caps_free(body);
  body = nullptr;
  body_len = 0;
}

// The connection to the region's server. Opening one costs this chip about 8 s (the certificate chain), so it is kept for
// the next request. TLS is verified when it opens; it only ever serves the server it was opened to.
struct Link {
  char base[96];
  uint32_t used;
  WiFiClientSecure tls;
  HTTPClient http;       // goes first, while tls is still there
};
Link* link;
constexpr uint32_t kIdleMs = 15000;
constexpr size_t kFirst = 32 * 1024;       // a reply's buffer starts here and doubles as needed
constexpr uint32_t kStallMs = 15000, kTotalMs = 60000;

Link* openLink(const char* base) {
  const size_t bundle_len = (rootca_crt_bundle_start && rootca_crt_bundle_end > rootca_crt_bundle_start)
                                ? (size_t)(rootca_crt_bundle_end - rootca_crt_bundle_start) : 0;
  if (!bundle_len) return nullptr;
  Link* k = new (std::nothrow) Link();
  if (!k) return nullptr;
  strlcpy(k->base, base, sizeof(k->base));
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  k->tls.setCACertBundle(rootca_crt_bundle_start, bundle_len);
#else
  k->tls.setCACertBundle(rootca_crt_bundle_start);
#endif
  k->tls.setTimeout(15);
  return k;
}

// the body into a new PSRAM buffer. whole: it ended where its framing says, so the connection can serve another request
bool readBody(Link& k, size_t cap, char*& out, size_t& len, bool& whole, char* e, size_t en) {
  const bool chunked = k.http.header("Transfer-Encoding").equalsIgnoreCase("chunked");
  const int size = chunked ? -1 : k.http.getSize();   // -1: not said, the server closes when done
  whole = false;
  if (size > 0 && (size_t)size >= cap) { snprintf(e, en, "the reply is too large"); return false; }
  if (size == 0) { snprintf(e, en, "the reply was cut off"); return false; }
  size_t room = size > 0 ? (size_t)size + 1 : kFirst < cap ? kFirst : cap, n = 0;
  char* b = (char*)heap_caps_malloc(room, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!b) { snprintf(e, en, "out of memory"); return false; }
  Stream& s = k.http.getStream();
  hxp::Dechunk d;
  const uint32_t t0 = millis();
  uint32_t last = t0;
  bool ok = true;
  while (ok && !whole) {
    const int a = s.available();
    if (a <= 0) {
      if (!k.tls.connected()) break;
      if (millis() - last > kStallMs || millis() - t0 > kTotalMs) { snprintf(e, en, "the server stopped answering"); ok = false; break; }
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    if (n + 1 >= room) {
      if (room >= cap) { snprintf(e, en, "the reply is too large"); ok = false; break; }
      const size_t want = room > cap / 2 ? cap : room * 2;
      char* g = (char*)heap_caps_realloc(b, want, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!g) { snprintf(e, en, "out of memory"); ok = false; break; }
      b = g;
      room = want;
    }
    size_t take = room - 1 - n;
    if (take > (size_t)a) take = a;
    if (take > 4096) take = 4096;
    const size_t got = s.readBytes(b + n, take);
    if (!got) { if (!k.tls.connected()) break; vTaskDelay(1); continue; }
    last = millis();
    if (chunked) {
      n += d.feed((const uint8_t*)b + n, got, (uint8_t*)b + n);
      if (d.state == hxp::Dechunk::BAD || d.over) { snprintf(e, en, "a damaged reply"); ok = false; }
      else whole = d.state == hxp::Dechunk::DONE;
    } else {
      n += got;
      whole = size > 0 && n >= (size_t)size;
    }
    if (last - t0 > kTotalMs && !whole) { snprintf(e, en, "the server is too slow"); ok = false; }
  }
  if (ok && (!n || (!whole && (chunked || size > 0)))) { snprintf(e, en, "the reply was cut off"); ok = false; }
  if (!ok) { heap_caps_free(b); whole = false; return false; }
  b[n] = 0;
  out = b;
  len = n;
  return true;
}

}  // namespace

void regionClose() {
  delete link;
  link = nullptr;
}

// GET base+path for the region task, over the kept connection. Redirects are refused and a reply over cap is dropped.
// True: *out is the caller's (heap_caps_free it), ended with a zero. False: a reason in e.
bool regionGet(const char* base, const char* path_, size_t cap, uint32_t wait_ms, char** out, size_t* len, char* e, size_t en) {
  *out = nullptr;
  *len = 0;
  if (link && (strcmp(link->base, base) || !link->tls.connected())) regionClose();
  const size_t ulen = strlen(base) + strlen(path_) + 1;
  char* url = (char*)heap_caps_malloc(ulen, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!url) { snprintf(e, en, "out of memory"); return false; }
  snprintf(url, ulen, "%s%s", base, path_);
  int code = 0;
  for (;;) {
    const bool kept = link != nullptr;
    if (!link && !(link = openLink(base))) { snprintf(e, en, "out of memory"); break; }
    HTTPClient& http = link->http;
    if (!http.begin(link->tls, url)) { snprintf(e, en, "couldn't connect"); break; }
    static const char* const kKeys[] = {"Transfer-Encoding"};
    http.collectHeaders(const_cast<const char**>(kKeys), 1);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.setTimeout(wait_ms);
    http.setUserAgent("Hoptics-" HX_BOARD_ID);
    code = http.GET();
    if (code > 0 || !kept) break;
    regionClose();   // the server had let the kept connection go: once more, on a new one
  }
  heap_caps_free(url);
  if (code <= 0) {
    if (code < 0) snprintf(e, en, "couldn't reach the server");
    regionClose();
    return false;
  }
  bool whole = false;
  char why[48] = "";
  const bool ok = readBody(*link, code == 200 ? cap : 8192, *out, *len, whole, why, sizeof(why));
  link->http.end();   // leaves the connection open, unless the server said it closes
  link->used = millis();
  // kept only while there is room for the MQTT links to reconnect beside it
  if (!whole || heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < 48 * 1024 || heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) < 24 * 1024) regionClose();
  if (code == 200) {
    if (!ok) snprintf(e, en, "%s", why);
    return ok;
  }
  heap_caps_free(*out);
  *out = nullptr;
  *len = 0;
  if (code == 404) snprintf(e, en, "not found");
  else if (code == 429 || code == 503) snprintf(e, en, "the server is busy");
  else snprintf(e, en, "the server answered %d", code);
  return false;
}

void reachBegin() {
  if (!mu) mu = xSemaphoreCreateMutex();
}

// a checked lookup from the page; its number, or 0 with a reason
uint32_t reachAsk(const char* kind, const char* arg, int days, char* e, size_t en) {
  if (!mu) { snprintf(e, en, "not ready"); return 0; }
  char p[hxp::kReachPath], src[8];
  if (!hxp::reachPath(kind, arg, days, p, sizeof(p))) { snprintf(e, en, "bad request"); return 0; }
  regionSource(src, sizeof(src));
  if (!src[0]) { snprintf(e, en, "no server set"); return 0; }
  uint32_t id;
  {
    RLock l;
    if (state == QUEUED || state == BUSY) { snprintf(e, en, "busy"); return 0; }
    drop();
    strlcpy(path, p, sizeof(path));
    err[0] = 0;
    if (!++job) job = 1;
    id = job;
    state = QUEUED;
    at = millis();
  }
  regionWake();
  return id;
}

// 0: still working; 1: done, *b is the caller's (heap_caps_free it); -1: failed, reason in e
int reachTake(uint32_t id, char** b, size_t* len, char* e, size_t en) {
  *b = nullptr;
  if (!mu) { snprintf(e, en, "not ready"); return -1; }
  RLock l;
  if (id != job || state == IDLE) { snprintf(e, en, "gone"); return -1; }
  if (state == QUEUED || state == BUSY) return 0;
  const bool ok = state == DONE && body;
  if (ok) { *b = body; *len = body_len; body = nullptr; body_len = 0; }
  else strlcpy(e, err[0] ? err : "failed", en);
  state = IDLE;
  return ok ? 1 : -1;
}

// region task: run the waiting lookup, and forget a reply nobody came for
void reachTick() {
  if (link && millis() - link->used > kIdleMs) regionClose();
  if (!mu) return;
  char p[hxp::kReachPath], base[96];
  {
    RLock l;
    if ((state == DONE || state == FAILED) && millis() - at > kKeepMs) { drop(); state = IDLE; }
    if (state != QUEUED) return;
    state = BUSY;
    strlcpy(p, path, sizeof(p));
  }
  regionSource(base, sizeof(base));
  char e[sizeof(err)] = "";
  char* b = nullptr;
  size_t n = 0;
  bool ok = false;
  if (!base[0]) snprintf(e, sizeof(e), "no server set");
  else if (!activeNetworkLink().isConnected() || time(nullptr) < 1700000000) snprintf(e, sizeof(e), "no internet yet");
  else if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < 32 * 1024) snprintf(e, sizeof(e), "the node is short of memory");
  else ok = regionGet(base, p, kCap, kWaitMs, &b, &n, e, sizeof(e));
  RLock l;
  drop();
  body = b;
  body_len = n;
  strlcpy(err, e, sizeof(err));
  state = ok ? DONE : FAILED;
  at = millis();
}

}  // namespace hx
