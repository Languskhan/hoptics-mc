// The mesh link under fire: the page saves, turns off, re-pairs and reads the link while the mesh loop is using it.
// Runs the real HopticsLink.cpp with the loop task and the web task as threads.
#include <Arduino.h>
#include <Dispatcher.h>
#include <ctime>
#include "HopticsData.h"
#include <helpers/bridges/MQTTBridge.h>

std::atomic<int> PsychicMqttClient::live{0}, PsychicMqttClient::sent{0};
namespace hx {
const uint8_t* selfPub() { static const uint8_t k[32] = {1, 2, 3, 4}; return k; }
uint16_t dutyLimit() { return 0; }
uint32_t txHourMs() { return 0; }
void alert(uint8_t, const char*) {}
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static const char* kKey = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";
static hx::LinkSettings on(const char* host) {
  return {true, host, 8883, "user", "password1", kKey, 1u << PAYLOAD_TYPE_GRP_TXT, 3, 10,
          "I understand this can flood the mesh"};
}
static std::string status() { Print p; hx::writeLink(p); return p.s; }

int main() {
  MQTTBridge bridge;
  mesh::Radio radio;
  std::atomic<bool> stop{false};
  std::thread loop([&] {
    uint8_t out[256];
    mesh::Packet p;
    p.header = PAYLOAD_TYPE_GRP_TXT << PH_TYPE_SHIFT | ROUTE_TYPE_FLOOD;
    p.n = 20;
    for (uint32_t i = 0; !stop; i++) {
      memcpy(p.body, &i, 4);
      hx::linkOnRx(&p);
      hx::linkTick(bridge, radio, (uint32_t)time(nullptr), out, sizeof(out));
      std::this_thread::yield();
    }
  });
  char err[96];
  for (int i = 0; i < 1500; i++) {
    char host[32];
    snprintf(host, sizeof(host), "broker%d.example.org", i % 7);
    err[0] = 0;
    CHECK(hx::linkConfigure(on(host), err, sizeof(err)));
    std::this_thread::sleep_for(std::chrono::microseconds(300 + i % 5 * 200));
    if (i % 3 == 0) hx::linkRepair();
    const std::string s = status();
    CHECK(s.find(host) != std::string::npos && s.back() == '}');
    if (i % 2) { hx::LinkSettings off = {}; CHECK(hx::linkConfigure(off, err, sizeof(err))); }
  }
  // off means off: the connection closes and nothing more is sent
  hx::LinkSettings off = {};
  hx::linkConfigure(off, err, sizeof(err));
  for (int i = 0; i < 200 && PsychicMqttClient::live; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  CHECK(PsychicMqttClient::live == 0);
  const int before = PsychicMqttClient::sent;
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK(PsychicMqttClient::sent == before);
  CHECK(status().find("\"on\":false") != std::string::npos);
  // and it comes back
  CHECK(hx::linkConfigure(on("broker1.example.org"), err, sizeof(err)));
  for (int i = 0; i < 200 && !PsychicMqttClient::live; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  CHECK(PsychicMqttClient::live == 1);
  CHECK(before > 0);
  stop = true;
  loop.join();
  printf("link: %d sends, %d failures\n", (int)PsychicMqttClient::sent, fails);
  return fails != 0;
}
