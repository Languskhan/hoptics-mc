// Hoptics Zero: a Meshtastic radio as a second protocol, over USB serial or its TCP API (port 4403). Speaks the
// Meshtastic client API (0x94 0xC3 len16 protobuf frames) with a small hand-written protobuf reader: only the fields
// Hoptics shows are read, every length is checked, unknown fields are skipped. MIT licence, see LICENSE.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace hz
{

// the radio's own numbers, from its TELEMETRY_APP packets (DeviceMetrics and LocalStats)
struct MtStats {
    bool device = false, local = false;
    int battery = -1;     // %, 101 = powered
    float voltage = 0, chUtil = -1, airTx = -1;
    uint32_t uptime = 0, pktTx = 0, pktRx = 0, pktRxBad = 0, online = 0, total = 0, rxDupe = 0, txRelay = 0;
    int noise = 0; // dBm, 0 unknown
};

// one Meshtastic packet as heard, in the plain form the model needs
struct MtPacket {
    uint32_t from = 0, to = 0, id = 0, channel = 0;
    int port = -1;          // decoded port number, -1 = still encrypted (another channel)
    std::string text;       // TEXT_MESSAGE_APP payload (cleaned)
    float snr = 0;
    int32_t rssi = 0;
    int hops = -1;          // hop_start - hop_limit, -1 unknown
    size_t payloadLen = 0;
    bool viaMqtt = false;
    bool hasPos = false;    // POSITION_APP
    int32_t lat = 0, lon = 0;
    std::string longName, shortName; // NODEINFO_APP
    int role = 0;
    uint32_t requestId = 0; // Data.request_id: ROUTING_APP answers name the packet they are about
    int routingError = -1;  // ROUTING_APP: Routing.error_reason, 0 = delivered
    MtStats tele;           // TELEMETRY_APP: device metrics / local stats, when it carries them
};

// one entry of the radio's node list (NodeInfo)
struct MtNodeInfo {
    uint32_t num = 0;
    std::string longName, shortName;
    int role = 0;           // Config.DeviceConfig.Role: 2 ROUTER, 3 ROUTER_CLIENT, 4 REPEATER, 6 SENSOR, 11 ROUTER_LATE
    bool hasPos = false;
    int32_t lat = 0, lon = 0; // degrees * 1e6
    uint32_t lastHeard = 0;   // unix
    int hopsAway = -1;
};

// protobuf field reader: one message, bounded
struct Pb {
    const uint8_t *p;
    size_t n, i = 0;
    bool ok = true;
    Pb(const uint8_t *p_, size_t n_) : p(p_), n(n_) {}
    bool varint(uint64_t &v);
    // next field: its number and wire type; for type 2 the bytes (sub, subLen), for 0 the varint, for 1/5 the fixed
    bool next(uint32_t &field, uint32_t &wt, uint64_t &v, const uint8_t *&sub, size_t &subLen);
};

// decoders (public for tests). false: not what was expected / malformed
bool mtDecodePacket(const uint8_t *p, size_t n, MtPacket &out);
bool mtDecodeNodeInfo(const uint8_t *p, size_t n, MtNodeInfo &out);
// Position message (latitude_i = 1, longitude_i = 2, sfixed32 degrees * 1e7) -> degrees * 1e6; false: none or junk
bool mtDecodePosition(const uint8_t *p, size_t n, int32_t &lat, int32_t &lon);
// builders
std::vector<uint8_t> mtWantConfig(uint32_t nonce);
std::vector<uint8_t> mtHeartbeat();
std::vector<uint8_t> mtText(const std::string &text, uint32_t to, uint32_t channel, uint32_t id, bool wantAck = false);

class MtLink
{
  public:
    struct Events {
        std::function<void(const MtPacket &)> packet;
        std::function<void(const MtNodeInfo &)> node;
        std::function<void(uint32_t)> myNode;                                         // our node number
        std::function<void(bool)> state;
    };
    MtLink(std::string name, std::string target) : name_(std::move(name)), target_(std::move(target)) {}
    ~MtLink();
    const std::string &name() const { return name_; }
    const std::string &target() const { return target_; }
    bool up() const { return fd >= 0; }
    int fdForPoll() const { return fd; }
    void setEvents(Events e) { ev = std::move(e); }
    void poll(uint32_t ms);
    uint32_t sendText(const std::string &text, uint32_t to, uint32_t channel); // the packet's id, 0 = not sent
    // NODEINFO_APP payloads (a User) arrive in packets too: names for nodes heard after the start
    // frames from the radio, fed in (public for tests)
    void feed(const uint8_t *p, size_t n);

  private:
    bool open();
    void hello(); // the first words to a radio just reached
    void close();
    void onFromRadio(const uint8_t *p, size_t n);
    bool sendToRadio(const std::vector<uint8_t> &pb);
    std::string name_, target_;
    int fd = -1, cfd = -1; // cfd: a TCP connection on its way
    bool serial = false;
    int openErr = 0; // errno of the "can't open" already logged, 0 = none since the link was last up
    uint32_t cUntil = 0, retryAt = 0, beatAt = 0, nextId = 1;
    std::vector<uint8_t> in, out;
    Events ev;
};

} // namespace hz
