// Hoptics M7: rollback after a bad update, and the read-only stats feed for Home Assistant / Grafana.
#include "HopticsData.h"
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_random.h>

namespace hx {

// ---- rollback. Before restarting into a new image the node notes which slot it came from. The new image
// counts its starts; if it can't stay up for 3 minutes three times in a row, the node switches back to the
// previous slot. A good run clears the note.
void markUpdateInstalled() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  if (!running) return;
  Preferences p;
  if (!p.begin("hxboot", false)) return;
  p.putString("prev", running->label);
  p.putUChar("tries", 0);
  p.putBool("pending", true);
  p.end();
}

void bootCheck() {
  Preferences p;
  if (!p.begin("hxboot", false)) return;
  if (!p.getBool("pending", false)) { p.end(); return; }
  const uint8_t tries = p.getUChar("tries", 0) + 1;
  p.putUChar("tries", tries);
  const String prev = p.getString("prev", "");
  if (tries <= 3) { p.end(); return; }
  p.putBool("pending", false);  // whatever happens next, don't loop
  p.end();
  const esp_partition_t* back = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, prev.c_str());
  if (back && back != esp_ota_get_running_partition() && esp_ota_set_boot_partition(back) == ESP_OK) {
    Serial.println("Hoptics: new firmware kept failing, going back to the previous one");
    delay(200);
    ESP.restart();
  }
}

// ---- an update held for the button
namespace {
enum : uint8_t { U_NONE, U_WAITING, U_ACCEPTED, U_DECLINED, U_FAILED };
volatile uint8_t upd = U_NONE;
uint32_t upd_since = 0, upd_accepted = 0, btn_down_at = 0, btn_last_up = 0;
bool btn_was_down = true;  // a press counts only after the button was seen up
uint8_t presses = 0;

// erases the start of the slot holding the update, so it can't be started later by anything
void updWipe() {
  if (const esp_partition_t* p = esp_ota_get_next_update_partition(nullptr)) esp_partition_erase_range(p, 0, 4096);
}
void updDecline(const char* why) {
  updWipe();
  upd = U_DECLINED;
  Serial.printf("Hoptics: update not installed (%s)\n", why);
}
void updAccept(uint32_t now) {
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  markUpdateInstalled();  // the new image goes back to this one if it can't stay up
  if (!next || esp_ota_set_boot_partition(next) != ESP_OK) {
    updWipe();
    upd = U_FAILED;
    Serial.println("Hoptics: update accepted but couldn't be selected to start");
    return;
  }
  upd = U_ACCEPTED;
  upd_accepted = now | 1;
  Serial.println("Hoptics: update accepted with the button, restarting into it");
}
}  // namespace

bool updateHold() {
  // Update.end() has set the new image to start next: the running one starts again until the button says otherwise
  const esp_partition_t* run = esp_ota_get_running_partition();
  if (!run || esp_ota_set_boot_partition(run) != ESP_OK) {
    updWipe();
    return false;
  }
  upd_since = millis() | 1;
  btn_was_down = true;
  btn_down_at = btn_last_up = 0;
  presses = 0;
  upd = U_WAITING;
  return true;
}

bool updateWaiting() { return upd == U_WAITING; }

void updateButton(bool down, uint32_t now) {
  if (upd != U_WAITING) return;
  if (down && !btn_was_down) btn_down_at = now | 1;
  if (!down && btn_was_down && btn_down_at) {  // released: a short press counts
    if (now - btn_down_at < 600) {
      presses = (btn_last_up && now - btn_last_up < 800) ? presses + 1 : 1;
      btn_last_up = now | 1;
      if (presses >= 2) updAccept(now);
    }
    btn_down_at = 0;
  }
  if (down && btn_down_at && now - btn_down_at >= 2000) updDecline("button held");
  btn_was_down = down;
}

void updateTick(uint32_t now) {
  if (upd == U_WAITING && now - upd_since > 120000UL) updDecline("nobody pressed the button in two minutes");
  if (upd == U_ACCEPTED && now - upd_accepted > 1500) {
    delay(100);
    ESP.restart();
  }
}

void writeUpdate(Print& out) {
  static const char* const S[] = {"", "waiting", "accepted", "declined", "failed"};
  out.printf("{\"s\":\"%s\"}", S[upd < 5 ? upd : 0]);
}

