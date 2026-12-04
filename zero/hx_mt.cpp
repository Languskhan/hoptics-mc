// Hoptics Zero: Meshtastic client API. Field numbers from meshtastic/protobufs (mesh.proto, portnums.proto).
// MIT licence, see LICENSE.
#include "hx_mt.h"
#include "hx_link.h"
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>

namespace hz
{

// ---- protobuf ----
bool Pb::varint(uint64_t &v)
{
    v = 0;
    for (int s = 0; s < 64; s += 7) {
        if (i >= n)
            return ok = false;
        const uint8_t b = p[i++];
        v |= (uint64_t)(b & 0x7f) << s;
        if (!(b & 0x80))
            return true;
    }
    return ok = false; // more than 10 bytes: not a varint
}

bool Pb::next(uint32_t &field, uint32_t &wt, uint64_t &v, const uint8_t *&sub, size_t &subLen)
{
    if (!ok || i >= n)
        return false;
    uint64_t key;
    if (!varint(key))
        return false;
    field = (uint32_t)(key >> 3);
    wt = (uint32_t)(key & 7);
    sub = nullptr;
    subLen = 0;
    v = 0;
    switch (wt) {
    case 0:
        return varint(v);
    case 1:
        if (n - i < 8)
            return ok = false;
        for (int k = 7; k >= 0; k--)
            v = (v << 8) | p[i + k];
        i += 8;
        return true;
    case 5:
        if (n - i < 4)
            return ok = false;
        v = (uint32_t)p[i] | ((uint32_t)p[i + 1] << 8) | ((uint32_t)p[i + 2] << 16) | ((uint32_t)p[i + 3] << 24);
        i += 4;
        return true;
    case 2: {
        uint64_t len;
        if (!varint(len) || len > n - i)
            return ok = false;
        sub = p + i;
        subLen = (size_t)len;
        i += (size_t)len;
        return true;
    }
    default:
        return ok = false; // groups and the reserved types: not used by Meshtastic
    }
}

static void putVarint(std::vector<uint8_t> &o, uint64_t v)
{
    while (v >= 0x80) {
        o.push_back((uint8_t)(v | 0x80));
        v >>= 7;
    }
    o.push_back((uint8_t)v);
}
static void putTag(std::vector<uint8_t> &o, uint32_t field, uint32_t wt) { putVarint(o, ((uint64_t)field << 3) | wt); }
static void putBytes(std::vector<uint8_t> &o, uint32_t field, const uint8_t *p, size_t n)
{
    putTag(o, field, 2);
    putVarint(o, n);
    o.insert(o.end(), p, p + n);
}
static void putFixed32(std::vector<uint8_t> &o, uint32_t field, uint32_t v)
{
    putTag(o, field, 5);
    for (int k = 0; k < 4; k++)
        o.push_back((uint8_t)(v >> (8 * k)));
}

std::vector<uint8_t> mtWantConfig(uint32_t nonce)
{
    std::vector<uint8_t> o; // ToRadio.want_config_id = 3
    putTag(o, 3, 0);
    putVarint(o, nonce);
    return o;
}

std::vector<uint8_t> mtHeartbeat()
{
    std::vector<uint8_t> o; // ToRadio.heartbeat = 7 (an empty Heartbeat message)
    putBytes(o, 7, nullptr, 0);
    return o;
}

std::vector<uint8_t> mtText(const std::string &text, uint32_t to, uint32_t channel, uint32_t id)
{
    std::vector<uint8_t> data; // Data: portnum = 1 (TEXT_MESSAGE_APP), payload = 2
    putTag(data, 1, 0);
    putVarint(data, 1);
    putBytes(data, 2, (const uint8_t *)text.data(), text.size());
    std::vector<uint8_t> pkt; // MeshPacket: to = 2 (fixed32), channel = 3, decoded = 4, id = 6 (fixed32)
    putFixed32(pkt, 2, to);
    if (channel) {
        putTag(pkt, 3, 0);
        putVarint(pkt, channel);
    }
    putBytes(pkt, 4, data.data(), data.size());
    putFixed32(pkt, 6, id);
    std::vector<uint8_t> o; // ToRadio.packet = 1
    putBytes(o, 1, pkt.data(), pkt.size());
    return o;
}

static float asFloat(uint64_t v)
{
    const uint32_t u = (uint32_t)v;
    float f;
    memcpy(&f, &u, 4);
    return f;
}

bool mtDecodePacket(const uint8_t *p, size_t n, MtPacket &out)
{
    out = MtPacket();
    Pb r(p, n);
    uint32_t f, wt;
    uint64_t v;
    const uint8_t *sub;
    size_t sl;
    uint32_t hopLimit = 0, hopStart = 0;
    while (r.next(f, wt, v, sub, sl)) {
        if (f == 1 && wt == 5) out.from = (uint32_t)v;
        else if (f == 2 && wt == 5) out.to = (uint32_t)v;
        else if (f == 3 && wt == 0) out.channel = (uint32_t)v;
        else if (f == 5 && wt == 2) out.payloadLen = sl; // encrypted
        else if (f == 6 && wt == 5) out.id = (uint32_t)v;
        else if (f == 8 && wt == 5) out.snr = asFloat(v);
        else if (f == 9 && wt == 0) hopLimit = (uint32_t)v;
        else if (f == 12 && wt == 0) out.rssi = (int32_t)v; // int32: negative values come as 10-byte varints
        else if (f == 14 && wt == 0) out.viaMqtt = v != 0;
        else if (f == 15 && wt == 0) hopStart = (uint32_t)v;
        else if (f == 4 && wt == 2) { // decoded Data
            Pb d(sub, sl);
            uint32_t df, dwt;
            uint64_t dv;
            const uint8_t *ds;
            size_t dsl;
            const uint8_t *payload = nullptr;
            size_t plen = 0;
            while (d.next(df, dwt, dv, ds, dsl)) {
                if (df == 1 && dwt == 0) out.port = dv < 1024 ? (int)dv : 0;
                else if (df == 2 && dwt == 2) payload = ds, plen = dsl;
            }
            if (!d.ok)
                return false;
            out.payloadLen = plen;
            if (out.port == 1 && payload) { // TEXT_MESSAGE_APP
                char t[240];
                safeText(t, sizeof(t), payload, plen);
                out.text = t;
            } else if (out.port == 3 && payload) { // POSITION_APP: latitude_i = 1, longitude_i = 2 (sfixed32)
                Pb q(payload, plen);
                uint32_t qf, qwt;
                uint64_t qv;
                const uint8_t *qs;
                size_t qsl;
                int32_t la = 0, lo = 0;
                bool hla = false, hlo = false;
                while (q.next(qf, qwt, qv, qs, qsl)) {
                    if (qf == 1 && qwt == 5) la = (int32_t)(uint32_t)qv, hla = true;
                    else if (qf == 2 && qwt == 5) lo = (int32_t)(uint32_t)qv, hlo = true;
                }
                // Meshtastic keeps degrees * 1e7; Hoptics uses * 1e6
                if (hla && hlo && (la || lo) && la >= -900000000 && la <= 900000000 && lo >= -1800000000 && lo <= 1800000000) {
                    out.hasPos = true;
                    out.lat = la / 10;
                    out.lon = lo / 10;
                }
            }
        }
    }
    if (!r.ok)
        return false;
    if (hopStart && hopStart >= hopLimit && hopStart <= 7)
        out.hops = (int)(hopStart - hopLimit);
    return true;
}

bool mtDecodeNodeInfo(const uint8_t *p, size_t n, uint32_t &num, std::string &longName, std::string &shortName)
{
    Pb r(p, n);
    uint32_t f, wt;
    uint64_t v;
    const uint8_t *sub;
    size_t sl;
    num = 0;
    longName.clear();
    shortName.clear();
    while (r.next(f, wt, v, sub, sl)) {
        if (f == 1 && wt == 0) num = (uint32_t)v;
        else if (f == 2 && wt == 2) { // User: long_name = 2, short_name = 3
            Pb u(sub, sl);
            uint32_t uf, uwt;
            uint64_t uv;
            const uint8_t *us;
            size_t usl;
            while (u.next(uf, uwt, uv, us, usl)) {
                char t[48];
                if ((uf == 2 || uf == 3) && uwt == 2) {
                    safeText(t, sizeof(t), us, usl);
                    (uf == 2 ? longName : shortName) = t;
                }
            }
            if (!u.ok)
                return false;
        }
    }
    return r.ok && num != 0;
}

// ---- the link ----
MtLink::~MtLink() { close(); }

void MtLink::close()
{
    const bool was = fd >= 0;
    if (fd >= 0)
        ::close(fd);
    fd = -1;
    in.clear();
    out.clear();
    if (was && ev.state)
        ev.state(false);
}

bool MtLink::open()
{
    std::string t = target_;
    const size_t c = t.find(':');
    const std::string kind = c == std::string::npos ? "" : t.substr(0, c);
    t = c == std::string::npos ? t : t.substr(c + 1);
    if (kind == "mt-serial") {
        if (t.rfind("/dev/", 0) != 0 || t.find("..") != std::string::npos)
            return false;
        int f = ::open(t.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        if (f < 0)
            return false;
        termios tio{};
        if (tcgetattr(f, &tio) == 0) {
            cfmakeraw(&tio);
            cfsetispeed(&tio, B115200);
            cfsetospeed(&tio, B115200);
            tio.c_cflag |= CLOCAL | CREAD;
            tcsetattr(f, TCSANOW, &tio);
        }
        fd = f;
        serial = true;
    } else if (kind == "mt-tcp") {
        const size_t col = t.rfind(':');
        const std::string host = col == std::string::npos ? t : t.substr(0, col);
        const std::string port = col == std::string::npos ? "4403" : t.substr(col + 1);
        addrinfo hints{}, *res = nullptr;
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
        if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0 || !res)
            return false;
        int f = -1;
        for (addrinfo *a = res; a && f < 0; a = a->ai_next) {
            f = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
            if (f < 0)
                continue;
            timeval tv{2, 0};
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
        serial = false;
    } else {
        return false;
    }
    if (serial) { // wake a sleeping radio: a run of START2 bytes, as the Meshtastic clients do
        std::vector<uint8_t> wake(32, 0xC3);
        out.insert(out.end(), wake.begin(), wake.end());
    }
    sendToRadio(mtWantConfig((uint32_t)time(nullptr) | 1));
    return true;
}

bool MtLink::sendToRadio(const std::vector<uint8_t> &pb)
{
    if (fd < 0 || pb.size() > 512 || out.size() > 8192)
        return false;
    out.push_back(0x94);
    out.push_back(0xC3);
    out.push_back((uint8_t)(pb.size() >> 8));
    out.push_back((uint8_t)pb.size());
    out.insert(out.end(), pb.begin(), pb.end());
    return true;
}

bool MtLink::sendText(const std::string &text, uint32_t to, uint32_t channel)
{
    if (text.empty() || text.size() > 200)
        return false;
    return sendToRadio(mtText(text, to, channel, ((uint32_t)time(nullptr) << 8) ^ nextId++));
}

void MtLink::feed(const uint8_t *p, size_t n)
{
    if (in.size() + n > 4096) // a stream that never makes a frame
        in.clear();
    in.insert(in.end(), p, p + n);
    size_t i = 0;
    while (true) {
        while (i + 1 < in.size() && !(in[i] == 0x94 && in[i + 1] == 0xC3)) // the radio's debug text goes between frames
            i++;
        if (in.size() - i < 4)
            break;
        const size_t len = ((size_t)in[i + 2] << 8) | in[i + 3];
        if (len == 0 || len > 512) {
            i++;
            continue;
        }
        if (in.size() - i - 4 < len)
            break;
        onFromRadio(in.data() + i + 4, len);
        i += 4 + len;
    }
    in.erase(in.begin(), in.begin() + (long)i);
}

void MtLink::onFromRadio(const uint8_t *p, size_t n)
{
    Pb r(p, n);
    uint32_t f, wt;
    uint64_t v;
    const uint8_t *sub;
    size_t sl;
    while (r.next(f, wt, v, sub, sl)) {
        if (f == 2 && wt == 2) { // packet
            MtPacket pk;
            if (mtDecodePacket(sub, sl, pk) && ev.packet)
                ev.packet(pk);
        } else if (f == 3 && wt == 2) { // my_info: my_node_num = 1
            Pb m(sub, sl);
            uint32_t mf, mwt;
            uint64_t mv;
            const uint8_t *ms;
            size_t msl;
            while (m.next(mf, mwt, mv, ms, msl))
                if (mf == 1 && mwt == 0 && ev.myNode)
                    ev.myNode((uint32_t)mv);
        } else if (f == 4 && wt == 2) { // node_info
            uint32_t num;
            std::string ln, sn;
            if (mtDecodeNodeInfo(sub, sl, num, ln, sn) && ev.node)
                ev.node(num, ln, sn);
        }
    }
}

void MtLink::poll(uint32_t ms)
{
    if (fd < 0) {
        if ((int32_t)(ms - retryAt) < 0)
            return;
        retryAt = ms + 5000;
        if (!open())
            return;
        beatAt = ms + 60000;
        if (ev.state)
            ev.state(true);
    }
    if ((int32_t)(ms - beatAt) > 0) { // keeps the radio talking to us (it stops after a quiet spell)
        beatAt = ms + 60000;
        sendToRadio(mtHeartbeat());
    }
    uint8_t b[1024];
    for (int k = 0; k < 8 && fd >= 0; k++) {
        ssize_t n = ::read(fd, b, sizeof(b));
        if (n > 0) {
            feed(b, (size_t)n);
            continue;
        }
        if ((n == 0 && !serial) || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            close();
            return;
        }
        break;
    }
    while (fd >= 0 && !out.empty()) {
        ssize_t w = ::write(fd, out.data(), out.size());
        if (w > 0) {
            out.erase(out.begin(), out.begin() + w);
            continue;
        }
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            break;
        close();
        return;
    }
}

} // namespace hz
