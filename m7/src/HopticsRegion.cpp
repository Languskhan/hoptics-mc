// Hoptics M7: the region's repeaters and rooms from a CoreScope analyzer the owner picks (off until set), so the map and the packet paths can name
// nodes this radio hasn't heard an advert from yet.
//
// Everything that comes back is treated as hostile: TLS is verified against the built-in CA bundle, redirects are
// refused (no downgrade), each page is parsed through an ArduinoJson filter (only the named fields are kept) with a
// nesting limit and a size cap, keys must be
// 64 hex characters, coordinates must be in range, names are cut to fit, and the number of pages is capped.
#include "HopticsData.h"
#include <helpers/NetworkLink.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <time.h>
#include <Preferences.h>

extern const uint8_t rootca_crt_bundle_start[] asm("_binary_src_certs_x509_crt_bundle_bin_start") __attribute__((weak));
extern const uint8_t rootca_crt_bundle_end[] asm("_binary_src_certs_x509_crt_bundle_bin_end") __attribute__((weak));

namespace hx {
namespace {

// Reads at most `left` bytes from the HTTP body, so a broken or hostile server can't feed the parser forever.
class CappedStream : public Stream {
 public:
  CappedStream(Stream& s, size_t cap) : s_(s), left_(cap) {}
  int available() override { return left_ ? s_.available() : 0; }
  int read() override {
    if (!left_) return -1;
    int c = s_.read();
    if (c >= 0) left_--;
    return c;
  }
  int peek() override { return left_ ? s_.peek() : -1; }
  size_t readBytes(char* buf, size_t n) override {
    if (n > left_) n = left_;
    size_t got = s_.readBytes(buf, n);
    left_ -= got;
    return got;
  }
  size_t write(uint8_t) override { return 0; }
  bool exhausted() const { return left_ == 0; }