void bootGood() {
  Preferences p;
  if (!p.begin("hxboot", false)) return;
  if (p.getBool("pending", false)) {
    p.putBool("pending", false);
    Serial.println("Hoptics: new firmware confirmed");
  }
  p.end();
}

// ---- stats token: lets Home Assistant or Prometheus read numbers (nothing else) without the admin password
namespace {
char token[33];
}

void statsBegin() {
  Preferences p;
  if (!p.begin("hxstats", true)) return;
  String t = p.getString("token", "");
  p.end();
  if (t.length() == 32) strlcpy(token, t.c_str(), sizeof(token));
}

bool statsTokenOk(const char* t) {
  if (!token[0] || !t || strlen(t) != 32) return false;
  uint8_t diff = 0;  // constant time
  for (int i = 0; i < 32; i++) diff |= (uint8_t)(t[i] ^ token[i]);
  return diff == 0;
}

// new random token ("" turns the feed off); returns it so the page can show it once
const char* statsNewToken(bool off) {
  Preferences p;
  if (!p.begin("hxstats", false)) return "";
  if (off) {
    token[0] = 0;
    p.remove("token");
  } else {
    uint8_t r[16];
    esp_fill_random(r, sizeof(r));
    for (int i = 0; i < 16; i++) sprintf(token + i * 2, "%02x", r[i]);
    p.putString("token", token);
  }
  p.end();
  return token;
}

bool statsOn() { return token[0] != 0; }

}  // namespace hx

namespace hx {
// Green status LED: 0 no network (slow blink), 1 online (short blip every 3 s), 2 setup hotspot (fast blink),
// 3 button held (solid).
void ledTick(uint8_t state) {
#ifdef PIN_STATUS_LED
  static bool init = false;
  if (!init) { pinMode(PIN_STATUS_LED, OUTPUT); init = true; }
  const uint32_t t = millis();
  bool lit;
  switch (state) {
    case 0: lit = (t % 2000) < 1000; break;
    case 2: lit = (t % 250) < 125; break;
    case 3: lit = true; break;
    case 4: { const uint32_t m = t % 1000; lit = m < 80 || (m >= 200 && m < 280); break; }  // double blink
    default: lit = (t % 3000) < 60; break;
  }
  digitalWrite(PIN_STATUS_LED, lit ? LED_STATE_ON : !LED_STATE_ON);
#else
  (void)state;
#endif
}
}  // namespace hx

// ---- Scheduled weekly restart (off until set). Day and hour are UTC; the page converts from local time.
// Never within 2 hours of starting, so a wrong clock can't make it restart over and over.
namespace hx {
namespace {
int8_t sched_day = -1, sched_hour = 0;   // day -1 = off; 0 = Sunday
bool sched_loaded = false;
void schedLoad() {
  if (sched_loaded) return;
  sched_loaded = true;
  Preferences p;
  if (!p.begin("hxsched", true)) return;
  const int d = p.getChar("day", -1), h = p.getChar("hour", 0);
  p.end();
  if (d >= 0 && d <= 6 && h >= 0 && h <= 23) { sched_day = d; sched_hour = h; }
}
}  // namespace

bool schedSet(int day, int hour) {
  if (day < -1 || day > 6 || hour < 0 || hour > 23) return false;
  Preferences p;
  if (!p.begin("hxsched", false)) return false;
  p.putChar("day", (int8_t)day);
  p.putChar("hour", (int8_t)hour);
  p.end();
  sched_day = day;
  sched_hour = hour;
  sched_loaded = true;
  return true;
}

void writeSched(Print& out) {
  schedLoad();
  out.printf("{\"day\":%d,\"hour\":%d}", sched_day, sched_hour);
}

bool schedDue(uint32_t rtc, uint32_t uptime_s) {
  schedLoad();
  if (sched_day < 0 || rtc < 1700000000UL || uptime_s < 7200) return false;
  const uint32_t days = rtc / 86400UL;
  const int dow = (int)((days + 4) % 7);   // 1970-01-01 was a Thursday
  const int hour = (int)((rtc / 3600UL) % 24);
  const int minute = (int)((rtc / 60UL) % 60);
  return dow == sched_day && hour == sched_hour && minute < 30;
}
}  // namespace hx
