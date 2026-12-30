// Hoptics Zero: radio links. Each link is one radio the Zero can talk to: the LoRa cap (through Hoptics Radio,
// the MeshCore companion on 127.0.0.1:5000) or a board on USB (a MeshCore companion over serial). The first link drives the
// screens; every link feeds the Live tab, tagged with its name, so two or three radios show up side by side.
// Every byte from a link is hostile: frames are length-checked before any read. MIT licence, see LICENSE.
#pragma once
#include "hx_model.h"
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace hz
{

// MeshCore companion protocol framing: app -> radio '<' len16 payload, radio -> app '>' len16 payload
class Framer
{
  public:
    // '>' from a radio, '<' from an app. strict: nothing but whole frames is taken; anything else is bad(), and stays so
    explicit Framer(char start = '>', bool strict_ = false) : startCh((uint8_t)start), strict(strict_) {}
    static constexpr size_t kMaxFrame = 255; // MeshCore's MAX_FRAME_SIZE is 172; anything bigger is junk
    // feeds received bytes; calls cb for each whole frame. Junk is skipped until the next '>'.
    void feed(const uint8_t *p, size_t n, const std::function<void(const uint8_t *, size_t)> &cb);
    static std::vector<uint8_t> wrap(const uint8_t *p, size_t n, char start = '<'); // start len16 payload
    void reset() { buf.clear(), broken = false; }
    bool bad() const { return broken; }

  private:
    uint8_t startCh;
    bool strict, broken = false;
    std::vector<uint8_t> buf;
};

// a bounds-checked reader over one frame: every get fails (and sticks failed) instead of reading past the end
struct Reader {
    const uint8_t *p;
    size_t n, i = 0;
    bool ok = true;
    Reader(const uint8_t *p_, size_t n_) : p(p_), n(n_) {}
    bool need(size_t k)
    {
        if (!ok || k > n - i) // i <= n always, so n - i can't wrap
            ok = false;
        return ok;
    }
    uint8_t u8() { return need(1) ? p[i++] : 0; }
    int8_t s8() { return (int8_t)u8(); }
    uint16_t u16()
    {
        if (!need(2))
            return 0;
        uint16_t v = (uint16_t)(p[i] | (p[i + 1] << 8));
        i += 2;
        return v;
    }
    uint32_t u32()
    {
        if (!need(4))
            return 0;
        uint32_t v = (uint32_t)p[i] | ((uint32_t)p[i + 1] << 8) | ((uint32_t)p[i + 2] << 16) | ((uint32_t)p[i + 3] << 24);
        i += 4;
        return v;
    }
    bool bytes(void *out, size_t k)
    {
        if (!need(k))
            return false;
        memcpy(out, p + i, k);
        i += k;
        return true;
    }
    bool skip(size_t k)
    {
        if (!need(k))
            return false;
        i += k;
        return true;
    }
    size_t left() const { return ok ? n - i : 0; }
};

// copies at most n-1 bytes of untrusted text, stopping at NUL, and drops control characters
void safeText(char *out, size_t outLen, const uint8_t *in, size_t inLen);
// the first maxBytes bytes of s or fewer, cut between whole UTF-8 characters (a cut through an emoji shows as a square)
std::string utf8Cut(const char *s, size_t maxBytes);

// decodes one raw packet as heard (header, path, advert fields) into the Live tab's form; false: too short / junk
bool decodePacket(const uint8_t *raw, size_t len, hx::Packet &out);

void sha256(const uint8_t *data, size_t len, uint8_t out[32]);

// one MeshCore companion link (TCP or serial)
class CompanionLink
{
  public:
    struct Events {
        std::function<void(const uint8_t *, size_t)> frame; // every frame from the radio
        std::function<void(bool)> state;                    // connected / lost
    };
    CompanionLink(std::string name, std::string target) : name_(std::move(name)), target_(std::move(target)) {}
    ~CompanionLink();
    const std::string &name() const { return name_; }
    const std::string &target() const { return target_; }
    bool up() const { return fd >= 0; }
    int fdForPoll() const { return fd; }
    void setEvents(Events e) { ev = std::move(e); }
    // call often: (re)connects, reads, writes. ms: monotonic milliseconds
    void poll(uint32_t ms);
    bool send(const uint8_t *p, size_t n); // queues one command frame; false when down or the queue is full

  private:
    bool open();
    void close();
    std::string name_, target_;
    int fd = -1, cfd = -1; // cfd: a TCP connection on its way
    bool serial = false;
    int openErr = 0; // errno of the "can't open" already logged, 0 = none since the link was last up
    uint32_t retryAt = 0, cUntil = 0;
    Framer framer;
    std::vector<uint8_t> out;
    Events ev;
};

} // namespace hz
