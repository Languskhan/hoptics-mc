#pragma once
#include <Arduino.h>
#define PH_ROUTE_MASK 0x03
#define PH_TYPE_SHIFT 2
#define PH_TYPE_MASK 0x0F
#define ROUTE_TYPE_TRANSPORT_FLOOD 0x00
#define ROUTE_TYPE_FLOOD 0x01
#define PAYLOAD_TYPE_TXT_MSG 0x02
#define PAYLOAD_TYPE_ACK 0x03
#define PAYLOAD_TYPE_ADVERT 0x04
#define PAYLOAD_TYPE_GRP_TXT 0x05
#define PAYLOAD_TYPE_PATH 0x08
#define MAX_HASH_SIZE 8
namespace mesh {
class Packet {
public:
  uint8_t header = 0, n = 0;
  uint8_t body[255] = {0};
  bool isRouteFlood() const { return (header & PH_ROUTE_MASK) <= ROUTE_TYPE_FLOOD; }
  uint8_t getPayloadType() const { return (header >> PH_TYPE_SHIFT) & PH_TYPE_MASK; }
  uint8_t getPathHashCount() const { return 0; }
  void calculatePacketHash(uint8_t* h) const {
    uint64_t v = 1469598103934665603ULL ^ header;
    for (int i = 0; i < n; i++) v = (v ^ body[i]) * 1099511628211ULL;
    memcpy(h, &v, MAX_HASH_SIZE);
  }
  uint8_t writeTo(uint8_t* d) const { d[0] = header; memcpy(d + 1, body, n); return (uint8_t)(n + 1); }
  bool readFrom(const uint8_t* s, uint8_t len) {
    if (len < 2) return false;
    header = s[0];
    n = (uint8_t)(len - 1);
    memcpy(body, s + 1, n);
    return true;
  }
};
}
