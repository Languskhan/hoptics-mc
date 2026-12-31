// Hoptics M7: mesh link. Joins this node's mesh to another Hoptics M7's mesh over the internet, through a private MQTT
// server the two owners run. Packets of the kinds picked (channel messages by default) that this node hears close by
// go to the other end, and theirs come out of this node's radio.
//
// This can flood a mesh, so it is off by default and fails safe:
//  - its own connection: mqtts:// only, the server's certificate checked against the CA bundle, its own username and
//    password; analyzer presets and known public brokers are refused
//  - every frame is signed with a 32-byte key both owners share (HMAC-SHA256) and carries the sender's ID; altered,
//    old or replayed frames are dropped, and only the first peer that links is accepted (others are reported)
//  - what it puts on the air is capped by airtime, not packet count: the link's share of channel time (default 1 %,
//    at most half the legal limit) over the last hour, with a short-burst allowance
//  - the regional duty-cycle law (EU/UK 863-870 MHz and 433 MHz sub-bands) is enforced from the node's frequency and
//    can't be turned off: the link never takes this node past 80 % of its legal hourly limit
//  - loops: nothing is sent out twice, nothing that came in goes back, and anything already heard on our own air is
//    dropped (a sign of a second link or a far end in radio range, which is reported)
//  - it switches itself off after 24 hours unless renewed, and when the far end keeps pushing past the airtime cap
// MIT licence.
#ifdef HOPTICS_M7

#include <Arduino.h>
#include <Preferences.h>
#include <Packet.h>
#include <Dispatcher.h>
#include <mbedtls/md.h>
#include <esp_random.h>
#include <esp_heap_caps.h>
#include <time.h>
#include <PsychicMqttClient.h>
#include <helpers/bridges/MQTTBridge.h>
#include <helpers/MQTTPresets.h>
#include "HopticsData.h"
#include "HopticsPure.h"

