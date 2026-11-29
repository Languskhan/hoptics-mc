// Hoptics M7: Home Assistant discovery. Off until the owner picks one of their own MQTT slots.
//
// It publishes a dozen retained config messages under homeassistant/..., each pointing at the status topic the
// node already publishes to that slot, so HA builds the device by itself and nothing extra goes over the air or
// over MQTT afterwards. Only a custom slot (the owner's own broker) is allowed: a preset slot is a shared public
// analyzer and must never see homeassistant/ topics. Turning it off clears the device from HA.
#ifdef HOPTICS_M7   // the companion and KISS builds have no MQTT bridge to announce through
#include "HopticsData.h"
#include <helpers/bridges/MQTTBridge.h>
#include <Preferences.h>

namespace hx {
namespace {

constexpr uint32_t kRefreshMs = 60UL * 60UL * 1000UL;   // re-announce hourly, in case the broker lost retention

int slot_1based;          // 0 = off
bool loaded, want_push;
int want_clear;          // slot being turned off, 1-based
uint32_t last_push_ms;
char last_err[40];

struct Sensor {
  const char* key;
  const char* name;
  const char* path;       // inside the status JSON
  const char* unit;
  const char* dev_cla;
  const char* stat_cla;   // "measurement" | "total_increasing" | nullptr
  const char* icon;
  bool diagnostic;
};

// Fields the base firmware already puts in its status message.
const Sensor kSensors[] = {
  {"uptime",   "Uptime",          "stats.uptime_secs",      "s",   "duration",        "measurement",      nullptr,                 false},
  {"noise",    "Noise floor",     "stats.noise_floor",      "dBm", "signal_strength", "measurement",      nullptr,                 false},
  {"rx",       "Packets heard",   "stats.packets_received", nullptr, nullptr,         "total_increasing", "mdi:download-network",  false},
  {"tx",       "Packets sent",    "stats.packets_sent",     nullptr, nullptr,         "total_increasing", "mdi:upload-network",    false},
  {"rxerr",    "Receive errors",  "stats.recv_errors",      nullptr, nullptr,         "total_increasing", "mdi:alert-circle",      true},
  {"txair",    "Transmit airtime","stats.tx_air_secs",      "s",   "duration",        "total_increasing", nullptr,                 false},
  {"rxair",    "Receive airtime", "stats.rx_air_secs",      "s",   "duration",        "total_increasing", nullptr,                 false},
  {"heap",     "Free memory",     "stats.internal_heap",    "B",   "data_size",       "measurement",      nullptr,                 true},
  {"heapmin",  "Lowest memory",   "stats.heap_min",         "B",   "data_size",       "measurement",      nullptr,                 true},
  {"queue",    "Upload queue",    "stats.queue_len",        nullptr, nullptr,         "measurement",      "mdi:tray-full",         true},
  {"mqttup",   "MQTT servers up", "stats.mqtt_slots_up",    nullptr, nullptr,         "measurement",      "mdi:server-network",    true},
  {"fw",       "Firmware",        "firmware_version",       nullptr, nullptr,         nullptr,            "mdi:chip",              true},
};
constexpr int kCount = sizeof(kSensors) / sizeof(kSensors[0]);

void load() {
  if (loaded) return;
  loaded = true;
  Preferences p;
  if (!p.begin("hxha", true)) return;
  const int s = p.getChar("slot", 0);
  p.end();
  if (s >= 1 && s <= 6) slot_1based = s;
}

void objectId(MQTTBridge& b, char* out, size_t n) {   // stable per node: hopticsm7_<first 8 of the key>
  const char* id = b.hxDeviceId();
  snprintf(out, n, "hopticsm7_%.8s", id && id[0] ? id : "node");
}

// HA needs plain text here, and a quote would break the JSON we build by hand
void plain(char* dst, size_t n, const char* src) {
  size_t o = 0;
  for (; src && *src && o + 1 < n; src++) {
    const unsigned char c = (unsigned char)*src;
    if (c >= 0x20 && c != '"' && c != '\\') dst[o++] = (char)c;
  }
  dst[o] = 0;
  if (!dst[0]) strlcpy(dst, "Hoptics M7", n);
}

}  // namespace

// Publish (or clear) the discovery messages. One slot, retained, nothing periodic afterwards.
void haTick(MQTTBridge& bridge) {
  load();
  const int idx = slot_1based - 1;
  if (!want_clear && (!slot_1based || !bridge.hxSlotConnected(idx))) return;
  if (!want_clear && !want_push && last_push_ms && millis() - last_push_ms < kRefreshMs) return;
  const int clear_idx = want_clear ? want_clear - 1 : idx;   // want_clear holds the slot being turned off, +1
  if (want_clear && !bridge.hxSlotConnected(clear_idx)) { want_clear = 0; return; }

  char obj[32], topic[160], state_topic[160], name[40];
  objectId(bridge, obj, sizeof(obj));
  plain(name, sizeof(name), bridge.hxOrigin());
  if (!bridge.hxStatusTopic(want_clear ? clear_idx : idx, state_topic, sizeof(state_topic))) {
    strlcpy(last_err, "no status topic for that server", sizeof(last_err));
    want_push = false;
    want_clear = 0;
    return;
  }
  const unsigned long expire = (bridge.hxStatusIntervalMs() / 1000UL) * 3UL + 60UL;
  int done = 0;
  char payload[520];
  for (int i = 0; i < kCount; i++) {
    const Sensor& s = kSensors[i];
    snprintf(topic, sizeof(topic), "homeassistant/sensor/%s/%s/config", obj, s.key);
    if (want_clear) {
      if (bridge.hxPublishToSlot(clear_idx, topic, "", 0, true, 1)) done++;
      continue;
    }
    int n = snprintf(payload, sizeof(payload),
                     "{\"name\":\"%s\",\"uniq_id\":\"%s_%s\",\"stat_t\":\"%s\",\"val_tpl\":\"{{value_json.%s|default}}\""
                     ",\"exp_aft\":%lu,\"qos\":1",
                     s.name, obj, s.key, state_topic, s.path, expire);
    if (s.unit) n += snprintf(payload + n, sizeof(payload) - n, ",\"unit_of_meas\":\"%s\"", s.unit);
    if (s.dev_cla) n += snprintf(payload + n, sizeof(payload) - n, ",\"dev_cla\":\"%s\"", s.dev_cla);
    if (s.stat_cla) n += snprintf(payload + n, sizeof(payload) - n, ",\"stat_cla\":\"%s\"", s.stat_cla);
    if (s.icon) n += snprintf(payload + n, sizeof(payload) - n, ",\"ic\":\"%s\"", s.icon);
    if (s.diagnostic) n += snprintf(payload + n, sizeof(payload) - n, ",\"ent_cat\":\"diagnostic\"");
    n += snprintf(payload + n, sizeof(payload) - n,
                  ",\"dev\":{\"ids\":[\"%s\"],\"name\":\"%s\",\"mf\":\"Hoptics\",\"mdl\":\"ThinkNode M7\",\"sw\":\"%s\"}}",
                  obj, name, HOPTICS_M7_VERSION);
    if (n > 0 && n < (int)sizeof(payload) && bridge.hxPublishToSlot(idx, topic, payload, (size_t)n, true, 1)) done++;
  }
  if (done == kCount) {
    last_err[0] = 0;
    if (!want_clear) last_push_ms = millis() | 1;
  } else {
    snprintf(last_err, sizeof(last_err), "sent %d of %d messages", done, kCount);
  }
  want_push = false;
  want_clear = 0;
}

// slot 1-6 turns it on for that server, 0 turns it off (and clears the device from HA)
bool haConfigure(int slot, bool slot_is_custom, char* err, size_t err_len) {
  load();
  if (slot < 0 || slot > 6) { snprintf(err, err_len, "pick server 1 to 6"); return false; }
  if (slot && !slot_is_custom) {
    snprintf(err, err_len, "that server is a shared public broker: pick your own (a Custom slot)");
    return false;
  }
  Preferences p;
  if (!p.begin("hxha", false)) { snprintf(err, err_len, "can't save"); return false; }
  p.putChar("slot", (int8_t)slot);
  p.end();
  if (!slot && slot_1based) want_clear = slot_1based;   // tell HA to drop the device
  slot_1based = slot;
  last_push_ms = 0;
  want_push = slot != 0;
  last_err[0] = 0;
  return true;
}

void haResend() {
  load();
  want_push = slot_1based != 0;
  last_push_ms = 0;
}

void writeHa(Print& out) {
  load();
  out.printf("{\"slot\":%d,\"sent\":%s,\"sensors\":%d,\"err\":\"", slot_1based, last_push_ms ? "true" : "false", kCount);
  for (const char* e = last_err; *e; e++) if (*e != '"' && *e != '\\') out.print(*e);
  out.print("\"}");
}

}  // namespace hx

#endif  // HOPTICS_M7
