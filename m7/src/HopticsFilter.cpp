// Hoptics M7: forward filters, the extra rules a repeater can apply before it resends a flood packet.
//  - airtime reserve: stop repeating floods while this node's own transmitting passes a share of the last minute
//  - per-type caps: at most N floods of a payload type a minute (adverts, say)
//  - path ID sizes: forward only floods whose path uses the 1, 2 or 3-byte IDs you pick
//  - block list: don't repeat floods handed to us by (or adverts from) the repeater IDs listed
// Direct-routed packets are never filtered: someone chose this node as their route. All off by default.
// MIT licence.
#ifdef HOPTICS_M7

#include <Arduino.h>
#include <Preferences.h>
#include <Packet.h>
#include "HopticsData.h"
#include "HopticsPure.h"

namespace hx {
namespace {

portMUX_TYPE fmux = portMUX_INITIALIZER_UNLOCKED;

struct Cfg {
  uint8_t reserve;              // 0 off, else 1-50 (% of the last minute this node may spend transmitting)
  uint8_t caps[hxp::kTypes];    // floods a minute per payload type, 0 = no cap
  uint8_t hash_ok;              // bit 0: 1-byte IDs, bit 1: 2-byte, bit 2: 3-byte
  uint8_t nblock;
  uint8_t block[hxp::kBlockMax][3];
  uint8_t block_len[hxp::kBlockMax];
};
Cfg cfg = {0, {0}, 7, 0, {{0}}, {0}};
bool loaded = false;

hxp::Bucket buckets[hxp::kTypes];
uint32_t air[12];            // transmit ms in 5-second buckets, the last minute
uint32_t air_slot_t = 0;     // millis()/5000 of the newest bucket
uint32_t hour[60];           // transmit ms in 1-minute buckets, the last hour (duty-cycle law is measured hourly)
uint32_t hour_slot_t = 0;
float radio_mhz = 0, radio_bw = 0;
uint32_t n_pass, n_reserve, n_cap, n_hash, n_block;

void load() {
  if (loaded) return;
  loaded = true;
  Preferences p;
  if (!p.begin("hxfwd", true)) return;
  Cfg c;
  if (p.getBytes("cfg", &c, sizeof(c)) == sizeof(c) && c.reserve <= 50 && c.hash_ok >= 1 && c.hash_ok <= 7 &&
      c.nblock <= hxp::kBlockMax) {
    bool ok = true;
    for (int i = 0; i < c.nblock; i++) if (c.block_len[i] < 1 || c.block_len[i] > 3) ok = false;
    for (int i = 0; i < hxp::kTypes; i++) if (c.caps[i] > 250) ok = false;
    if (ok) cfg = c;
  }
  p.end();
}

void rollAir(uint32_t now_ms) {   // caller holds fmux
  const uint32_t slot = now_ms / 5000UL;
  if (slot - air_slot_t >= 12) { memset(air, 0, sizeof(air)); air_slot_t = slot; return; }
  while (air_slot_t != slot) { air_slot_t++; air[air_slot_t % 12] = 0; }
}

void rollHour(uint32_t now_ms) {   // caller holds fmux
  const uint32_t slot = now_ms / 60000UL;
  if (slot - hour_slot_t >= 60) { memset(hour, 0, sizeof(hour)); hour_slot_t = slot; return; }
  while (hour_slot_t != slot) { hour_slot_t++; hour[hour_slot_t % 60] = 0; }
}

}  // namespace

void fwdNoteTx(uint32_t air_ms) {
  const uint32_t now = millis();
  portENTER_CRITICAL(&fmux);
  rollAir(now);
  air[air_slot_t % 12] += air_ms;
  rollHour(now);
  hour[hour_slot_t % 60] += air_ms;
  portEXIT_CRITICAL(&fmux);
}

// everything this node transmitted in the last hour, in ms
uint32_t txHourMs() {
  portENTER_CRITICAL(&fmux);
  rollHour(millis());
  uint32_t sum = 0;
  for (int i = 0; i < 60; i++) sum += hour[i];
  portEXIT_CRITICAL(&fmux);
  return sum;
}

void setRadio(float freq_mhz, float bw_khz) {
  portENTER_CRITICAL(&fmux);
  radio_mhz = freq_mhz;
  radio_bw = bw_khz;
  portEXIT_CRITICAL(&fmux);
}

// the legal duty-cycle limit at this node's frequency, in tenths of a percent (0: none applies)
uint16_t dutyLimit() {
  float f, b;
  portENTER_CRITICAL(&fmux);
  f = radio_mhz;
  b = radio_bw;
  portEXIT_CRITICAL(&fmux);
  if (f == 0) return 1;   // not known yet: strictest
  return hxp::dutyLimitPermille(f, b);
}

// share of the last minute spent transmitting, in tenths of a percent
static uint32_t txPermille(uint32_t now) {
  rollAir(now);
  uint32_t sum = 0;
  for (int i = 0; i < 12; i++) sum += air[i];
  return sum / 60;   // ms per 60000 ms -> permille
}

bool fwdAllowed(const mesh::Packet* p) {
  if (!p) return true;
  load();
  if (!p->isRouteFlood()) return true;
  const uint32_t now = millis();
  bool ok = true;
  portENTER_CRITICAL(&fmux);
  const uint8_t hs = p->getPathHashSize(), hc = p->getPathHashCount();
  const uint8_t type = p->getPayloadType() & 15;
  if (cfg.hash_ok != 7 && hs >= 1 && hs <= 3 && !(cfg.hash_ok & (1 << (hs - 1)))) {
    n_hash++; ok = false;
  } else if (cfg.nblock && hc > 0 && hs >= 1 && hs <= 3 && (uint32_t)hc * hs <= sizeof(p->path) &&
             hxp::blocked(&p->path[(hc - 1) * hs], hs, cfg.block, cfg.block_len, cfg.nblock)) {
    n_block++; ok = false;   // handed to us by a blocked repeater
  } else if (cfg.nblock && type == PAYLOAD_TYPE_ADVERT && p->payload_len >= 3 &&
             hxp::blocked(p->payload, 3, cfg.block, cfg.block_len, cfg.nblock)) {
    n_block++; ok = false;   // an advert from a blocked node
  } else if (cfg.reserve && txPermille(now) >= (uint32_t)cfg.reserve * 10) {
    n_reserve++; ok = false;
  } else if (cfg.caps[type] && !hxp::bucketTake(buckets[type], cfg.caps[type], now)) {
    n_cap++; ok = false;
  } else {
    n_pass++;
  }
  portEXIT_CRITICAL(&fmux);
  return ok;
}

// from the web page: reserve (0-50), hash (1-7), caps ("n,n,..."), block ("a1,b2c3")
bool fwdConfigure(const char* reserve, const char* hash, const char* caps, const char* block, char* err, size_t err_len) {
  load();
  Cfg c;
  portENTER_CRITICAL(&fmux);
  c = cfg;
  portEXIT_CRITICAL(&fmux);
  uint32_t v;
  if (reserve) {
    if (!hxp::parseUintZ(reserve, 0, 50, &v)) { snprintf(err, err_len, "airtime reserve: 0 (off) to 50 %%"); return false; }
    c.reserve = (uint8_t)v;
  }
  if (hash) {
    if (!hxp::parseUintZ(hash, 1, 7, &v)) { snprintf(err, err_len, "pick at least one path ID size"); return false; }
    c.hash_ok = (uint8_t)v;
  }
  if (caps && !hxp::parseCaps(caps, c.caps)) { snprintf(err, err_len, "caps: up to 16 numbers, 0 to 250"); return false; }
  if (block && !hxp::parseBlock(block, c.block, c.block_len, &c.nblock)) {
    snprintf(err, err_len, "block list: up to 16 IDs of 2, 4 or 6 hex characters");
    return false;
  }
  Preferences p;
  if (!p.begin("hxfwd", false)) { snprintf(err, err_len, "can't save"); return false; }
  const bool saved = p.putBytes("cfg", &c, sizeof(c)) == sizeof(c);
  p.end();
  if (!saved) { snprintf(err, err_len, "can't save"); return false; }
  portENTER_CRITICAL(&fmux);
  cfg = c;
  memset(buckets, 0, sizeof(buckets));   // new caps start full
  portEXIT_CRITICAL(&fmux);
  return true;
}

void writeFwd(Print& out) {
  load();
  Cfg c;
  uint32_t pass, res, cap, hsh, blk, tx;
  portENTER_CRITICAL(&fmux);
  c = cfg; pass = n_pass; res = n_reserve; cap = n_cap; hsh = n_hash; blk = n_block; tx = txPermille(millis());
  portEXIT_CRITICAL(&fmux);
  out.printf("{\"reserve\":%u,\"hash\":%u,\"caps\":[", c.reserve, c.hash_ok);
  for (int i = 0; i < hxp::kTypes; i++) out.printf("%s%u", i ? "," : "", c.caps[i]);
  out.print("],\"block\":[");
  for (int i = 0; i < c.nblock && i < hxp::kBlockMax; i++) {
    out.print(i ? ",\"" : "\"");
    for (int j = 0; j < c.block_len[i] && j < 3; j++) out.printf("%02x", c.block[i][j]);
    out.print('"');
  }
  const uint32_t hr = txHourMs();
  out.printf("],\"duty_limit\":%u,\"tx_hour_ms\":%lu", dutyLimit(), (unsigned long)hr);
  out.printf(",\"passed\":%lu,\"dropped\":{\"reserve\":%lu,\"cap\":%lu,\"hash\":%lu,\"block\":%lu},\"tx_permille\":%lu}",
             (unsigned long)pass, (unsigned long)res, (unsigned long)cap, (unsigned long)hsh, (unsigned long)blk,
             (unsigned long)tx);
}

}  // namespace hx

#endif  // HOPTICS_M7
