// Hoptics Radio: the MeshCore companion protocol over TCP, on 127.0.0.1 only (Hoptics Zero connects here; the phone
// app reaches the radio through Hoptics Zero's own relay, which filters what it may do). One client at a time: a new
// connection replaces the old one, as on MeshCore's Wi-Fi companion. Framing: app -> radio '<' len16 payload,
// radio -> app '>' len16 payload. Every byte from the socket is treated as hostile: a frame longer than
// MAX_FRAME_SIZE or with the wrong start byte is skipped, and a client that floods the link is dropped.
// MIT licence, see LICENSE.
#pragma once
#include <helpers/BaseSerialInterface.h>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace hr
{

class TcpInterface : public BaseSerialInterface
{
  public:
    ~TcpInterface() { stop(); }
    // listens on 127.0.0.1:port; false (and why, in err) if it can't
    bool begin(uint16_t port, std::string &err);
    void stop();
    int listenFd() const { return lfd; }
    int clientFd() const { return cfd; }
    bool wantsWrite() const { return cfd >= 0 && (!out.empty() || !queue.empty()); }
    bool readyToRead() const { return inFrames.size() < kMaxInFrames; }
    bool framesWaiting() const { return !inFrames.empty(); }

    void enable() override { enabled = true; }
    void disable() override { enabled = false; }
    bool isEnabled() const override { return enabled; }
    bool isConnected() const override { return cfd >= 0; }
    bool isWriteBusy() const override { return false; }
    size_t writeFrame(const uint8_t src[], size_t len) override;
    size_t checkRecvFrame(uint8_t dest[]) override;
    void loop() override { service(); }

    // the stream parser, on its own so the fuzzer and tests can drive it: feeds bytes, returns false if the client
    // must be dropped. Whole frames land in frames().
    bool feed(const uint8_t *p, size_t n);
    std::deque<std::vector<uint8_t>> &frames() { return inFrames; }

    static constexpr size_t kMaxQueued = 64;          // frames waiting to go out
    static constexpr size_t kMaxInFrames = 16;        // whole frames waiting for MeshCore: no more is read past this
    static constexpr size_t kMaxOutBytes = 64 * 1024; // a client that stops reading is dropped past this

  private:
    void service();   // accept, read, write: never blocks
    void dropClient();
    int lfd = -1, cfd = -1;
    bool enabled = false;
    std::vector<uint8_t> in;  // bytes of a frame still arriving
    std::deque<std::vector<uint8_t>> inFrames;
    std::deque<std::vector<uint8_t>> queue; // frames MeshCore wrote, framed, waiting
    std::vector<uint8_t> out;               // bytes being sent now
    size_t skip = 0;                        // bytes of a refused frame still to throw away
};

} // namespace hr
