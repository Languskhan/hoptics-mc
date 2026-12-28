#pragma once

// which board this dashboard build is for (the M7 unless the env says otherwise): the name it goes by in alerts and
// Home Assistant, and the id its firmware images carry ("HXBOARD:<id>;"), checked before any update is taken
#ifndef HX_BOARD_ID
#define HX_BOARD_ID "m7"
#endif
#ifndef HX_BRAND
#define HX_BRAND "Hoptics M7"
#endif
#ifndef HX_MODEL
#define HX_MODEL "ThinkNode M7"
#endif
// Hoptics M7: what the dashboard shows. The mesh loop records packets, adverts, neighbours and a sample every
// 5 minutes; the web server (async_tcp task) writes them as JSON. One mutex guards it all; the buffers live in PSRAM.
#include <Arduino.h>
#include <Packet.h>

namespace mesh { class Mesh; class Radio; }
class MQTTBridge;

namespace hx {

struct Sample {         // one 5-minute sample; counters are totals since boot (the page takes differences)
  uint32_t t;           // RTC seconds
  uint32_t up;          // uptime seconds
  int16_t noise;        // dBm
  uint32_t tx_ms, rx_ms;
  uint32_t recv, sent, recv_flood, recv_direct, sent_flood, sent_direct, rx_err;
  uint32_t flood_uniq, flood_dup;   // filled in by addSample: flood packets heard once vs again (copies)
  uint16_t nbr_strong;              // neighbours with SNR >= 0 heard in the last 24 h
  int16_t nbr_snr4;                 // their average SNR x4
  uint32_t mqtt_ok, mqtt_err;       // MQTT publishes, all slots, since boot
  uint32_t heap;                    // free internal heap
  int16_t temp;                     // chip temperature, degrees C
};

struct Neighbour { uint8_t pub[4]; int8_t snr4; uint32_t heard; uint32_t advert; };

void begin();
void setSelf(const uint8_t* pub, const char* name, double lat, double lon);
void onPacket(bool tx, const mesh::Packet* p, int len, float snr, float rssi, float score, uint32_t air_ms);
void onAdvert(const uint8_t* pub, uint8_t type, const char* name, bool has_loc, int32_t lat, int32_t lon,
              float snr, uint8_t hops, uint32_t now);
void addSample(const Sample& s);
void setNeighbours(const Neighbour* n, int count);

// JSON writers (call from the web server). Replies are size-capped; the page pages through them.
void writePackets(Print& out, uint32_t since);
void writeHistory(Print& out, uint32_t from_i, uint32_t after_t = 0);
void writeNodes(Print& out);
void writeSelf(Print& out);
void writeRaw(Print& out, uint32_t seq);   // one packet's bytes, for the detail view

// Region nodes from a CoreScope analyzer the owner sets (HopticsRegion.cpp fills them; a refresh builds a new list,
// then swaps it in). Off until an address is set.
bool regionConfigure(const char* url, char* err, size_t err_len);
void regionSource(char* out, size_t n);
void writeAreas(Print& out);   // the analyzer's area codes with names and coordinates
// Regional feed: the analyzer's newest 50 packets, fetched every 20 s while the page asks for it
void writeFeed(Print& out);
void regionClear();
void startRegion();
void regionBegin();
void addRegionNode(const uint8_t* pub, uint8_t type, const char* name, bool has_loc, int32_t lat, int32_t lon,
                   uint32_t seen, uint32_t relays_24h);
void regionDone(bool ok, int total, const char* err);
void writeRegion(Print& out, uint32_t from_i);

// Channel chat from the dashboard: the page queues one message, the mesh loop sends it (one at a time,
// at least 5 s apart). Channel packets heard or sent are served with their bytes so the page can decrypt them.
constexpr int kChatMax = 140;
bool queueChannelMsg(const uint8_t key[16], const char* text);
bool takeChannelMsg(uint8_t key[16], char* text, size_t n);
void writeGroup(Print& out, uint32_t since);

// Rollback and stats feed (HopticsSafety.cpp)
void markUpdateInstalled();
void ledTick(uint8_t state);
// Scheduled weekly restart: day 0-6 (Sunday = 0) and hour in UTC, day -1 = off
bool schedSet(int day, int hour, const char* tz = nullptr);   // tz: the page's time-zone plan (local day/hour)
void writeSched(Print& out);
bool schedDue(uint32_t rtc, uint32_t uptime_s);   // 0 offline, 1 online, 2 setup hotspot, 3 button held
void bootCheck();
void bootGood();
void statsBegin();
bool statsOn();
bool statsTokenOk(const char* t);
const char* statsNewToken(bool off);
void writeMetrics(Print& out);

// Discord alerts (HopticsAlerts.cpp)
enum : uint8_t { ALERT_SILENT = 1, ALERT_DAILY = 2, ALERT_NEW = 4, ALERT_SPOT = 8, ALERT_HOT = 16 };
void spotCheck();
void alertsBegin();
void alertsTick();   // from the region task only
// Reach's server lookups (HopticsReach.cpp): the page asks, the region task fetches, the page takes the reply once
void reachBegin();
uint32_t reachAsk(const char* kind, const char* arg, int days, char* err, size_t err_len);   // 0: not taken, reason in err
int reachTake(uint32_t id, char** body, size_t* len, char* err, size_t err_len);   // 0 working, 1 done (free body), -1 failed
void reachTick();    // from the region task only
void regionWake();   // run the region task's next pass now
// the region task's one connection to the region's server: GET base+path, kept open between requests (HopticsReach.cpp)
bool regionGet(const char* base, const char* path, size_t cap, uint32_t wait_ms, char** out, size_t* len, char* err, size_t err_len);
void regionClose();  // before anything else on that task opens a connection
bool alertsWanted(uint8_t kind);
void alert(uint8_t kind, const char* text);
void alertName(char* dst, size_t n, const char* name);  // a node name made safe for Discord
bool alertsConfigure(const char* url, uint8_t flags, char* err, size_t err_len);
void alertsTest();
void writeAlerts(Print& out);

// Direct messages from the dashboard (HopticsDm.cpp): a second, chat identity beside the repeater. Off until the
// owner turns it on. The mesh loop sends; the web server only queues and reads.
constexpr int kDmMax = 150;
const uint8_t* selfPub();
void dmBegin();
void dmTick(mesh::Mesh& m);
void dmOnRx(const mesh::Packet* p);
void dmOnAdvert(const uint8_t* pub, uint8_t type, const char* name, uint32_t now);
bool dmQueue(const uint8_t pub[32], const char* text);
bool dmAdvert();
bool dmEnable(bool enable, const char* name);
bool dmSaveContact(const uint8_t pub[32], const char* name, bool keep, uint8_t type);  // type ADV_TYPE_*
void writeDm(Print& out, uint32_t since, uint32_t have = 0);   // have: the page's last "h"; unchanged -> tiny reply
// Home Assistant discovery (HopticsHA.cpp): a dozen retained config messages to one of the owner's own MQTT
// servers, pointing at the status topic the node already publishes. Off until a slot is picked.
void haTick(MQTTBridge& bridge);
bool haConfigure(int slot, bool slot_is_custom, char* err, size_t err_len);
void haResend();
void writeHa(Print& out);
// Remote admin of another repeater or room, using the chat identity as the client (needs DMs on).
// The password is only held until the login packet is built, then wiped; it is never stored or shown.
int adminLogin(const uint8_t pub[32], const char* pw);
bool adminCmd(const char* text);
void adminLogout();
void writeAdmin(Print& out);
// Trace route: out along the given repeater IDs and back (the last ID is usually the first one, reversed path)
constexpr int kTraceMax = 16;
bool traceStart(const uint8_t* path, int n);
void writeTrace(Print& out);
// Room posts (room roles): mirrored by the mesh loop; the page can post as the room
constexpr int kRoomPosts = 32, kRoomMax = 140;
struct RoomPost { uint8_t author[4]; uint32_t t; bool mine; char text[152]; };
void roomSetPosts(const RoomPost* p, int n);
bool roomQueuePost(const char* text);
bool roomTakePost(char* out, size_t n);
void writeRoom(Print& out);

// forward filters (HopticsFilter.cpp)
void fwdNoteTx(uint32_t air_ms);
bool fwdAllowed(const mesh::Packet* p);   // false: don't repeat this flood
bool fwdConfigure(const char* reserve, const char* hash, const char* caps, const char* block, char* err, size_t err_len);
void writeFwd(Print& out);
uint32_t txHourMs();                                  // this node's transmitting, the last hour (ms)
void setRadio(float freq_mhz, float bw_khz);          // for the duty-cycle law
uint16_t dutyLimit();                                 // tenths of a percent at this frequency, 0 = none

// HTTPS (HopticsTls.cpp)
void tlsBegin();
bool tlsActive();
bool tlsSet(bool on);
void writeTls(Print& out);
const uint8_t* tlsCert(size_t& len);
uint32_t tlsClientIp(uint16_t port);   // whose browser is behind this connection from 127.0.0.1 (its source port); 0: unknown

// mesh link over a private MQTT server the two owners run (HopticsLink.cpp)
struct LinkSettings {
  bool on;
  const char* host; uint32_t port; const char* user; const char* pass;   // pass empty: keep the saved one
  const char* key;                                                       // 64 hex, or empty: keep the saved one
  uint32_t types, hops, share;                                           // share: tenths of a percent of airtime
  const char* confirm;
};
void linkOnRx(const mesh::Packet* p);
size_t linkTick(MQTTBridge& bridge, mesh::Radio& radio, uint32_t now_utc, uint8_t* pkt_out, size_t cap);
void linkMarkInjected(const mesh::Packet* p);
bool linkConfigure(const LinkSettings& s, char* err, size_t err_len);
bool linkRepair();
void writeLink(Print& out);

// regions this node's neighbours carry, from "discover.scopes"
struct Scope { uint8_t pub[4]; int8_t snr4; char scopes[96]; };
void setScopes(const Scope* s, int n);
void writeScopes(Print& out);

}  // namespace hx
