// Hoptics Zero: who may use the radio through the phone-app relay. A connection has to open the way the MeshCore app
// does (a web page's request doesn't), and an address that is new has to be allowed on the Zero's own screen. No
// sockets in here, so test/appgate_test.cpp runs anywhere. Addresses are IPv4 in host order. MIT licence, see LICENSE.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace hz
{
class AppGate
{
  public:
    enum Act { WAIT, OPEN, DROP };
    static constexpr uint32_t kSpeakMs = 5000; // the app speaks first, and at once
    static constexpr uint32_t kAskMs = 60000;  // how long a question stays on the screen
    static constexpr size_t kAllowed = 16, kRefused = 64;

    static bool isPrivate(uint32_t ip)
    {
        return (ip >> 24) == 127 || (ip >> 24) == 10 || (ip >> 20) == 0xAC1 /*172.16/12*/ || (ip >> 16) == 0xC0A8 /*192.168*/ ||
               (ip >> 16) == 0xA9FE /*169.254*/;
    }
    static std::string text(uint32_t ip)
    {
        char b[16];
        snprintf(b, sizeof(b), "%u.%u.%u.%u", (unsigned)(ip >> 24), (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 8 & 255), (unsigned)(ip & 255));
        return b;
    }

    // a connection that isn't in yet. first: the first byte it sent (-1: none so far), waited: ms since it connected
    Act look(uint32_t ip, int first, uint32_t waited, uint32_t now)
    {
        tick(now);
        if (waited >= kAskMs || (first < 0 && waited >= kSpeakMs) || (first >= 0 && first != '<'))
            return DROP;
        if (first < 0)
            return WAIT;
        if (has(allowed, ip) || ((ip >> 24) == 127 && trustLocal))
            return OPEN;
        if (has(refused, ip))
            return DROP;
        if (!ask)
            ask = ip, askAt = now;
        return WAIT;
    }
    void tick(uint32_t now)
    {
        if (ask && now - askAt >= kAskMs)
            ask = 0; // nobody answered: that isn't a yes
    }
    uint32_t asking() const { return ask; } // 0: nobody
    // the answer to the question about ip. false: that question is gone, nothing changed
    bool answer(uint32_t ip, bool yes)
    {
        if (!ip || ip != ask)
            return false;
        ask = 0;
        std::vector<uint32_t> &v = yes ? allowed : refused;
        if (v.size() >= (yes ? kAllowed : kRefused))
            v.erase(v.begin());
        v.push_back(ip);
        return true;
    }

    // the allowed addresses, one a line. A refusal only lasts until Hoptics restarts
    std::string save() const
    {
        std::string s;
        for (uint32_t ip : allowed)
            s += text(ip) + "\n";
        return s;
    }
    void load(const std::string &s)
    {
        allowed.clear();
        for (size_t at = 0; at < s.size() && allowed.size() < kAllowed;) {
            const size_t end = std::min(s.find('\n', at), s.size());
            const std::string l = s.substr(at, end - at);
            at = end + 1;
            uint32_t ip = 0, part = 0;
            int parts = 0, digits = 0;
            bool ok = true;
            for (size_t i = 0; i <= l.size() && ok; i++) {
                if (i == l.size() || l[i] == '.') {
                    ok = digits > 0 && ++parts <= 4;
                    ip = ip << 8 | part, part = 0, digits = 0;
                } else {
                    ok = l[i] >= '0' && l[i] <= '9' && ++digits <= 3 && (part = part * 10 + (uint32_t)(l[i] - '0')) <= 255;
                }
            }
            if (ok && parts == 4 && isPrivate(ip) && !has(allowed, ip))
                allowed.push_back(ip);
        }
    }
    bool trustLocal = true; // programs on the Zero itself aren't asked about (tests turn this off)

  private:
    static bool has(const std::vector<uint32_t> &v, uint32_t ip) { return std::find(v.begin(), v.end(), ip) != v.end(); }
    std::vector<uint32_t> allowed, refused;
    uint32_t ask = 0, askAt = 0;
};
} // namespace hz
