// Hoptics Radio: the pretend radio for PC tests (see hr_sim.h). MIT licence, see LICENSE.
#include "hr_sim.h"
#include "shim/Arduino.h"
#include <arpa/inet.h>
#include <cerrno>
#include <cmath>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace hr
{

static const uint8_t kMagic[4] = {'H', 'R', 'S', '1'};
static constexpr int kMaxPkt = 255;

std::vector<uint8_t> SimRadio::encode(uint32_t fk, uint32_t bh, uint8_t s, const uint8_t *p, int len)
{
    std::vector<uint8_t> d;
    if (!p || len <= 0 || len > kMaxPkt)
        return d;
    d.insert(d.end(), kMagic, kMagic + 4);
    for (int i = 0; i < 4; i++)
        d.push_back((uint8_t)(fk >> (8 * i)));
    for (int i = 0; i < 4; i++)
        d.push_back((uint8_t)(bh >> (8 * i)));
    d.push_back(s);
    d.push_back((uint8_t)len);
    d.insert(d.end(), p, p + len);
    return d;
}

bool SimRadio::decode(const uint8_t *d, size_t n, uint32_t &fk, uint32_t &bh, uint8_t &s, const uint8_t *&p, int &len)
{
    if (!d || n < 14 || memcmp(d, kMagic, 4) != 0)
        return false;
    fk = bh = 0;
    for (int i = 0; i < 4; i++) {
        fk |= (uint32_t)d[4 + i] << (8 * i);
        bh |= (uint32_t)d[8 + i] << (8 * i);
    }
    s = d[12];
    len = d[13];
    if (len == 0 || (size_t)len != n - 14)
        return false;
    p = d + 14;
    return true;
}

bool SimRadio::open(uint16_t port, const std::vector<uint16_t> &peers, std::string &err)
{
    sock = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (sock < 0) {
        err = strerror(errno);
        return false;
    }
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(sock, (struct sockaddr *)&a, sizeof a) != 0) {
        err = "udp 127.0.0.1:" + std::to_string(port) + ": " + strerror(errno);
        ::close(sock);
        sock = -1;
        return false;
    }
    peerPorts = peers;
    return true;
}

void SimRadio::setParams(float f, float b, uint8_t s, uint8_t c)
{
    freq = f;
    bw = b;
    sf = s;
    cr = c;
}

uint32_t SimRadio::getRngSeed()
{
    uint32_t v;
    hr_random_bytes((uint8_t *)&v, sizeof v);
    return v;
}

uint32_t SimRadio::getEstAirtimeFor(int len)
{
    // Semtech's LoRa time-on-air formula, explicit header, CRC on, preamble 16 symbols
    if (sf < 5 || sf > 12 || bw <= 0)
        return 1000;
    double tsym = std::pow(2.0, sf) / (bw * 1000.0);
    int de = (tsym > 0.016) ? 1 : 0;
    double num = 8.0 * len - 4.0 * sf + 28 + 16;
    double payloadSym = 8 + std::fmax(std::ceil(num / (4.0 * (sf - 2 * de))) * (cr <= 4 ? cr + 4 : cr), 0);
    double ms = ((16 + 4.25) + payloadSym) * tsym * 1000.0;
    return (uint32_t)std::ceil(ms);
}

float SimRadio::packetScore(float snr, int len)
{
    (void)len;
    float s = (snr + 20.0f) / 30.0f; // as good as MeshCore's own rough score for a simulation
    return s < 0 ? 0 : (s > 1 ? 1 : s);
}

bool SimRadio::startSendRaw(const uint8_t *bytes, int len)
{
    if (sock < 0 || sending || !bytes || len <= 0 || len > kMaxPkt)
        return false;
    auto d = encode((uint32_t)std::lround(freq * 1000.0f), (uint32_t)std::lround(bw * 1000.0f), sf, bytes, len);
    for (uint16_t pp : peerPorts) {
        struct sockaddr_in a;
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons(pp);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        sendto(sock, d.data(), d.size(), 0, (struct sockaddr *)&a, sizeof a);
    }
    if (getenv("HR_SIM_DEBUG"))
        fprintf(stderr, "[sim] tx %d bytes to %zu peers\n", len, peerPorts.size());
    sending = true;
    sendDoneAt = millis() + getEstAirtimeFor(len);
    nSent++;
    return true;
}

bool SimRadio::isSendComplete() { return sending && (long)(millis() - sendDoneAt) >= 0; }

int SimRadio::recvRaw(uint8_t *bytes, int sz)
{
    if (sock < 0 || sending || !bytes || sz <= 0)
        return 0;
    uint8_t d[512];
    for (int guard = 0; guard < 8; guard++) {
        struct sockaddr_in from;
        socklen_t fl = sizeof from;
        ssize_t n = recvfrom(sock, d, sizeof d, 0, (struct sockaddr *)&from, &fl);
        if (n <= 0)
            return 0;
        if (from.sin_family != AF_INET || (ntohl(from.sin_addr.s_addr) >> 24) != 127)
            continue;
        uint32_t fk, bh;
        uint8_t s;
        const uint8_t *p;
        int len;
        if (getenv("HR_SIM_DEBUG"))
            fprintf(stderr, "[sim] rx datagram %zd bytes\n", n);
        if (!decode(d, (size_t)n, fk, bh, s, p, len)) {
            nErr++;
            continue;
        }
        if (fk != (uint32_t)std::lround(freq * 1000.0f) || bh != (uint32_t)std::lround(bw * 1000.0f) || s != sf)
            continue; // another channel: not heard, as on air
        if (len > sz) {
            nErr++;
            continue;
        }
        memcpy(bytes, p, (size_t)len);
        lastRssi = -60.0f - (float)random(0, 40);
        lastSnr = 12.0f - (float)random(0, 10);
        nRecv++;
        return len;
    }
    return 0;
}

} // namespace hr
