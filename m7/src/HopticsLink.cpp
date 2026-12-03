// Hoptics M7: mesh link. Joins this node's mesh to another Hoptics M7's mesh over the internet, through one MQTT
// server the owners run themselves. Packets of the kinds picked (channel messages by default) that this node hears
// close by go to the other end, and theirs come out of this node's radio.
//
// This can flood a mesh: everything the far mesh sends lands on the near one's airtime, and the other way round. So it
// is off by default and built to fail safe:
//  - only the owner's own broker (a Custom slot); a shared public analyzer can't be used
//  - every frame is signed with a 32-byte key both owners share (HMAC-SHA256); unsigned, altered, old or replayed
//    frames are dropped, so nobody else on the broker can put packets on the air
//  - hard rate limits both ways (at most 30 a minute, 6 by default), only floods heard within a few hops, never
//    something that came over the link going back again, and adverts only if picked on purpose
//  - it switches itself off if the far end keeps pushing past the limit
//  - the page asks three times, and the server needs the owner's typed confirmation, before it turns on
// MIT licence.
#ifdef HOPTICS_M7

#include <Arduino.h>
#include <Preferences.h>
#include <Packet.h>
#include <mbedtls/md.h>
#include <esp_random.h>
#include <esp_heap_caps.h>
#include <helpers/bridges/MQTTBridge.h>
#include "HopticsData.h"
#include "HopticsPure.h"

namespace hx {
namespace {

portMUX_TYPE lmux = portMUX_INITIALIZER_UNLOCKED;

struct Cfg {
  uint8_t on;
  uint8_t slot;          // 1-6, a Custom (own) broker
  uint8_t key[32];
  uint16_t types;        // payload types carried (bit per type)
  uint8_t max_hops;      // only floods heard within this many hops go out
  uint8_t rate;          // packets a minute each way, 1-30
};
Cfg cfg = {0, 0, {0}, 1u << PAYLOAD_TYPE_GRP_TXT, 2, 6};
bool loaded = false;

// the kinds a link may carry: channel messages, direct messages with their acks and paths, adverts
constexpr uint16_t kAllowedTypes = (1u << PAYLOAD_TYPE_GRP_TXT) | (1u << PAYLOAD_TYPE_TXT_MSG) | (1u << PAYLOAD_TYPE_ACK) |
                                   (1u << PAYLOAD_TYPE_PATH) | (1u << PAYLOAD_TYPE_ADVERT);

constexpr int kIn = 8, kFrameMax = hxp::kLinkHead + hxp::kLinkPktMax + hxp::kLinkMac;
struct InFrame { uint16_t len; uint8_t b[kFrameMax]; };
InFrame* inq = nullptr;          // filled on the MQTT task, emptied on the loop task
uint8_t in_head = 0, in_count = 0;

constexpr int kOut = 8;
struct OutPkt { uint8_t len; uint8_t b[hxp::kLinkPktMax]; };
OutPkt* outq = nullptr;
uint8_t out_head = 0, out_count = 0;

constexpr int kSeen = 64;        // packet hashes that crossed the link either way
uint32_t seen[kSeen];
uint8_t seen_head = 0;
constexpr int kCtr = 32;         // frame counters recently accepted (replay guard)
uint32_t ctr[kCtr];
uint8_t ctr_head = 0;

hxp::Bucket b_in, b_out;
uint32_t counter = 0;
PsychicMqttClient* reg_client = nullptr;
char topic_sub[64] = "", topic_pub[64] = "";
uint32_t n_out, n_in, n_drop_rate_in, n_drop_rate_out, n_bad, n_old;
uint32_t over_at = 0, over_count = 0;   // pushes past the limit, for the automatic off switch
char state[64] = "off";

void hmac(const uint8_t key[32], const uint8_t* msg, size_t len, uint8_t out[32]) {
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, 32, msg, len, out);
}

bool wasSeen(uint32_t h) {
  for (int i = 0; i < kSeen; i++) if (seen[i] == h) return true;
  return false;
}
void markSeen(uint32_t h) { seen[seen_head] = h; seen_head = (seen_head + 1) % kSeen; }

void makeTopics() {
  uint8_t h[32];
  hmac(cfg.key, (const uint8_t*)"hoptics-link-topic", 18, h);   // the topic says nothing about the key itself
  char id[17];
  for (int i = 0; i < 8; i++) snprintf(id + i * 2, 3, "%02x", h[i]);
  const uint8_t* me = selfPub();
  snprintf(topic_sub, sizeof(topic_sub), "hoptics/link/%s/+", id);
  snprintf(topic_pub, sizeof(topic_pub), "hoptics/link/%s/%02x%02x%02x%02x", id, me ? me[0] : 0, me ? me[1] : 0,
           me ? me[2] : 0, me ? me[3] : 0);
}

void load() {
  if (loaded) return;
  loaded = true;
  inq = (InFrame*)heap_caps_calloc(kIn, sizeof(InFrame), MALLOC_CAP_SPIRAM);
  outq = (OutPkt*)heap_caps_calloc(kOut, sizeof(OutPkt), MALLOC_CAP_SPIRAM);
  Preferences p;
  if (!p.begin("hxlink", true)) return;
  Cfg c;
  if (p.getBytes("cfg", &c, sizeof(c)) == sizeof(c) && c.slot >= 1 && c.slot <= 6 && c.rate >= 1 && c.rate <= 30 &&
      c.max_hops <= 3 && c.types && !(c.types & ~kAllowedTypes))
    cfg = c;
  p.end();
  if (cfg.on) makeTopics();
}

void turnOff(const char* why) {
  cfg.on = 0;
  Preferences p;
  if (p.begin("hxlink", false)) { p.putBytes("cfg", &cfg, sizeof(cfg)); p.end(); }
  snprintf(state, sizeof(state), "off: %s", why);
}

// MQTT task: decode the hex frame and queue it. Anything else on the topic is ignored.
void onFrame(char* topic, char* payload, int, int, bool) {
  if (!topic || !payload || !inq) return;
  if (strncmp(topic, topic_pub, sizeof(topic_pub)) == 0) return;   // our own, echoed back
  const size_t n = strnlen(payload, kFrameMax * 2 + 2);
  if (n < 2 || n % 2 || n > (size_t)kFrameMax * 2) return;
  InFrame f;
  f.len = (uint16_t)(n / 2);
  for (size_t i = 0; i < f.len; i++) {
    const int a = hxp::hexVal(payload[i * 2]), b = hxp::hexVal(payload[i * 2 + 1]);
    if (a < 0 || b < 0) return;
    f.b[i] = (uint8_t)(a << 4 | b);
  }
  portENTER_CRITICAL(&lmux);
  if (in_count < kIn) {
    inq[(in_head + in_count) % kIn] = f;
    in_count++;
  }
  portEXIT_CRITICAL(&lmux);
}

}  // namespace