 private:
  Stream& s_;
  size_t left_;
};

// Parsed replies go to PSRAM: a page of 100 nodes is hundreds of small strings, and malloc keeps every block under
// 4 KB in internal RAM, which the MQTT, HTTPS and network connections need. The caps on a reply's size still apply.
struct PsJson : ArduinoJson::Allocator {
  static constexpr uint32_t kPs = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, kIn = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  void* allocate(size_t n) override { return heap_caps_malloc_prefer(n, 2, kPs, kIn); }
  void deallocate(void* p) override { heap_caps_free(p); }
  void* reallocate(void* p, size_t n) override { return heap_caps_realloc_prefer(p, n, 2, kPs, kIn); }
};
PsJson ps_json;

// The analyzer's address, e.g. https://scope.example.org. Empty = off. Set from the System tab.
portMUX_TYPE src_mux = portMUX_INITIALIZER_UNLOCKED;
char src[96];
volatile bool src_changed;

void getSrc(char* out, size_t n) {
  portENTER_CRITICAL(&src_mux);
  strlcpy(out, src, n);
  portEXIT_CRITICAL(&src_mux);
}
constexpr int kPage = 100, kMaxPages = 25;           // at most 2500 nodes per refresh
constexpr uint32_t kEveryMs = 6UL * 3600UL * 1000UL;  // refresh every 6 hours
constexpr uint32_t kRetryMs = 10UL * 60UL * 1000UL;   // or 10 minutes after a failure

int hexv(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool parseKey(const char* s, uint8_t out[4]) {
  if (!s || strlen(s) != 64) return false;
  for (int i = 0; i < 64; i++) if (hexv(s[i]) < 0) return false;
  for (int i = 0; i < 4; i++) out[i] = (uint8_t)(hexv(s[i * 2]) << 4 | hexv(s[i * 2 + 1]));
  return true;
}

// "2026-11-28T07:53:36Z" -> seconds since 1970 (0 if it doesn't look right)
uint32_t parseTime(const char* s) {
  int y, mo, d, h, mi, se;
  if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &se) != 6) return 0;
  if (y < 2020 || y > 2100 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 60) return 0;
  y -= mo <= 2;  // days from civil (Howard Hinnant)
  const int era = y / 400, yoe = y - era * 400;
  const int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const long days = (long)era * 146097 + doe - 719468;
  return (uint32_t)(days * 86400L + h * 3600L + mi * 60L + se);
}

uint8_t roleType(const char* r) {
  if (!r) return 0;
  if (!strcmp(r, "repeater")) return 2;
  if (!strcmp(r, "room")) return 3;
  if (!strcmp(r, "companion")) return 1;
  if (!strcmp(r, "sensor")) return 4;
  return 0;
}

// one page; returns nodes added, or -1 on error. *more says whether the server has another page.
int fetchPage(const char* role, int offset, bool* more, char* err, size_t err_len) {
  *more = false;
  const size_t bundle_len = (rootca_crt_bundle_start && rootca_crt_bundle_end > rootca_crt_bundle_start)
                                ? (size_t)(rootca_crt_bundle_end - rootca_crt_bundle_start) : 0;
  if (!bundle_len) { snprintf(err, err_len, "no CA bundle"); return -1; }
  WiFiClientSecure tls;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  tls.setCACertBundle(rootca_crt_bundle_start, bundle_len);
#else
  tls.setCACertBundle(rootca_crt_bundle_start);
#endif
  tls.setTimeout(15);
  HTTPClient http;
  char base[96], url[192];
  getSrc(base, sizeof(base));
  if (!base[0]) { snprintf(err, err_len, "no regional analyzer set"); return -1; }
  snprintf(url, sizeof(url), "%s/api/nodes?role=%s&limit=%d&offset=%d", base, role, kPage, offset);
  if (!http.begin(tls, url)) { snprintf(err, err_len, "connect"); return -1; }
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.useHTTP10(true);  // plain, unchunked body for the stream parser
  http.setTimeout(15000);
  http.setUserAgent("Hoptics-" HX_BOARD_ID);
  const int code = http.GET();
  if (code != 200) { snprintf(err, err_len, "HTTP %d", code); http.end(); return -1; }

  JsonDocument filter(&ps_json);
  JsonObject f = filter["nodes"][0].to<JsonObject>();
  for (const char* k : {"name", "public_key", "role", "lat", "lon", "last_seen", "relay_count_24h"}) f[k] = true;
  filter["has_more"] = true;
  JsonDocument doc(&ps_json);
  CappedStream body(http.getStream(), 512 * 1024);  // a page of 100 nodes is far smaller
  DeserializationError e = deserializeJson(doc, body, DeserializationOption::Filter(filter),
                                           DeserializationOption::NestingLimit(12));
  http.end();
  if (e || body.exhausted()) { snprintf(err, err_len, "bad reply: %s", e ? e.c_str() : "too large"); return -1; }

  int added = 0;
  for (JsonObject n : doc["nodes"].as<JsonArray>()) {
    uint8_t pub[4];
    if (!parseKey(n["public_key"] | (const char*)nullptr, pub)) continue;
    const float lat = n["lat"] | 0.0f, lon = n["lon"] | 0.0f;
    const bool loc = (lat != 0 || lon != 0) && lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180;
    const int32_t relays = n["relay_count_24h"] | 0;
    addRegionNode(pub, roleType(n["role"] | (const char*)nullptr), n["name"] | "", loc, (int32_t)(lat * 1e6f),
                  (int32_t)(lon * 1e6f), parseTime(n["last_seen"] | (const char*)nullptr),
                  relays < 0 ? 0 : (uint32_t)relays);
    added++;
  }
  *more = doc["has_more"] | false;
  return added;
}

void copyClean(char* dst, size_t n, const char* src);

// ---- Areas: the analyzer's region codes (IATA) with names and coordinates, so the map can show one area or several.
struct Area { char code[5]; char name[28]; float lat, lon; };
constexpr int kAreas = 40;
Area areas[kAreas], areas_tmp[kAreas];   // areas: guarded by area_mux; areas_tmp: this task only
int area_n;
portMUX_TYPE area_mux = portMUX_INITIALIZER_UNLOCKED;

bool codeOk(const char* c) {
  const size_t n = c ? strlen(c) : 0;
  if (n < 2 || n > 4) return false;
  for (size_t i = 0; i < n; i++) if (!((c[i] >= 'A' && c[i] <= 'Z') || (c[i] >= '0' && c[i] <= '9'))) return false;
  return true;
}

// GET base+path into doc through the filter; same TLS, redirect and size rules as the node pages
bool getJson(const char* path, JsonDocument& filter, JsonDocument& doc, size_t cap) {
  const size_t bundle_len = (rootca_crt_bundle_start && rootca_crt_bundle_end > rootca_crt_bundle_start)
                                ? (size_t)(rootca_crt_bundle_end - rootca_crt_bundle_start) : 0;
  char base[96], url[192];
  getSrc(base, sizeof(base));
  if (!bundle_len || !base[0]) return false;
  snprintf(url, sizeof(url), "%s%s", base, path);
  WiFiClientSecure tls;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  tls.setCACertBundle(rootca_crt_bundle_start, bundle_len);
#else
  tls.setCACertBundle(rootca_crt_bundle_start);
#endif
  tls.setTimeout(15);
  HTTPClient http;
  if (!http.begin(tls, url)) return false;
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.useHTTP10(true);
  http.setTimeout(15000);
  http.setUserAgent("Hoptics-" HX_BOARD_ID);
  bool ok = false;
  if (http.GET() == 200) {
    CappedStream body(http.getStream(), cap);
    DeserializationError e = deserializeJson(doc, body, DeserializationOption::Filter(filter),
                                             DeserializationOption::NestingLimit(6));
    ok = !e && !body.exhausted();
  }
  http.end();
  return ok;
}

void fetchAreas() {
  int n = 0;
  {
    JsonDocument filter(&ps_json), doc(&ps_json);
    filter.set(true);   // a small flat object: {"SMF":"Sacramento", ...}
    if (!getJson("/api/config/regions", filter, doc, 16 * 1024)) return;
    for (JsonPair kv : doc.as<JsonObject>()) {
      if (n >= kAreas || !codeOk(kv.key().c_str()) || !kv.value().is<const char*>()) continue;
      strlcpy(areas_tmp[n].code, kv.key().c_str(), sizeof(areas_tmp[n].code));
      copyClean(areas_tmp[n].name, sizeof(areas_tmp[n].name), kv.value().as<const char*>());
      areas_tmp[n].lat = areas_tmp[n].lon = 0;
      n++;
    }
  }
  if (!n) return;
  {
    JsonDocument filter(&ps_json), doc(&ps_json);   // only the codes this analyzer uses, out of its whole airport table
    for (int i = 0; i < n; i++) filter["coords"][areas_tmp[i].code] = true;
    if (!getJson("/api/iata-coords", filter, doc, 128 * 1024)) return;
    for (int i = 0; i < n; i++) {
      JsonObject c = doc["coords"][areas_tmp[i].code];
      const float lat = c["lat"] | 0.0f, lon = c["lon"] | 0.0f;
      if ((lat != 0 || lon != 0) && lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180) { areas_tmp[i].lat = lat; areas_tmp[i].lon = lon; }
    }
  }
  portENTER_CRITICAL(&area_mux);
  memcpy(areas, areas_tmp, sizeof(Area) * n);
  area_n = n;
  portEXIT_CRITICAL(&area_mux);
}

// ---- Regional feed: the analyzer's newest packets (what every observer in the area uploaded over MQTT), fetched
// only while someone has the feed open, at most every 20 s. Same TLS, size cap and filter rules as above.
struct FeedPkt {
  char hash[17];
  uint32_t t;
  char obs[24];
  char iata[6];
  uint8_t type, route, seen, hops;
  int8_t snr;
  int16_t rssi;
};
constexpr int kFeed = 50;
SemaphoreHandle_t feed_mu;
FeedPkt* feed;                       // 2 x kFeed, in PSRAM: what the page reads, then the one being fetched
int feed_n;
volatile uint32_t feed_wanted_ms;   // last time the page asked
uint32_t feed_at_ms;                // last good fetch
char feed_err[48];

void copyClean(char* dst, size_t n, const char* src) {
  size_t o = 0;
  for (; src && *src && o + 1 < n; src++) dst[o++] = (unsigned char)*src < 0x20 ? ' ' : *src;
  dst[o] = 0;
}

bool hexOk(const char* h, size_t n) {
  if (!h || strlen(h) != n) return false;
  for (size_t i = 0; i < n; i++)
    if (!((h[i] >= '0' && h[i] <= '9') || (h[i] >= 'a' && h[i] <= 'f') || (h[i] >= 'A' && h[i] <= 'F'))) return false;
  return true;
}

void fetchFeed() {
  char err[48] = "";
  const size_t bundle_len = (rootca_crt_bundle_start && rootca_crt_bundle_end > rootca_crt_bundle_start)
                                ? (size_t)(rootca_crt_bundle_end - rootca_crt_bundle_start) : 0;
  char base[96], url[192];
  getSrc(base, sizeof(base));
  if (!bundle_len || !base[0] || !feed) return;
  snprintf(url, sizeof(url), "%s/api/packets?limit=%d", base, kFeed);
  WiFiClientSecure tls;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  tls.setCACertBundle(rootca_crt_bundle_start, bundle_len);
#else
  tls.setCACertBundle(rootca_crt_bundle_start);
#endif
  tls.setTimeout(15);
  HTTPClient http;
  int got = -1;
  FeedPkt* const tmp = feed + kFeed;   // the second half: this task only
  if (!http.begin(tls, url)) snprintf(err, sizeof(err), "connect");
  else {
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.useHTTP10(true);
    http.setTimeout(15000);
    http.setUserAgent("Hoptics-" HX_BOARD_ID);
    const int code = http.GET();
    if (code != 200) snprintf(err, sizeof(err), "HTTP %d", code);
    else {
      JsonDocument filter(&ps_json);
      JsonObject f = filter["packets"][0].to<JsonObject>();
      for (const char* k : {"hash", "first_seen", "observer_name", "observer_iata", "payload_type", "route_type", "snr",
                            "rssi", "observation_count", "path_json"}) f[k] = true;
      JsonDocument doc(&ps_json);
      CappedStream body(http.getStream(), 256 * 1024);
      DeserializationError e = deserializeJson(doc, body, DeserializationOption::Filter(filter),
                                               DeserializationOption::NestingLimit(12));
      if (e || body.exhausted()) snprintf(err, sizeof(err), "bad reply: %s", e ? e.c_str() : "too large");
      else {
        got = 0;
        for (JsonObject p : doc["packets"].as<JsonArray>()) {
          const char* h = p["hash"] | (const char*)nullptr;
          if (got >= kFeed || !hexOk(h, 16)) continue;
          FeedPkt& x = tmp[got];
          for (int i = 0; i < 16; i++) x.hash[i] = (char)tolower((unsigned char)h[i]);
          x.hash[16] = 0;
          x.t = parseTime(p["first_seen"] | (const char*)nullptr);
          copyClean(x.obs, sizeof(x.obs), p["observer_name"] | "");
          copyClean(x.iata, sizeof(x.iata), p["observer_iata"] | "");
          const int ty = p["payload_type"] | -1, rt = p["route_type"] | -1;
          x.type = (ty >= 0 && ty <= 15) ? ty : 255;
          x.route = (rt >= 0 && rt <= 3) ? rt : 255;
          const float snr = p["snr"] | 0.0f;
          x.snr = (int8_t)constrain((int)lroundf(snr), -40, 40);
          x.rssi = (int16_t)constrain((int)(p["rssi"] | 0), -200, 0);
          x.seen = (uint8_t)constrain((int)(p["observation_count"] | 1), 0, 255);
          const char* pj = p["path_json"] | "";   // "[\"a1\",\"b2\"]": count entries
          int hops = 0;
          for (const char* c = pj; *c; c++) hops += *c == ',';
          x.hops = (uint8_t)((pj[0] == '[' && pj[1] && pj[1] != ']') ? hops + 1 : 0);
          got++;
        }
      }
    }
    http.end();
  }
  xSemaphoreTake(feed_mu, portMAX_DELAY);
  if (got >= 0) { memcpy(feed, tmp, sizeof(FeedPkt) * got); feed_n = got; feed_at_ms = millis(); feed_err[0] = 0; }
  else strlcpy(feed_err, err, sizeof(feed_err));
  xSemaphoreGive(feed_mu);
}

void task(void*) {
  uint32_t next = 30000;  // first try 30 s after start
  const uint32_t t0 = millis();
  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));   // every 5 s, or at once when Reach asks
    alertsTick();   // alerts and Reach's lookups share this task's stack
    reachTick();
    if (src_changed) {
      src_changed = false;
      regionClear();
      portENTER_CRITICAL(&area_mux);
      area_n = 0;
      portEXIT_CRITICAL(&area_mux);
      next = millis() - t0;
      xSemaphoreTake(feed_mu, portMAX_DELAY);
      feed_n = 0;
      feed_at_ms = 0;
      xSemaphoreGive(feed_mu);
    }
    // regional feed: only while the page has it open, every 20 s at most, once the network and clock are up
    if (feed_wanted_ms && millis() - feed_wanted_ms < 60000 && (!feed_at_ms || millis() - feed_at_ms >= 20000) &&
        activeNetworkLink().isConnected() && time(nullptr) > 1700000000 &&
        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) >= 48 * 1024) {   // leave room for the MQTT links
      fetchFeed();
      if (feed_err[0]) feed_at_ms = millis();   // don't hammer a failing server
    }
    if ((int32_t)(millis() - t0 - next) < 0) continue;
    { char b[4]; getSrc(b, sizeof(b)); if (!b[0]) { next = millis() - t0 + 60000; continue; } }   // off
    // needs a network and real time (certificates are checked against the clock)
    if (!activeNetworkLink().isConnected() || time(nullptr) < 1700000000) { next = millis() - t0 + 30000; continue; }
    char err[48] = "";
    int total = 0;
    bool ok = true;
    regionBegin();
    for (const char* role : {"repeater", "room"}) {
      bool more = true;
      for (int page = 0; more && page < kMaxPages; page++) {
        const int n = fetchPage(role, page * kPage, &more, err, sizeof(err));
        if (n < 0) { ok = false; break; }
        total += n;
        vTaskDelay(pdMS_TO_TICKS(300));  // be gentle with the server
        alertsTick();                    // a long refresh doesn't hold an alert or a lookup back
        reachTick();
      }
      if (!ok) break;
    }
    regionDone(ok, total, err);
    if (ok) fetchAreas();
    Serial.printf("Hoptics: region nodes %s (%d)%s%s\n", ok ? "updated" : "failed", total, ok ? "" : ": ", err);
    next = millis() - t0 + (ok ? kEveryMs : kRetryMs);
  }
}

