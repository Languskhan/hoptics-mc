// Hoptics Zero: radio link plumbing (framing, packet decoding, TCP / serial transport). MIT licence, see LICENSE.
#include "hx_link.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>

namespace hz
{

// ---- framing ----
void Framer::feed(const uint8_t *p, size_t n, const std::function<void(const uint8_t *, size_t)> &cb)
{
    if (buf.size() + n > 8 * kMaxFrame) // a peer that never sends a whole frame can't grow us without end
        buf.clear();
    buf.insert(buf.end(), p, p + n);
    size_t i = 0;
    while (true) {
        while (i < buf.size() && buf[i] != startCh) // skip junk until a frame start
            i++;
        if (buf.size() - i < 3)
            break;
        const size_t len = (size_t)buf[i + 1] | ((size_t)buf[i + 2] << 8);
        if (len == 0 || len > kMaxFrame) { // not a real frame start: look for the next one
            i++;
            continue;
        }
        if (buf.size() - i - 3 < len)
            break; // wait for the rest
        cb(buf.data() + i + 3, len);
        i += 3 + len;
    }
    buf.erase(buf.begin(), buf.begin() + (long)i);
}

std::vector<uint8_t> Framer::wrap(const uint8_t *p, size_t n, char start)
{
    std::vector<uint8_t> f;
    if (n == 0 || n > kMaxFrame)
        return f;
    f.reserve(3 + n);
    f.push_back((uint8_t)start);
    f.push_back((uint8_t)(n & 0xff));
    f.push_back((uint8_t)(n >> 8));
    f.insert(f.end(), p, p + n);
    return f;
}

std::string utf8Cut(const char *s, size_t maxBytes)
{
    size_t n = strnlen(s, maxBytes + 1);
    if (n <= maxBytes)
        return std::string(s, n);
    n = maxBytes;
    while (n > 0 && ((uint8_t)s[n] & 0xC0) == 0x80) // s[n] continues the character before it: cut before that one
        n--;
    return std::string(s, n);
}

void safeText(char *out, size_t outLen, const uint8_t *in, size_t inLen)
{
    if (!outLen)
        return;
    size_t o = 0;
    for (size_t i = 0; i < inLen && o + 1 < outLen; i++) {
        const uint8_t c = in[i];
        if (c == 0)
            break;
        if (c < 0x20 || c == 0x7f) // no control characters on the screen (UTF-8 bytes are >= 0x80 and pass)
            continue;
        out[o++] = (char)c;
    }
    // never end on half a UTF-8 character: back off to its start
    if (o && (uint8_t)out[o - 1] >= 0x80) {
        size_t s = o;
        while (s && ((uint8_t)out[s - 1] & 0xC0) == 0x80)
            s--;
        if (s) { // s-1 is the lead byte
            const uint8_t lead = (uint8_t)out[s - 1];
            const size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
            if (o - (s - 1) < need)
                o = s - 1;
        } else {
            o = 0;
        }
    }
    out[o] = 0;
}

// ---- packets ----
static hx::PktType pktType(uint8_t t)
{
    switch (t) {
    case 0x00: return hx::PktType::Req;
    case 0x01: return hx::PktType::Resp;
    case 0x02: return hx::PktType::Text;
    case 0x03: return hx::PktType::Ack;
    case 0x04: return hx::PktType::Advert;
    case 0x05: return hx::PktType::GroupText;
    case 0x06: return hx::PktType::GroupData;
    case 0x07: return hx::PktType::AnonReq;
    case 0x08: return hx::PktType::Path;
    case 0x09: return hx::PktType::Trace;
    case 0x0A: return hx::PktType::Multipart;
    case 0x0B: return hx::PktType::Control;
    case 0x0F: return hx::PktType::Raw;
    default: return hx::PktType::Other;
    }
}

bool decodePacket(const uint8_t *raw, size_t len, hx::Packet &out)
{
    Reader r(raw, len);
    const uint8_t hdr = r.u8();
    const uint8_t route = hdr & 3, type = (hdr >> 2) & 0x0F;
    if (route == 0 || route == 3)
        r.skip(4); // transport codes
    const uint8_t pl = r.u8();
    if (!r.ok)
        return false;
    const uint8_t hs = (uint8_t)((pl >> 6) + 1), hc = pl & 63;
    if (hs == 4 || (size_t)hc * hs > 64)
        return false;
    const size_t pathBytes = (size_t)hc * hs;
    const size_t pathAt = r.i;
    if (!r.skip(pathBytes) || r.left() == 0)
        return false;
    const uint8_t *payload = raw + r.i;
    const size_t plen = r.left();

    out = hx::Packet();
    out.type = pktType(type);
    out.direct = route == 2 || route == 3;
    out.pathLen = hc;
    out.hashSize = hs;
    out.len = (uint16_t)(len > 0xffff ? 0xffff : len);
    memcpy(out.path, raw + pathAt, pathBytes < sizeof(out.path) ? pathBytes : sizeof(out.path));

    // MeshCore's packet hash: SHA-256 of the type, (TRACE: the path length), the payload; first 8 bytes
    {
        std::vector<uint8_t> h;
        h.reserve(2 + plen);
        h.push_back(type);
        if (type == 0x09)
            h.push_back(pl);
        h.insert(h.end(), payload, payload + plen);
        uint8_t d[32];
        sha256(h.data(), h.size(), d);
        memcpy(out.hash, d, 8);
        out.hasHash = true;
    }

    if (type == 0x04) { // advert: key, time, signature, then app data (flags, [lat lon], [feat1], [feat2], [name])
        Reader a(payload, plen);
        uint8_t key[32];
        if (a.bytes(key, 32)) {
            memcpy(out.fromKey, key, 6);
            out.hasFromKey = true;
        }
        a.skip(4 + 64);
        const uint8_t flags = a.u8();
        if (a.ok) {
            if (flags & 0x10) {
                const int32_t la = (int32_t)a.u32(), lo = (int32_t)a.u32();
                if (a.ok && la >= -90000000 && la <= 90000000 && lo >= -180000000 && lo <= 180000000 && (la || lo)) {
                    out.hasPos = true;
                    out.lat = la;
                    out.lon = lo;
                }
            }
            if (flags & 0x20)
                a.skip(2);
            if (flags & 0x40)
                a.skip(2);
            if ((flags & 0x80) && a.ok)
                safeText(out.from, sizeof(out.from), payload + a.i, a.left());
        }
    }
    return true;
}

// ---- SHA-256 (FIPS 180-4), small and plain ----
namespace
{
const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
    0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
    0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
inline uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
void block(uint32_t h[8], const uint8_t *b)
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)b[4 * i] << 24 | (uint32_t)b[4 * i + 1] << 16 | (uint32_t)b[4 * i + 2] << 8 | b[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = hh + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & bb) ^ (a & c) ^ (bb & c));
        hh = g, g = f, f = e, e = d + t1, d = c, c = bb, bb = a, a = t1 + t2;
    }
    h[0] += a, h[1] += bb, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += hh;
}
} // namespace