namespace hx {
namespace {

portMUX_TYPE lmux = portMUX_INITIALIZER_UNLOCKED;   // the in-queue, shared with the MQTT task

// The web server's task saves settings and reads the status; the loop task does everything else, and only it ever
// touches the connection (freeing it from the web task crashed the node: harness/link). Lock guards cfg, state,
// last_off, the peer fields, the airtime record and `changed`. Never hold it across a network call.
SemaphoreHandle_t mu = xSemaphoreCreateMutex();
struct Lock {
  Lock() { xSemaphoreTake(mu, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mu); }
};

constexpr uint32_t kLifeS = 24UL * 3600UL;   // a link lasts a day unless renewed
constexpr uint16_t kDefaultShare = 10;       // tenths of a percent of channel time: 1 %
constexpr uint32_t kOutPerMin = 30;          // frames sent to the far end, at most, each minute
constexpr uint32_t kOverLimit = 200;         // packets refused for airtime within an hour before the link stops itself

struct Cfg {
  uint8_t on;
  char host[64];
  uint16_t port;
  char user[49];
  char pass[65];
  uint8_t key[32];
  uint16_t types;        // payload types carried (bit per type)
  uint8_t max_hops;      // only floods heard within this many hops go out
  uint16_t share;        // the link's share of channel time, tenths of a percent (1-100)
  uint8_t peer[4];       // the far node, pinned on its first good frame
  uint8_t peer_set;
  uint32_t until;        // UTC seconds the link switches off unless renewed
};
Cfg cfg;
bool loaded = false;
bool changed = false;    // the page saved new settings: the loop task drops the old connection and starts over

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

hxp::Ring<256> crossed;          // packet hashes that went across the link, either way
hxp::Ring<256> heard;            // packet hashes heard on our own air
hxp::Ring<256> ctrs;             // frame counters recently accepted (replay guard): more than a peer can send in the clock window

hxp::Bucket b_out;
uint32_t counter = 0;
uint32_t inj_min[60];            // ms put on the air from the link, per minute, the last hour
uint32_t inj_slot = 0;
uint32_t over_at = 0, over_n = 0;

PsychicMqttClient* client = nullptr;
char topic_sub[64] = "", topic_pub[64] = "", uri[96] = "", client_id[32] = "";
uint32_t last_hb_ms = 0, peer_seen_utc = 0;

// counters and warnings for the status panel
uint32_t n_out, n_in, n_hb, d_air, d_duty, d_loop, d_heard, d_other, d_bad, d_old, d_type, d_outcap;
uint8_t other_sender[4];
uint32_t other_at = 0;
char state[72] = "off", last_off[96] = "";

void hmac(const uint8_t key[32], const uint8_t* msg, size_t len, uint8_t out[32]) {
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, 32, msg, len, out);
}

uint32_t hash32(const mesh::Packet* p) {
  uint8_t h[MAX_HASH_SIZE];
  p->calculatePacketHash(h);
  uint32_t v;
  memcpy(&v, h, 4);
  return v;
}

void rollInj(uint32_t now_ms) {
  const uint32_t slot = now_ms / 60000UL;
  if (slot - inj_slot >= 60) { memset(inj_min, 0, sizeof(inj_min)); inj_slot = slot; return; }
  while (inj_slot != slot) { inj_slot++; inj_min[inj_slot % 60] = 0; }
}
uint32_t injHour() { uint32_t s = 0; for (int i = 0; i < 60; i++) s += inj_min[i]; return s; }

void makeTopics(const Cfg& c) {   // loop task, with no connection open
  uint8_t h[32];
  hmac(c.key, (const uint8_t*)"hoptics-link-topic", 18, h);   // the topic says nothing about the key itself
  char id[17];
  for (int i = 0; i < 8; i++) snprintf(id + i * 2, 3, "%02x", h[i]);
  const uint8_t* me = selfPub();
  const uint8_t z[4] = {0};
  if (!me) me = z;
  snprintf(topic_sub, sizeof(topic_sub), "hoptics/link/%s/+", id);
  snprintf(topic_pub, sizeof(topic_pub), "hoptics/link/%s/%02x%02x%02x%02x", id, me[0], me[1], me[2], me[3]);
  snprintf(client_id, sizeof(client_id), "hoptics-link-%02x%02x%02x%02x", me[0], me[1], me[2], me[3]);
  snprintf(uri, sizeof(uri), "mqtts://%s:%u", c.host, (unsigned)c.port);
}

bool save() {
  Preferences p;
  if (!p.begin("hxlink", false)) return false;
  const bool ok = p.putBytes("cfg2", &cfg, sizeof(cfg)) == sizeof(cfg);
  p.end();
  return ok;
}

// the analyzer presets are shared servers: never a link server
bool presetHost(const char* host) {
  const size_t hl = strlen(host);
  for (int i = 0; i < MQTT_PRESET_COUNT; i++) {
    const char* u = MQTT_PRESETS[i].server_url;
    if (!u) continue;
    const char* h = strstr(u, "://");
    h = h ? h + 3 : u;
    const size_t n = strcspn(h, ":/");
    if (n == hl && strncasecmp(h, host, n) == 0) return true;
  }
  return false;
}

void stopClient() {   // loop task only
  if (client) {
    client->disconnect();
    delete client;
    client = nullptr;
  }
}

void turnOff(const char* why) {   // with the lock held; the loop task closes the connection on its next pass
  cfg.on = 0;
  changed = true;
  save();
  snprintf(last_off, sizeof(last_off), "%s", why);
  snprintf(state, sizeof(state), "off");
}

void load() {   // with the lock held
  if (loaded) return;
  loaded = true;
  memset(&cfg, 0, sizeof(cfg));
  cfg.port = 8883;
  cfg.types = 1u << PAYLOAD_TYPE_GRP_TXT;
  cfg.share = kDefaultShare;
  inq = (InFrame*)heap_caps_calloc(kIn, sizeof(InFrame), MALLOC_CAP_SPIRAM);
  outq = (OutPkt*)heap_caps_calloc(kOut, sizeof(OutPkt), MALLOC_CAP_SPIRAM);
  Preferences p;
  if (!p.begin("hxlink", true)) return;
  Cfg c;
  if (p.getBytes("cfg2", &c, sizeof(c)) == sizeof(c)) {
    c.host[sizeof(c.host) - 1] = c.user[sizeof(c.user) - 1] = c.pass[sizeof(c.pass) - 1] = 0;
    if (hxp::hostOk(c.host) && c.port && c.share >= 1 && c.share <= 100 && c.max_hops <= 3 && c.types &&
        !(c.types & ~kAllowedTypes))
      cfg = c;
  }
  p.end();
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

void setState(const char* s) {
  Lock l;
  if (!changed) snprintf(state, sizeof(state), "%s", s);   // the page's own "starting" or "off" wins until we act on it
}

void startClient(MQTTBridge& bridge, const Cfg& c) {   // c stays put while the connection lives: the client keeps pointers
  makeTopics(c);
  client = new (std::nothrow) PsychicMqttClient();
  if (!client) { setState("out of memory"); return; }
  client->setServer(uri);
  client->setCredentials(c.user, c.pass);
  client->setClientId(client_id);
  client->setCleanSession(true);
  client->setKeepAlive(60);
  bridge.hxAttachCABundle(client);   // the server's certificate is checked; there is no unencrypted fallback
  client->onTopic(topic_sub, 1, onFrame);
  client->connect();
}

bool publish(const uint8_t key[32], const hxp::LinkHdr& h, const uint8_t* data, size_t len) {
  if (!client || !client->connected()) return false;
  static uint8_t frame[kFrameMax];
  static char hex[kFrameMax * 2 + 1];
  const size_t fl = hxp::linkSeal(key, hmac, h, data, len, frame, sizeof(frame));
  if (!fl) return false;
  for (size_t i = 0; i < fl; i++) snprintf(hex + i * 2, 3, "%02x", frame[i]);
  return client->publish(topic_pub, 0, false, hex, (int)(fl * 2)) >= 0;
}

void jsonText(Print& out, const char* s) {
  out.print('"');
  for (; *s; s++) if (*s != '"' && *s != '\\' && (uint8_t)*s >= 0x20) out.print(*s);
  out.print('"');
}

}  // namespace

// loop task, for every packet heard on the air: remember it, and queue it for the far end if it qualifies
void linkOnRx(const mesh::Packet* p) {
  if (!p) return;
  uint16_t types;
  uint8_t max_hops;
  {
    Lock l;
    if (!loaded || !cfg.on) return;
    types = cfg.types;
    max_hops = cfg.max_hops;
  }
  const uint32_t hk = hash32(p);
  heard.add(hk);
  if (!outq || !p->isRouteFlood()) return;
  const uint8_t type = p->getPayloadType();
  if (type > 15 || !(types & (1u << type)) || p->getPathHashCount() > max_hops) return;
  if (crossed.has(hk)) return;   // already sent, or it came from the link
  uint8_t raw[hxp::kLinkPktMax + 1];
  const uint8_t len = p->writeTo(raw);
  if (!len || len > hxp::kLinkPktMax) return;
  crossed.add(hk);
  if (!hxp::bucketTake(b_out, kOutPerMin, millis())) { d_outcap++; return; }
  if (out_count < kOut) {
    OutPkt& o = outq[(out_head + out_count) % kOut];
    o.len = len;
    memcpy(o.b, raw, len);
    out_count++;
  }
}

// loop task: keep the connection, send what's queued and a heartbeat, and hand back one verified packet to put on the
// air (returns its length, 0 for none). The radio gives each packet's time on air.
size_t linkTick(MQTTBridge& bridge, mesh::Radio& radio, uint32_t now_utc, uint8_t* pkt_out, size_t cap) {
  static Cfg c;   // this task's copy: the page can save new settings at any moment
  bool restart;
  {
    Lock l;
    load();
    if (cfg.on && cfg.until && now_utc >= 1700000000UL && now_utc > cfg.until)
      turnOff("its 24 hours ran out (turn it on again to renew)");
    restart = changed;
    changed = false;
    if (!restart) c = cfg;
  }
  if (restart) {   // close the old connection first, then take the new settings on the next pass
    stopClient();
    portENTER_CRITICAL(&lmux);
    in_count = 0;
    portEXIT_CRITICAL(&lmux);
    out_count = 0;   // what was queued for the old server doesn't go to the new one
    last_hb_ms = 0;
    memset(&b_out, 0, sizeof(b_out));
    over_at = over_n = 0;
    return 0;
  }
  if (!c.on) return 0;
  if (now_utc < 1700000000UL) { setState("waiting for the clock (NTP)"); return 0; }
  if (!client) { startClient(bridge, c); return 0; }
  if (!client->connected()) {
    char t[sizeof(state)];
    snprintf(t, sizeof(t), "connecting to %.40s", c.host);
    setState(t);
    return 0;
  }
  const uint32_t ms = millis();
  setState(peer_seen_utc && now_utc - peer_seen_utc < 180 ? "linked" : "connected, waiting for the far end");
  const uint8_t* me = selfPub();
  hxp::LinkHdr h = {hxp::KIND_PACKET, now_utc, 0, {0}};
  if (me) memcpy(h.sender, me, 4);
  if (!last_hb_ms || ms - last_hb_ms > 60000UL) {   // heartbeat: tells the far end we're here, even when quiet
    last_hb_ms = ms | 1;
    hxp::LinkHdr hb = h;
    hb.kind = hxp::KIND_HEARTBEAT;
    hb.counter = ++counter ^ (esp_random() << 16);
    publish(c.key, hb, nullptr, 0);
  }
  if (out_count) {   // one packet out per tick
    OutPkt& o = outq[out_head];
    h.counter = ++counter ^ (esp_random() << 16);
    if (publish(c.key, h, o.b, o.len)) n_out++;
    out_head = (out_head + 1) % kOut;
    out_count--;
  }

  InFrame f;
  bool got = false;
  portENTER_CRITICAL(&lmux);
  if (in_count) { f = inq[in_head]; in_head = (in_head + 1) % kIn; in_count--; got = true; }
  portEXIT_CRITICAL(&lmux);
  if (!got) return 0;
  hxp::LinkHdr g;
  const uint8_t* p;
  size_t pl;
  const hxp::LinkErr e = hxp::linkOpen(c.key, hmac, now_utc, f.b, f.len, &g, &p, &pl);
  if (e == hxp::LINK_OLD) { d_old++; return 0; }
  if (e != hxp::LINK_OK) { d_bad++; return 0; }
  if (ctrs.has(g.counter)) { d_old++; return 0; }   // replayed
  ctrs.add(g.counter);
  if (me && !memcmp(g.sender, me, 4)) return 0;     // our own
  {
    Lock l;
    if (changed) return 0;                             // the settings this frame belongs to are gone
    if (!cfg.peer_set) {                               // the first peer to link is the peer
      memcpy(cfg.peer, g.sender, 4);
      cfg.peer_set = 1;
      save();
    } else if (memcmp(cfg.peer, g.sender, 4) != 0) {   // someone else with the key: report, don't use
      d_other++;
      memcpy(other_sender, g.sender, 4);
      other_at = now_utc;
      return 0;
    }
    peer_seen_utc = now_utc;
  }
  if (g.kind == hxp::KIND_HEARTBEAT) { n_hb++; return 0; }
  if (pl > cap || pl < 2) { d_bad++; return 0; }
  // the packet's header says what it is: only the kinds picked, and only floods
  const uint8_t hdr = p[0];
  const uint8_t route = hdr & PH_ROUTE_MASK, type = (hdr >> PH_TYPE_SHIFT) & PH_TYPE_MASK;
  if ((route != ROUTE_TYPE_FLOOD && route != ROUTE_TYPE_TRANSPORT_FLOOD) || !(c.types & (1u << type))) { d_type++; return 0; }
  static mesh::Packet tmp;
  if (!tmp.readFrom(p, (uint8_t)pl)) { d_bad++; return 0; }
  const uint32_t hk = hash32(&tmp);
  if (crossed.has(hk)) { d_loop++; return 0; }                    // it went out from here, or already came in
  if (heard.has(hk)) { d_heard++; crossed.add(hk); return 0; }    // already on our air
  // airtime: the link's share of the last hour (with a 3-minute burst allowance), and the law
  const uint32_t toa = radio.getEstAirtimeFor((int)pl);
  Lock l;   // the status page rolls the airtime record too
  if (changed) return 0;   // turned off or set up again meanwhile
  rollInj(ms);
  const uint32_t share_hour = (uint32_t)c.share * 3600UL, share_min = (uint32_t)c.share * 60UL * 3UL;
  if (injHour() + toa > share_hour || inj_min[inj_slot % 60] + toa > share_min) {
    d_air++;
    if (!over_at || ms - over_at > 3600000UL) { over_at = ms | 1; over_n = 0; }
    if (++over_n >= kOverLimit) {
      turnOff("the far end kept sending far more than the airtime cap");
      alert(ALERT_SILENT | ALERT_HOT, "Mesh link turned itself off: the other end kept sending far more than the airtime cap.");
    }
    return 0;
  }
  const uint16_t law = dutyLimit();
  if (law && txHourMs() + toa > (uint32_t)law * 3600UL * 8UL / 10UL) { d_duty++; return 0; }
  inj_min[inj_slot % 60] += toa;
  crossed.add(hk);
  memcpy(pkt_out, p, pl);
  n_in++;
  return pl;
}

void linkMarkInjected(const mesh::Packet* p) { crossed.add(hash32(p)); }

// From the web page. Turning it on needs confirm == "I understand this can flood the mesh"; an empty password or key
// keeps the saved one. Turning it on again renews its 24 hours.
bool linkConfigure(const LinkSettings& s, char* err, size_t err_len) {
  Lock l;
  load();
  if (!s.on) {
    if (cfg.on) turnOff("turned off on the page");
    return true;
  }
  Cfg c = cfg;
  if (!s.confirm || strcmp(s.confirm, "I understand this can flood the mesh") != 0) {
    snprintf(err, err_len, "type the confirmation exactly");
    return false;
  }
  if (!hxp::hostOk(s.host)) { snprintf(err, err_len, "server: a host name (lower case) or IPv4 address"); return false; }
  if (presetHost(s.host) || hxp::publicBroker(s.host)) {
    snprintf(err, err_len, "that is a shared or public server: use a private one you both run");
    return false;
  }
  if (s.port < 1 || s.port > 65535) { snprintf(err, err_len, "port: 1 to 65535"); return false; }
  if (!hxp::credOk(s.user, 1, 48)) { snprintf(err, err_len, "username: 1-48 characters, no spaces or quotes"); return false; }
  if (s.pass && *s.pass && !hxp::credOk(s.pass, 8, 64)) {
    snprintf(err, err_len, "password: 8-64 characters, no spaces or quotes");
    return false;
  }
  if (s.key && *s.key && !hxp::parseKey(s.key, c.key)) { snprintf(err, err_len, "the link key is 64 hex characters"); return false; }
  bool any = false;
  for (int i = 0; i < 32; i++) if (c.key[i]) any = true;
  if (!any) { snprintf(err, err_len, "set a link key"); return false; }
  if (!s.types || (s.types & ~kAllowedTypes) || s.types > 0xFFFF) { snprintf(err, err_len, "pick what to carry"); return false; }
  if (s.hops > 3) { snprintf(err, err_len, "hops: 0 to 3"); return false; }
  const uint16_t law = dutyLimit();
  const uint32_t max_share = law ? (law / 2 ? law / 2 : 1) : 100;   // at most half the legal limit, 10 % where none
  if (s.share < 1 || s.share > max_share) {
    snprintf(err, err_len, "airtime share: 0.1 to %u.%u %% here", (unsigned)(max_share / 10), (unsigned)(max_share % 10));
    return false;
  }
  const uint32_t now = (uint32_t)time(nullptr);
  if (now < 1700000000UL) { snprintf(err, err_len, "the node has no clock yet (NTP): try again shortly"); return false; }
  const bool server_changed = strcmp(c.host, s.host) != 0 || c.port != s.port;
  strlcpy(c.host, s.host, sizeof(c.host));
  c.port = (uint16_t)s.port;
  strlcpy(c.user, s.user, sizeof(c.user));
  if (s.pass && *s.pass) strlcpy(c.pass, s.pass, sizeof(c.pass));
  if (!c.pass[0]) { snprintf(err, err_len, "set the server password"); return false; }
  if ((s.key && *s.key) || server_changed) c.peer_set = 0;   // a new key or server pairs again
  c.on = 1;
  c.types = (uint16_t)s.types;
  c.max_hops = (uint8_t)s.hops;
  c.share = (uint16_t)s.share;
  c.until = now + kLifeS;
  const Cfg old = cfg;
  cfg = c;
  if (!save()) { cfg = old; snprintf(err, err_len, "can't save"); return false; }
  changed = true;   // the loop task connects with the new settings
  peer_seen_utc = 0;
  last_off[0] = 0;
  snprintf(state, sizeof(state), "starting");
  return true;
}

bool linkRepair() {   // forget the pinned peer: the next one to link is accepted
  Lock l;
  load();
  cfg.peer_set = 0;
  other_at = 0;
  return save();
}

void writeLink(Print& out) {
  Lock l;
  load();
  bool key_set = false;
  for (int i = 0; i < 32; i++) if (cfg.key[i]) key_set = true;
  rollInj(millis());
  const uint32_t now = (uint32_t)time(nullptr);
  out.printf("{\"on\":%s,\"host\":", cfg.on ? "true" : "false");
  jsonText(out, cfg.host);
  out.printf(",\"port\":%u,\"user\":", (unsigned)cfg.port);
  jsonText(out, cfg.user);
  out.printf(",\"pass_set\":%s,\"key_set\":%s,\"types\":%u,\"hops\":%u,\"share\":%u,\"law\":%u,\"until\":%lu,\"now\":%lu,"
             "\"peer_seen\":%lu",
             cfg.pass[0] ? "true" : "false", key_set ? "true" : "false", cfg.types, cfg.max_hops, cfg.share, dutyLimit(),
             (unsigned long)cfg.until, (unsigned long)now, (unsigned long)peer_seen_utc);
  if (cfg.peer_set) out.printf(",\"peer\":\"%02x%02x%02x%02x\"", cfg.peer[0], cfg.peer[1], cfg.peer[2], cfg.peer[3]);
  if (other_at)
    out.printf(",\"other\":\"%02x%02x%02x%02x\",\"other_at\":%lu", other_sender[0], other_sender[1], other_sender[2],
               other_sender[3], (unsigned long)other_at);
  out.printf(",\"air_hour_ms\":%lu,\"tx_hour_ms\":%lu,\"out\":%lu,\"in\":%lu,\"heartbeats\":%lu,"
             "\"dropped\":{\"airtime\":%lu,\"law\":%lu,\"loop\":%lu,\"heard_here\":%lu,\"other_sender\":%lu,\"bad\":%lu,"
             "\"old\":%lu,\"kind\":%lu,\"out_cap\":%lu},\"state\":",
             (unsigned long)injHour(), (unsigned long)txHourMs(), (unsigned long)n_out, (unsigned long)n_in, (unsigned long)n_hb,
             (unsigned long)d_air, (unsigned long)d_duty, (unsigned long)d_loop, (unsigned long)d_heard, (unsigned long)d_other,
             (unsigned long)d_bad, (unsigned long)d_old, (unsigned long)d_type, (unsigned long)d_outcap);
  jsonText(out, state);
  out.print(",\"last_off\":");
  jsonText(out, last_off);
  out.print('}');
}

}  // namespace hx

#endif  // HOPTICS_M7