TaskHandle_t region_task;

}  // namespace

void regionWake() { if (region_task) xTaskNotifyGive(region_task); }

void startRegion() {
  static bool started = false;
  if (started) return;
  started = true;
  feed_mu = xSemaphoreCreateMutex();
  feed = (FeedPkt*)heap_caps_calloc(2 * kFeed, sizeof(FeedPkt), MALLOC_CAP_SPIRAM);
  Preferences p;
  if (p.begin("hxregion", true)) { char b[96] = ""; p.getString("url", b, sizeof(b)); p.end(); portENTER_CRITICAL(&src_mux); strlcpy(src, b, sizeof(src)); portEXIT_CRITICAL(&src_mux); }
  reachBegin();
  xTaskCreatePinnedToCore(task, "hx_region", 16384, nullptr, 1, &region_task, 1);
}

// https://host[/path], a public name (not an address), no port, user or query; "" turns it off
bool regionConfigure(const char* url, char* err, size_t err_len) {
  char b[96];
  const size_t len = strlen(url);
  if (len == 0) b[0] = 0;
  else {
    if (len >= sizeof(b) || strncmp(url, "https://", 8) != 0) { snprintf(err, err_len, "use https://your.analyzer.site"); return false; }
    strlcpy(b, url, sizeof(b));
    size_t n = strlen(b);
    while (n > 8 && b[n - 1] == '/') b[--n] = 0;
    const char* host = b + 8;
    const char* slash = strchr(host, '/');
    const size_t hl = slash ? (size_t)(slash - host) : strlen(host);
    bool dot = false, letter = false;
    for (size_t i = 0; i < hl; i++) {
      const char c = host[i];
      if (c == '.') dot = true;
      else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) letter = true;
      else if (!(c >= '0' && c <= '9') && c != '-') { snprintf(err, err_len, "bad host name"); return false; }
    }
    if (!hl || !dot || !letter || host[0] == '.' || host[0] == '-') { snprintf(err, err_len, "use a public host name"); return false; }
    for (const char* c = slash; c && *c; c++)
      if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || strchr("/-_.", *c))) {
        snprintf(err, err_len, "bad path"); return false;
      }
  }
  Preferences p;
  if (!p.begin("hxregion", false)) { snprintf(err, err_len, "storage"); return false; }
  p.putString("url", b);
  p.end();
  portENTER_CRITICAL(&src_mux);
  strlcpy(src, b, sizeof(src));
  portEXIT_CRITICAL(&src_mux);
  src_changed = true;
  return true;
}

