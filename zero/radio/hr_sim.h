// Hoptics Radio, simulation build only (HR_SIM): a pretend LoRa radio for testing on a PC. Each radio program
// listens on a UDP port on 127.0.0.1 and "transmits" by sending to its peers' ports, after waiting as long as the
// real packet would take on air at the current settings. Two or three programs make a little mesh on one PC.
// Packets only reach peers on the same frequency, bandwidth and spreading factor, as on air.
// MIT licence, see LICENSE.
#pragma once
#include <Dispatcher.h>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace hr
{

class SimRadio : public mesh::Radio
{
  public:
    // port: ours; peers: theirs. false (and why, in err) if the port can't be opened.
    bool open(uint16_t port, const std::vector<uint16_t> &peers, std::string &err);
    int fd() const { return sock; }

    int recvRaw(uint8_t *bytes, int sz) override;
    uint32_t getEstAirtimeFor(int len) override;
    float packetScore(float snr, int len) override;
    bool startSendRaw(const uint8_t *bytes, int len) override;
    bool isSendComplete() override;
    void onSendFinished() override { sending = false; }
    bool isInRecvMode() const override { return !sending; }
    float getLastRSSI() const override { return lastRssi; }
    float getLastSNR() const override { return lastSnr; }
    int getNoiseFloor() const override { return -115; }

    // what MeshCore's companion asks of the real radio's wrapper
    void setParams(float freq, float bw, uint8_t sf, uint8_t cr);
    void setTxPower(int8_t dbm) { txPower = dbm; }
    uint32_t getRngSeed();
    bool setRxBoostedGainMode(bool en) { boosted = en; return true; }
    bool getRxBoostedGainMode() const { return boosted; }
    uint32_t getPacketsRecv() const { return nRecv; }
    uint32_t getPacketsRecvErrors() const { return nErr; }
    uint32_t getPacketsSent() const { return nSent; }
    void powerOff() {}

    // the datagram format, on its own for the tests and fuzzer: "HRS1", freq kHz u32, bw Hz u32, sf u8, len u8, bytes
    static std::vector<uint8_t> encode(uint32_t freqKhz, uint32_t bwHz, uint8_t sf, const uint8_t *p, int len);
    static bool decode(const uint8_t *d, size_t n, uint32_t &freqKhz, uint32_t &bwHz, uint8_t &sf, const uint8_t *&p, int &len);

  private:
    int sock = -1;
    std::vector<uint16_t> peerPorts;
    float freq = 869.618f, bw = 62.5f;
    uint8_t sf = 8, cr = 5;
    int8_t txPower = 22;
    bool boosted = false, sending = false;
    unsigned long sendDoneAt = 0;
    float lastRssi = 0, lastSnr = 0;
    uint32_t nRecv = 0, nErr = 0, nSent = 0;
};

} // namespace hr