// loop task, for each packet heard: worth sending across?
void linkOnRx(const mesh::Packet* p) {
  if (!loaded || !cfg.on || !p || !outq || !p->isRouteFlood()) return;
  const uint8_t type = p->getPayloadType();
  if (type > 15 || !(cfg.types & (1u << type)) || p->getPathHashCount() > cfg.max_hops) return;
  uint8_t h[MAX_HASH_SIZE];
  p->calculatePacketHash(h);
  uint32_t hk;
  memcpy(&hk, h, 4);
  if (wasSeen(hk)) return;   // already sent, or it came from the link
  uint8_t raw[hxp::kLinkPktMax + 1];
  const uint8_t len = p->writeTo(raw);
  if (!len || len > hxp::kLinkPktMax) return;
  markSeen(hk);
  if (!hxp::bucketTake(b_out, cfg.rate, millis())) { n_drop_rate_out++; return; }
  if (out_count < kOut) {
    OutPkt& o = outq[(out_head + out_count) % kOut];
    o.len = len;
    memcpy(o.b, raw, len);
    out_count++;
  }
}

// loop task: subscribe when the broker (re)connects, send what's queued, and hand back one verified packet to put on
// the air (returns its length, 0 for none)
size_t linkTick(MQTTBridge& bridge, uint32_t now_utc, uint8_t* pkt_out, size_t cap) {
  load();
  if (!cfg.on) return 0;
  const int idx = cfg.slot - 1;
  if (!bridge.hxSlotIsCustom(idx)) { turnOff("its server is no longer a Custom (own) server"); return 0; }
  PsychicMqttClient* cl = bridge.hxSlotClient(idx);
  if (!cl || !bridge.hxSlotConnected(idx)) { snprintf(state, sizeof(state), "waiting for server %d", cfg.slot); return 0; }
  if (cl != reg_client) {
    cl->onTopic(topic_sub, 1, onFrame);   // re-subscribes by itself after each reconnect
    reg_client = cl;
  }
  snprintf(state, sizeof(state), "linked through server %d", cfg.slot);
  // out: one frame per tick at most
  if (out_count) {
    OutPkt& o = outq[out_head];
    static uint8_t frame[kFrameMax];
    static char hex[kFrameMax * 2 + 1];
    const size_t fl = hxp::linkSeal(cfg.key, hmac, now_utc, ++counter ^ esp_random() << 16, o.b, o.len, frame, sizeof(frame));
    out_head = (out_head + 1) % kOut;
    out_count--;
    if (fl && now_utc > 1700000000UL) {
      for (size_t i = 0; i < fl; i++) snprintf(hex + i * 2, 3, "%02x", frame[i]);
      if (bridge.hxPublishToSlot(idx, topic_pub, hex, fl * 2, false, 0)) n_out++;
    }
  }
  // in
  InFrame f;
  bool got = false;
  portENTER_CRITICAL(&lmux);
  if (in_count) { f = inq[in_head]; in_head = (in_head + 1) % kIn; in_count--; got = true; }
  portEXIT_CRITICAL(&lmux);
  if (!got) return 0;
  const uint8_t* p;
  size_t pl;
  uint32_t c, sent;
  const hxp::LinkErr e = hxp::linkOpen(cfg.key, hmac, now_utc, f.b, f.len, &p, &pl, &c, &sent);
  if (e == hxp::LINK_OLD) { n_old++; return 0; }
  if (e != hxp::LINK_OK) { n_bad++; return 0; }
  for (int i = 0; i < kCtr; i++) if (ctr[i] == c) { n_old++; return 0; }   // replayed
  ctr[ctr_head] = c;
  ctr_head = (ctr_head + 1) % kCtr;
  if (pl > cap || pl < 2) { n_bad++; return 0; }
  // the packet's header says what it is: only the kinds picked, and only floods
  const uint8_t hdr = p[0];
  const uint8_t route = hdr & 0x03, type = (hdr >> 2) & 0x0F;
  if ((route != ROUTE_TYPE_FLOOD && route != ROUTE_TYPE_TRANSPORT_FLOOD) || !(cfg.types & (1u << type))) { n_bad++; return 0; }
  if (!hxp::bucketTake(b_in, cfg.rate, millis())) {
    n_drop_rate_in++;
    const uint32_t m = millis();
    if (!over_at || m - over_at > 600000UL) { over_at = m | 1; over_count = 0; }
    if (++over_count >= (uint32_t)cfg.rate * 5) {   // pushed well past the limit for ten minutes: stop
      turnOff("the far end kept sending more than the limit");
      alert(ALERT_SILENT | ALERT_HOT, "Mesh link turned itself off: the other end kept sending more than the rate limit.");
    }
    return 0;
  }
  memcpy(pkt_out, p, pl);
  n_in++;
  return pl;
}

