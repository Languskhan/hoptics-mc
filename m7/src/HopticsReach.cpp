// Reach's server lookups: the page can't ask a CoreScope server itself (they refuse other sites), so the node asks for it.
//
// The page never gives an address. It names one of a few lookups and a hash, key, list of path codes or name; those are
// checked here and the URL is built from them, on the server the owner set for the region (none by default). TLS is
// verified against the built-in CA bundle, redirects are refused, a reply is capped, and one lookup runs at a time, on
// the region task (HopticsRegion.cpp), so there is never a second TLS client. The reply is handed to the page once, as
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

extern const uint8_t rootca_crt_bundle_start[] asm("_binary_src_certs_x509_crt_bundle_bin_start") __attribute__((weak));
extern const uint8_t rootca_crt_bundle_end[] asm("_binary_src_certs_x509_crt_bundle_bin_end") __attribute__((weak));

namespace hx {
namespace {

constexpr size_t kCap = 256 * 1024;        // the longest reply taken (the observer list of a big server is ~110 KB)
constexpr size_t kFirst = 32 * 1024;       // the buffer starts here and doubles as needed
constexpr uint32_t kKeepMs = 60000;        // a reply nobody fetched
constexpr uint32_t kTotalMs = 60000;       // a whole lookup (a reach report can take a busy server most of a minute)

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

// GET base+p into a new PSRAM buffer; false with a reason in e
bool fetch(const char* base, const char* p, char*& out, size_t& len, char* e, size_t en) {
  const size_t bundle_len = (rootca_crt_bundle_start && rootca_crt_bundle_end > rootca_crt_bundle_start)
                                ? (size_t)(rootca_crt_bundle_end - rootca_crt_bundle_start) : 0;
  if (!bundle_len) { snprintf(e, en, "no CA bundle"); return false; }
  const size_t ulen = strlen(base) + strlen(p) + 1;
  char* url = (char*)heap_caps_malloc(ulen, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!url) { snprintf(e, en, "out of memory"); return false; }
  snprintf(url, ulen, "%s%s", base, p);
  WiFiClientSecure tls;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  tls.setCACertBundle(rootca_crt_bundle_start, bundle_len);
#else
  tls.setCACertBundle(rootca_crt_bundle_start);
#endif
  tls.setTimeout(15);
  HTTPClient http;
  const bool begun = http.begin(tls, url);
  heap_caps_free(url);
  if (!begun) { snprintf(e, en, "couldn't connect"); return false; }
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.useHTTP10(true);   // plain, unchunked body
  http.setTimeout(45000);
  http.setUserAgent("Hoptics-" HX_BOARD_ID);
  const uint32_t t0 = millis();
  const int code = http.GET();
  if (code != 200) {
    if (code == 404) snprintf(e, en, "not found");
    else if (code == 429 || code == 503) snprintf(e, en, "the server is busy");
    else if (code > 0) snprintf(e, en, "the server answered %d", code);
    else snprintf(e, en, "couldn't reach the server");
    http.end();
    return false;
  }
  const int size = http.getSize();   // -1: not said, the server closes when done
  if (size > (int)kCap) { snprintf(e, en, "the reply is too large"); http.end(); return false; }
  size_t cap = size > 0 ? (size_t)size + 1 : kFirst, n = 0;
  char* b = (char*)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  bool ok = b != nullptr;
  if (!ok) snprintf(e, en, "out of memory");
  Stream& s = http.getStream();
  uint32_t last = millis();
  while (ok && !(size > 0 && n >= (size_t)size)) {
    const int a = s.available();
    if (a <= 0) {
      if (!tls.connected()) break;
      if (millis() - last > 15000 || millis() - t0 > kTotalMs) { snprintf(e, en, "the server stopped answering"); ok = false; break; }
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    if (n + 1 >= cap) {
      if (cap >= kCap) { snprintf(e, en, "the reply is too large"); ok = false; break; }
      const size_t want = cap * 2 > kCap ? kCap : cap * 2;
      char* g = (char*)heap_caps_realloc(b, want, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!g) { snprintf(e, en, "out of memory"); ok = false; break; }
      b = g;
      cap = want;
    }
    size_t take = cap - 1 - n;
    if (take > (size_t)a) take = a;
    if (take > 4096) take = 4096;
    const size_t got = s.readBytes(b + n, take);
    if (!got) { if (!tls.connected()) break; continue; }
    n += got;
    last = millis();
    if (last - t0 > kTotalMs) { snprintf(e, en, "the server is too slow"); ok = false; }
  }
  http.end();
  if (ok && (!n || (size > 0 && n < (size_t)size))) { snprintf(e, en, "the reply was cut off"); ok = false; }
  if (!ok) { heap_caps_free(b); return false; }
  b[n] = 0;
  out = b;
  len = n;
  return true;
}

void drop() {   // under the lock
  heap_caps_free(body);
  body = nullptr;
  body_len = 0;
}

}  // namespace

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
  else ok = fetch(base, p, b, n, e, sizeof(e));
  RLock l;
  drop();
  body = b;
  body_len = n;
  strlcpy(err, e, sizeof(err));
  state = ok ? DONE : FAILED;
  at = millis();
}

}  // namespace hx