void sha256(const uint8_t *data, size_t len, uint8_t out[32])
{
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    size_t i = 0;
    for (; len - i >= 64; i += 64)
        block(h, data + i);
    uint8_t tail[128] = {};
    const size_t r = len - i;
    memcpy(tail, data + i, r);
    tail[r] = 0x80;
    const size_t tl = r < 56 ? 64 : 128;
    const uint64_t bits = (uint64_t)len * 8;
    for (int k = 0; k < 8; k++)
        tail[tl - 1 - k] = (uint8_t)(bits >> (8 * k));
    block(h, tail);
    if (tl == 128)
        block(h, tail + 64);
    for (int k = 0; k < 8; k++)
        for (int j = 0; j < 4; j++)
            out[4 * k + j] = (uint8_t)(h[k] >> (24 - 8 * j));
}

// ---- transport ----
CompanionLink::~CompanionLink() { close(); }

void CompanionLink::close()
{
    const bool was = fd >= 0;
    if (was)
        fprintf(stderr, "[zero] %s: link closed (%s)\n", name_.c_str(), strerror(errno));
    if (fd >= 0)
        ::close(fd);
    fd = -1;
    framer.reset();
    out.clear();
    if (was && ev.state)
        ev.state(false);
}

bool CompanionLink::open()
{
    std::string t = target_;
    if (t.rfind("serial:", 0) == 0) {
        serial = true;
        const std::string dev = t.substr(7);
        if (dev.rfind("/dev/", 0) != 0 || dev.find("..") != std::string::npos)
            return false; // only real device nodes
        int f = ::open(dev.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        if (f < 0) {
            if (errno != openErr) { // said once, and again if the reason changes: not on every retry
                openErr = errno;
                fprintf(stderr, "[zero] %s: can't open %s: %s (will keep trying)\n", name_.c_str(), dev.c_str(),
                        strerror(openErr));
            }
            return false;
        }
        termios tio{};
        if (tcgetattr(f, &tio) != 0) {
            ::close(f);
            return false;
        }
        cfmakeraw(&tio);
        cfsetispeed(&tio, B115200);
        cfsetospeed(&tio, B115200);
        tio.c_cflag |= CLOCAL | CREAD;
        tcsetattr(f, TCSANOW, &tio);
        fd = f;
        return true;
    }
    if (t.rfind("tcp:", 0) == 0)
        t = t.substr(4);
    serial = false;
    const size_t colon = t.rfind(':');
    const std::string host = colon == std::string::npos ? t : t.substr(0, colon);
    const std::string port = colon == std::string::npos ? "5000" : t.substr(colon + 1);
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV; // an IP address and port number only: no DNS (static build)
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0 || !res)
        return false;
    int f = -1;
    for (addrinfo *a = res; a && f < 0; a = a->ai_next) {
        f = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
        if (f < 0)
            continue;
        timeval tv{2, 0}; // a blocking connect, but never for long
        setsockopt(f, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (connect(f, a->ai_addr, a->ai_addrlen) != 0) {
            ::close(f);
            f = -1;
        }
    }
    freeaddrinfo(res);
    if (f < 0)
        return false;
    int one = 1;
    setsockopt(f, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    fcntl(f, F_SETFL, fcntl(f, F_GETFL, 0) | O_NONBLOCK);
    fd = f;
    return true;
}

void CompanionLink::poll(uint32_t ms)
{
    if (fd < 0) {
        if ((int32_t)(ms - retryAt) < 0)
            return;
        retryAt = ms + 3000;
        if (!open())
            return;
        openErr = 0;
        fprintf(stderr, "[zero] %s: connected to %s\n", name_.c_str(), target_.c_str());
        if (ev.state)
            ev.state(true);
    }
    uint8_t tmp[1024];
    for (int rounds = 0; rounds < 8 && fd >= 0; rounds++) {
        ssize_t n = ::read(fd, tmp, sizeof(tmp));
        if (n > 0) {
            framer.feed(tmp, (size_t)n, [&](const uint8_t *p, size_t len) {
                if (ev.frame)
                    ev.frame(p, len);
            });
            continue;
        }
        if (n == 0 && !serial) { // the companion closed the connection
            close();
            return;
        }
        if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            close();
            return;
        }
        break;
    }
    while (fd >= 0 && !out.empty()) {
        ssize_t n = ::write(fd, out.data(), out.size());
        if (n > 0) {
            out.erase(out.begin(), out.begin() + n);
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            break;
        close();
        return;
    }
}

bool CompanionLink::send(const uint8_t *p, size_t n)
{
    if (fd < 0 || out.size() > 4096)
        return false;
    std::vector<uint8_t> f = Framer::wrap(p, n);
    if (f.empty())
        return false;
    out.insert(out.end(), f.begin(), f.end());
    return true;
}

} // namespace hz