// the hash of a packet about to be put on the air from the link, so it is never sent back
void linkMarkInjected(const mesh::Packet* p) {
  uint8_t h[MAX_HASH_SIZE];
  p->calculatePacketHash(h);
  uint32_t hk;
  memcpy(&hk, h, 4);
  markSeen(hk);
}

// from the web page. Turning it on needs confirm == "I understand this can flood the mesh".
bool linkConfigure(bool on, int slot, bool slot_custom, const char* key_hex, uint32_t types, uint32_t max_hops, uint32_t rate,
                   const char* confirm, char* err, size_t err_len) {
  load();
  Cfg c = cfg;
  if (!on) {
    c.on = 0;
  } else {
    if (!confirm || strcmp(confirm, "I understand this can flood the mesh") != 0) {
      snprintf(err, err_len, "type the confirmation exactly");
      return false;
    }
    if (slot < 1 || slot > 6 || !slot_custom) { snprintf(err, err_len, "pick one of your own (Custom) servers"); return false; }
    if (key_hex && *key_hex && !hxp::parseKey(key_hex, c.key)) { snprintf(err, err_len, "the link key is 64 hex characters"); return false; }
    bool any = false;
    for (int i = 0; i < 32; i++) if (c.key[i]) any = true;
    if (!any) { snprintf(err, err_len, "set a link key"); return false; }
    if (!types || (types & ~kAllowedTypes) || types > 0xFFFF) { snprintf(err, err_len, "pick what to carry"); return false; }
    if (max_hops > 3) { snprintf(err, err_len, "hops: 0 to 3"); return false; }
    if (rate < 1 || rate > 30) { snprintf(err, err_len, "rate: 1 to 30 a minute"); return false; }
    c.on = 1;
    c.slot = (uint8_t)slot;
    c.types = (uint16_t)types;
    c.max_hops = (uint8_t)max_hops;
    c.rate = (uint8_t)rate;
  }
  Preferences p;
  if (!p.begin("hxlink", false)) { snprintf(err, err_len, "can't save"); return false; }
  const bool ok = p.putBytes("cfg", &c, sizeof(c)) == sizeof(c);
  p.end();
  if (!ok) { snprintf(err, err_len, "can't save"); return false; }
  cfg = c;
  memset(&b_in, 0, sizeof(b_in));
  memset(&b_out, 0, sizeof(b_out));
  over_at = over_count = 0;
  if (cfg.on) { makeTopics(); reg_client = nullptr; }
  snprintf(state, sizeof(state), cfg.on ? "starting" : "off");
  return true;
}

void writeLink(Print& out) {
  load();
  out.printf("{\"on\":%s,\"slot\":%u,\"types\":%u,\"hops\":%u,\"rate\":%u,\"key_set\":%s,\"out\":%lu,\"in\":%lu,"
             "\"limited_in\":%lu,\"limited_out\":%lu,\"bad\":%lu,\"old\":%lu,\"state\":\"",
             cfg.on ? "true" : "false", cfg.slot, cfg.types, cfg.max_hops, cfg.rate,
             [] { for (int i = 0; i < 32; i++) if (cfg.key[i]) return true; return false; }() ? "true" : "false",
             (unsigned long)n_out, (unsigned long)n_in, (unsigned long)n_drop_rate_in, (unsigned long)n_drop_rate_out,
             (unsigned long)n_bad, (unsigned long)n_old);
  for (const char* s = state; *s; s++) if (*s != '"' && *s != '\\') out.print(*s);
  out.print("\"}");
}

}  // namespace hx

#endif  // HOPTICS_M7