void regionSource(char* out, size_t n) { getSrc(out, n); }

void writeAreas(Print& out) {   // [["SMF","Sacramento",38.69,-121.59],...]; names were cleaned on the way in
  static Area copy[kAreas];     // web server task only
  portENTER_CRITICAL(&area_mux);
  const int n = area_n;
  memcpy(copy, areas, sizeof(Area) * n);
  portEXIT_CRITICAL(&area_mux);
  out.print('[');
  for (int i = 0; i < n; i++) {
    out.printf("%s[\"%s\",\"", i ? "," : "", copy[i].code);
    for (const char* c = copy[i].name; *c; c++) { if (*c == '"' || *c == '\\') out.print('\\'); out.print(*c); }
    out.printf("\",%.4f,%.4f]", copy[i].lat, copy[i].lon);
  }
  out.print(']');
}

void writeFeed(Print& out) {
  feed_wanted_ms = millis() | 1;   // the page is watching: keep fetching
  if (!feed_mu || !feed) { out.print("{\"on\":false,\"p\":[]}"); return; }
  char src[96];
  getSrc(src, sizeof(src));
  xSemaphoreTake(feed_mu, portMAX_DELAY);
  out.printf("{\"on\":%s,\"age\":%ld,\"err\":\"", src[0] ? "true" : "false",
             feed_at_ms ? (long)((millis() - feed_at_ms) / 1000) : -1L);
  for (const char* e = feed_err; *e; e++) if (*e != '"' && *e != '\\') out.print(*e);
  out.print("\",\"p\":[");
  for (int i = 0; i < feed_n; i++) {
    const FeedPkt& x = feed[i];
    out.printf("%s[\"%s\",%lu,", i ? "," : "", x.hash, (unsigned long)x.t);
    out.print('"');
    for (const char* c = x.obs; *c; c++) { if (*c == '"' || *c == '\\') out.print('\\'); out.print(*c); }
    out.print("\",\"");
    for (const char* c = x.iata; *c; c++) if (*c != '"' && *c != '\\') out.print(*c);
    out.printf("\",%u,%u,%d,%d,%u,%u]", x.type, x.route, x.snr, x.rssi, x.seen, x.hops);
  }
  out.print("]}");
  xSemaphoreGive(feed_mu);
}

}  // namespace hx
