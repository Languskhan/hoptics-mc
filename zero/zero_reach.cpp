// Hoptics Zero: Reach (zero_reach.h). MIT licence, see LICENSE.
#include "zero_reach.h"
#include "hx_link.h"
#include "zero_child.h"
#include "zero_model.h"
#include "zero_paths.h"
#include "zero_text.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/wait.h>

extern "C" int ed25519_verify(const unsigned char *sig, const unsigned char *msg, size_t len, const unsigned char *key); // MeshCore's own

namespace hz
{
const ReachServer kReachServers[] = { // public servers run by local mesh groups; none is ever set for anyone
    {"Australia", "EastMesh", "core.eastmesh.au"},
    {"Belgium", "ON8AR", "analyzer.on8ar.eu"},
    {"Czechia", "MeshCore CZ", "analyzer.meshcore.cz"},
    {"Germany (Rhineland)", "Mesh Rheinland", "corescope.meshrheinland.de"},
    {"United Kingdom", "NE Mesh", "corescope.nemesh.uk"},
    {"USA: Chicago", "Chicagoland Mesh", "corescope.chicagolandmesh.org"},
    {"USA: Northern California", "SacMesh", "scope.sacmesh.org"},
};
const int kReachServerCount = (int)(sizeof(kReachServers) / sizeof(kReachServers[0]));

namespace
{
constexpr size_t kKeep = 60, kEchoes = 24, kOutMax = 512 * 1024, kReports = 300, kPlaces = 200, kPlaceList = 4, kLinks = 80;
constexpr uint32_t kEchoMs = 60000;      // a copy heard later than this isn't our packet's echo any more
constexpr uint32_t kJobMs = 75000;       // a helper that takes longer is stopped
constexpr uint32_t kTestMs = 120000, kAfterMs = 45000, kTraceGapMs = 10000;

// ---- AES-128, encryption only, tables worked out at start (FIPS 197) ----
struct Sbox {
    uint8_t s[256];
    Sbox()
    {
        uint8_t p = 1, q = 1;
        do { // p runs through the field by 3, q by its inverse
            p = (uint8_t)(p ^ (p << 1) ^ (p & 0x80 ? 0x1B : 0));
            q = (uint8_t)(q ^ (q << 1));
            q = (uint8_t)(q ^ (q << 2));
            q = (uint8_t)(q ^ (q << 4));
            if (q & 0x80)
                q ^= 0x09;
            auto rl = [&](int n) { return (uint8_t)((q << n) | (q >> (8 - n))); };
            s[p] = (uint8_t)(q ^ rl(1) ^ rl(2) ^ rl(3) ^ rl(4) ^ 0x63);
        } while (p != 1);
        s[0] = 0x63;
    }
};
inline uint8_t x2(uint8_t a) { return (uint8_t)((a << 1) ^ (a & 0x80 ? 0x1B : 0)); }

bool hopCode(const std::string &s)
{
    if (s.size() != 2 && s.size() != 4 && s.size() != 6)
        return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return hexv(c) >= 0; });
}
std::string upper(std::string s)
{
    for (char &c : s)
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 32);
    return s;
}
std::string hexUp(const uint8_t *p, size_t n)
{
    static const char H[] = "0123456789ABCDEF";
    std::string o;
    for (size_t i = 0; i < n; i++)
        o += H[p[i] >> 4], o += H[p[i] & 15];
    return o;
}
std::vector<std::string> split(const std::string &s, char c, size_t max)
{
    std::vector<std::string> v;
    size_t a = 0;
    while (v.size() + 1 < max) {
        const size_t b = s.find(c, a);
        if (b == std::string::npos)
            break;
        v.push_back(s.substr(a, b - a));
        a = b + 1;
    }
    v.push_back(s.substr(a));
    return v;
}
// a whole number or decimal within lo..hi, nothing else around it
bool number(const std::string &s, double lo, double hi, double &out)
{
    if (s.empty() || s.size() > 24 || s.find_first_not_of("0123456789.-") != std::string::npos)
        return false;
    char *e = nullptr;
    const double v = strtod(s.c_str(), &e);
    if (!e || *e || !std::isfinite(v) || v < lo || v > hi)
        return false;
    out = v;
    return true;
}
Spot spotOf(const std::string &la, const std::string &lo)
{
    double a, b;
    return number(la, -90, 90, a) && number(lo, -180, 180, b) ? Spot::of(a, b) : Spot();
}
} // namespace

std::string idHex(const PacketId &h)
{
    std::string s = hexUp(h.data(), h.size());
    for (char &c : s)
        if (c >= 'A')
            c = (char)(c + 32);
    return s;
}

void aes128(const uint8_t key[16], const uint8_t in[16], uint8_t out[16])
{
    static const Sbox B;
    uint8_t k[16], s[16], t[16], rc = 1;
    memcpy(k, key, 16);
    for (int i = 0; i < 16; i++)
        s[i] = in[i] ^ k[i];
    for (int r = 1; r <= 10; r++) {
        for (int c = 0; c < 4; c++) // the bytes swapped for others, the rows moved round
            for (int w = 0; w < 4; w++)
                t[4 * c + w] = B.s[s[4 * ((c + w) & 3) + w]];
        for (int c = 0; c < 4 && r < 10; c++) { // the columns mixed
            uint8_t *a = t + 4 * c;
            const uint8_t all = a[0] ^ a[1] ^ a[2] ^ a[3], a0 = a[0];
            for (int w = 0; w < 4; w++)
                a[w] ^= all ^ x2((uint8_t)(a[w] ^ (w < 3 ? a[w + 1] : a0)));
        }
        const uint8_t g[4] = {(uint8_t)(B.s[k[13]] ^ rc), B.s[k[14]], B.s[k[15]], B.s[k[12]]};
        for (int i = 0; i < 16; i++)
            k[i] ^= i < 4 ? g[i] : k[i - 4];
        rc = x2(rc);
        for (int i = 0; i < 16; i++)
            s[i] = t[i] ^ k[i];
    }
    memcpy(out, s, 16);
}

bool channelTextId(const uint8_t secret[16], uint32_t ts, const char *sender, const char *text, size_t len, PacketId &out)
{
    constexpr size_t kMax = 160; // MeshCore's MAX_TEXT_LEN
    std::vector<uint8_t> d = {(uint8_t)ts, (uint8_t)(ts >> 8), (uint8_t)(ts >> 16), (uint8_t)(ts >> 24), 0};
    const size_t nl = strnlen(sender, 32);
    if (!nl || nl > 31)
        return false;
    d.insert(d.end(), sender, sender + nl);
    d.push_back(':'), d.push_back(' ');
    d.insert(d.end(), text, text + std::min(len, kMax - (nl + 2)));
    d.resize((d.size() + 15) / 16 * 16, 0);
    std::vector<uint8_t> enc(d.size());
    for (size_t i = 0; i < d.size(); i += 16)
        aes128(secret, &d[i], &enc[i]);
    // HMAC-SHA256 with the 32-byte secret MeshCore keeps (a 16-byte key's upper half is zero)
    std::vector<uint8_t> in(64, 0x36), ou(64, 0x5C);
    for (int i = 0; i < 16; i++)
        in[(size_t)i] ^= secret[i], ou[(size_t)i] ^= secret[i];
    in.insert(in.end(), enc.begin(), enc.end());
    uint8_t h[32];
    sha256(in.data(), in.size(), h);
    ou.insert(ou.end(), h, h + 32);
    uint8_t mac[32], ch[32];
    sha256(ou.data(), ou.size(), mac);
    sha256(secret, 16, ch); // the channel's own one-byte hash
    std::vector<uint8_t> pay = {0x05, ch[0], mac[0], mac[1]}; // the type goes into the packet hash first
    pay.insert(pay.end(), enc.begin(), enc.end());
    sha256(pay.data(), pay.size(), h);
    memcpy(out.data(), h, 8);
    return true;
}

// ---- places ----
Spot Spot::of(double la, double lo)
{
    Spot s;
    s.ok = std::isfinite(la) && std::isfinite(lo) && fabs(la) <= 85 && fabs(lo) <= 180 && !(fabs(la) < 0.01 && fabs(lo) < 0.01);
    if (s.ok)
        s.lat = la, s.lon = lo;
    return s;
}
double kmApart(const Spot &a, const Spot &b)
{
    if (!a.ok || !b.ok)
        return -1;
    const double R = M_PI / 180, s1 = sin((b.lat - a.lat) * R / 2), s2 = sin((b.lon - a.lon) * R / 2);
    return 12742 * asin(std::min(1.0, sqrt(s1 * s1 + cos(a.lat * R) * cos(b.lat * R) * s2 * s2)));
}
int bearingTo(const Spot &a, const Spot &b)
{
    const double R = M_PI / 180, y = sin((b.lon - a.lon) * R) * cos(b.lat * R);
    return ((int)lround(atan2(y, cos(a.lat * R) * sin(b.lat * R) - sin(a.lat * R) * cos(b.lat * R) * cos((b.lon - a.lon) * R)) / R) + 360) % 360;
}

// ---- following a packet ----
int Trip::hop(const std::string &c) const
{
    for (size_t i = 0; i < hops.size(); i++)
        if (hops[i].code == c)
            return (int)i;
    return -1;
}
int Trip::direct() const
{
    int n = 0;
    for (const Hop &h : hops)
        n += h.d == 1;
    for (const Watcher &w : watchers)
        if (w.direct && std::none_of(hops.begin(), hops.end(), [&](const Hop &h) { return h.d == 1 && !h.name.empty() && h.name == w.name; }))
            n++;
    return n;
}

Trip follow(const std::vector<Report> &reports, const Look &look, const Spot &from)
{
    Trip t;
    std::map<std::string, std::vector<std::string>> next; // the hops seen right after each one, "" the sender
    for (const Report &r : reports)
        for (size_t i = 0; i < r.path.size(); i++) {
            std::vector<std::string> &v = next[i ? r.path[i - 1] : std::string()];
            if (std::find(v.begin(), v.end(), r.path[i]) == v.end())
                v.push_back(r.path[i]);
            t.codeBytes = (int)r.path[i].size() / 2;
        }
    // the shortest way to each repeater; every step of it is one that a report really showed
    std::map<std::string, int> have;
    struct Step {
        std::string code;
        int at, d;
        Spot near;
    };
    std::deque<Step> todo = {{"", -1, 0, from}};
    while (!todo.empty()) {
        const Step s = todo.front();
        todo.pop_front();
        const auto it = next.find(s.code);
        if (it == next.end())
            continue;
        for (const std::string &c : it->second) {
            if (have.count(c))
                continue;
            Hop h;
            h.code = c, h.d = s.d + 1, h.up = s.at;
            const Places p = look ? look(c) : Places();
            const Place *best = nullptr; // of several it could be, the nearest to where the packet just was
            double bestKm = 0;
            for (const Place &x : p.list) {
                const double km = kmApart(s.near, x.at);
                if (!best || (x.at.ok && !best->at.ok) || (km >= 0 && (bestKm < 0 || km < bestKm)))
                    best = &x, bestKm = km;
            }
            if (best)
                h.name = best->name, h.at = best->at;
            h.guess = !(p.sure && p.list.size() == 1);
            have[c] = (int)t.hops.size();
            t.hops.push_back(h);
            t.depth = std::max(t.depth, h.d);
            todo.push_back({c, (int)t.hops.size() - 1, h.d, h.at.ok ? h.at : s.near});
        }
    }
    for (const Report &r : reports) {
        if (r.who.empty())
            continue;
        auto w = std::find_if(t.watchers.begin(), t.watchers.end(), [&](const Watcher &x) { return x.key == r.who; });
        const bool first = w == t.watchers.end();
        if (first) {
            Watcher n;
            n.key = r.who, n.name = r.name.empty() ? r.who : r.name, n.region = r.region, n.at = r.at;
            n.km = kmApart(from, r.at), n.path = r.path;
            t.watchers.push_back(n);
            w = t.watchers.end() - 1;
        } else if (r.path.size() < w->path.size())
            w->path = r.path;
        if (r.path.empty()) {
            w->direct = true;
            if (r.hasSnr && (!w->hasSnr || r.snr > w->snr))
                w->hasSnr = true, w->snr = r.snr;
        }
    }
    std::stable_sort(t.watchers.begin(), t.watchers.end(), [](const Watcher &a, const Watcher &b) { return a.km > b.km; });
    for (const Watcher &w : t.watchers)
        t.farKm = std::max(t.farKm, w.km);
    for (const Hop &h : t.hops)
        if (!h.guess)
            t.farKm = std::max(t.farKm, kmApart(from, h.at));
    return t;
}

double snrLimit(int sf)
{
    static const double L[] = {-2.5, -5, -7.5, -10, -12.5, -15, -17.5, -20}; // SF5 to SF12, Semtech's datasheets
    return sf >= 5 && sf <= 12 ? L[sf - 5] : -12.5;
}

Verdict judge(const Trip &t, int sf, bool server)
{
    Verdict v;
    int beside = 0; // right next to it, like your own other boards: they prove nothing about how far it reaches
    double best = -99;
    for (const Watcher &w : t.watchers) {
        beside += w.direct && w.km >= 0 && w.km < 0.25;
        if (w.direct && w.hasSnr)
            best = std::max(best, w.snr);
    }
    const int heard = std::max(0, t.direct() - beside);
    char b[200];
    if (!heard && !beside && t.watchers.empty() && t.hops.empty()) {
        v.title = "Nobody heard it";
        v.tips = {"Check that frequency, bandwidth and spreading factor match your mesh.", "Check the antenna: on tight, and made for your band.",
                  server ? "It may still be getting out: only repeaters, and observers on your server, can show here."
                         : "No server is picked, so only repeaters this Zero can hear show here. V picks one."};
        return v;
    }
    const bool faint = best > -99 && best < snrLimit(sf) + 3;
    if (faint) {
        snprintf(b, sizeof(b), "The best direct signal was %.1f dB, and SF%d stops near %.1f dB. Try the antenna higher or outside.", best, sf, snrLimit(sf));
        v.tips.push_back(b);
    }
    if (beside && !heard)
        v.tips.push_back("Only radios right next to it heard it directly. Test it from where it will be used.");
    if (heard == 1)
        v.tips.push_back("Only one radio heard it directly. If that one goes down, this one is cut off. A clearer spot usually finds a second.");
    if (t.codeBytes == 1)
        v.tips.push_back("It uses 1-byte path codes, which repeaters share, so some names are guesses. More > Radio > Path hash size: 2 bytes is clearer "
                         "(repeaters older than MeshCore 1.14 drop those: ask your group first).");
    v.tone = heard >= 3 && !faint ? Verdict::GOOD : Verdict::WARN;
    v.title = heard >= 3 && !faint ? "Working well" : heard >= 2 && !faint ? "Getting out" : heard ? "Getting out, barely"
              : beside             ? "Only heard right next to it" : "Heard, but not directly by anyone we can name";
    return v;
}

// ---- the helper's answer: tab-separated lines (see dist/reach.py) ----
void ReachAnswer::line(const std::string &l)
{
    if (l.size() < 2 || l.size() > 1200 || l[1] != '\t')
        return;
    const std::vector<std::string> f = split(l, '\t', 12);
    double x, y, z;
    switch (l[0]) {
    case 'E':
        error = clean(f[1], 160);
        break;
    case 'P': // P type flood
        if (f.size() >= 3 && number(f[1], -1, 15, x))
            packet.type = (int)x, packet.flood = f[2] == "1", gotPacket = true;
        break;
    case 'O': // O name lat lon
        if (f.size() >= 4)
            packet.origin.name = clean(f[1], 31), packet.origin.at = spotOf(f[2], f[3]);
        break;
    case 'R': { // R key name region lat lon snr path
        if (f.size() < 8 || packet.reports.size() >= kReports || f[1].size() != 12 ||
            !std::all_of(f[1].begin(), f[1].end(), [](char c) { return hexv(c) >= 0; }))
            return;
        Report r;
        r.who = upper(f[1]), r.name = clean(f[2], 31), r.region = clean(f[3], 12), r.at = spotOf(f[4], f[5]);
        r.hasSnr = number(f[6], -40, 40, r.snr);
        if (!f[7].empty())
            for (const std::string &c : split(f[7], ',', 66)) {
                if (!hopCode(c) || r.path.size() >= 64)
                    return; // not a route: the whole report goes
                r.path.push_back(upper(c));
            }
        std::set<std::string> all = codes;
        all.insert(r.path.begin(), r.path.end());
        if (all.size() > kPlaces)
            return; // more repeaters than any packet meets: drawing them would hold up the screens
        codes.swap(all);
        packet.reports.push_back(r);
        break;
    }
    case 'H': { // H code sure count name lat lon key: a repeater this code could be, one line for each
        if (f.size() < 8 || !hopCode(f[1]) || !number(f[3], 0, 100000, x))
            return;
        const std::string c = upper(f[1]);
        if (packet.places.size() >= kPlaces && !packet.places.count(c))
            return;
        Places &p = packet.places[c];
        p.sure = f[2] == "1", p.n = (int)x;
        if (p.list.size() < kPlaceList)
            p.list.push_back({clean(f[4], 31), upper(clean(f[7], 12)), spotOf(f[5], f[6])});
        break;
    }
    case 'A': // A hash
        if (f[1].size() == 16 && adverts.size() < 50 && std::all_of(f[1].begin(), f[1].end(), [](char c) { return hexv(c) >= 0; }))
            adverts.push_back(f[1]);
        break;
    case 'D': // D days
        if (number(f[1], 0, 60, x))
            days = (int)x;
        break;
    case 'L': // L name key lat lon they we observer
        if (f.size() < 8 || links.size() >= kLinks || !number(f[5], 0, 1e9, y) || !number(f[6], 0, 1e9, z))
            return;
        links.push_back({{clean(f[1], 31), upper(clean(f[2], 12)), spotOf(f[3], f[4])}, (uint32_t)y, (uint32_t)z, f[7] == "1"});
        break;
    default:
        break;
    }
}
void ReachAnswer::text(const std::string &all)
{
    size_t a = 0;
    while (a < all.size()) {
        size_t e = all.find('\n', a);
        if (e == std::string::npos)
            e = all.size();
        line(all.substr(a, e - a));
        a = e + 1;
    }
}

bool hostOk(const std::string &h)
{
    if (h.size() < 4 || h.size() > 120 || h.find('.') == std::string::npos || h.find("..") != std::string::npos || h.front() == '.' ||
        h.back() == '.' || h.front() == '-')
        return false;
    return std::all_of(h.begin(), h.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-'; });
}

// ---- the engine ----
Reach::Reach(ZeroModel &m) : helper(libDir() + "/reach.py"), model(m)
{
    std::string h;
    if (model.loadData("reach_server", h) && hostOk(h))
        host = h;
    loadPast();
}
Reach::~Reach() { childStop(job.pid, job.fd); }

int Reach::Sent::firstHops() const
{
    std::vector<std::string> v;
    for (const Report &e : echoes)
        if (!e.path.empty() && std::find(v.begin(), v.end(), e.path[0]) == v.end())
            v.push_back(e.path[0]);
    return (int)v.size();
}

Reach::Sent &Reach::add(Kind k, uint32_t id)
{
    Sent s;
    s.no = nextNo++, s.id = id, s.kind = k, s.sentMs = nowMs;
    s.t = model.now();
    sent.push_front(s);
    while (sent.size() > kKeep) // (a packet being tested or looked up just loses its place: every use checks)
        sent.pop_back();
    ver++;
    lastNo = s.no;
    return sent.front();
}
Reach::Sent *Reach::find(uint32_t no)
{
    if (no && tst.other.no == no)
        return &tst.other;
    for (Sent &s : sent)
        if (s.no == no)
            return &s;
    return nullptr;
}
const Reach::Sent *Reach::byNo(uint32_t no) const { return const_cast<Reach *>(this)->find(no); }
const Reach::Sent *Reach::byChatId(uint32_t id) const
{
    for (const Sent &s : sent)
        if (id && s.id == id)
            return &s;
    return nullptr;
}

void Reach::onRefused()
{
    if (!lastNo || sent.empty() || sent.front().no != lastNo)
        return;
    const bool test = tst.self && tst.no == lastNo && tst.state != Test::DONE;
    sent.pop_front();
    lastNo = 0, ver++;
    if (test)
        tst.note = "The radio refused the advert.", testDone();
}
void Reach::onSent(const std::vector<uint8_t> &f, uint32_t id)
{
    lastNo = 0;
    if (f.empty())
        return;
    if (f[0] == 3 && f.size() > 7) { // a channel message: [3, type, channel, time 4, text]
        if (f[1] != 0)
            return;
        hx::Channel c;
        uint8_t secret[16];
        if (!model.channelAt(f[2], c) || !model.channelSecret(f[2], secret))
            return;
        const uint32_t ts = (uint32_t)f[3] | (uint32_t)f[4] << 8 | (uint32_t)f[5] << 16 | (uint32_t)f[6] << 24;
        const std::string text((const char *)&f[7], f.size() - 7);
        PacketId h{};
        const bool known = channelTextId(secret, ts, model.nodeName(), text.c_str(), text.size(), h);
        Sent &s = add(CHANNEL, id);
        s.what = c.name, s.text = clean(text, 160), s.hash = h, s.known = known;
    } else if (f[0] == 2 && f.size() > 13) { // a direct message: [2, type, attempt, time 4, key 6, text]
        if (f[1] != 0)
            return;
        hx::Contact c;
        Sent &s = add(DIRECT, id);
        s.dst = f[7];
        if (model.findContact(&f[7], c))
            s.what = c.name, s.flood = c.pathLen < 0;
        s.text = clean(std::string((const char *)&f[13], f.size() - 13), 160);
    } else if (f[0] == 7 && f.size() > 1 && f[1] == 1) { // a flood advert (a zero-hop one is never passed on)
        Sent &s = add(ADVERT, 0);
        s.what = "Advert";
        if (tst.self && tst.state == Test::READY && tst.asked)
            tst.no = s.no, tst.state = Test::LISTEN;
    }
}

// an advert says who it's from in the clear, so anybody can write a name there: only its signature proves it
static bool signedAdvert(const uint8_t *pay, size_t n) // [key 32, time 4, signature 64, the rest]; signed: all but the signature
{
    if (n < 100 || n > 255)
        return false;
    uint8_t msg[255];
    memcpy(msg, pay, 36);
    memcpy(msg + 36, pay + 100, n - 100);
    return ed25519_verify(pay + 36, msg, n - 64, pay) == 1;
}
static std::string idKey(const uint8_t k[32])
{
    std::string s;
    char b[3];
    for (int i = 0; i < 32; i++)
        snprintf(b, sizeof(b), "%02x", k[i]), s += b;
    return s;
}

void Reach::onHeard(const uint8_t *raw, size_t len, int snr4)
{
    hx::Packet p;
    if (!raw || !decodePacket(raw, len, p))
        return;
    const uint8_t type = (raw[0] >> 2) & 15;
    if (p.direct || (type != 2 && type != 4 && type != 5))
        return; // only a flood's path lists who carried it
    PacketId h;
    memcpy(h.data(), p.hash, 8);
    // the payload, past the header, transport codes, path length and path: decodePacket checked they are all there
    const size_t at = 1 + ((raw[0] & 3) == 0 ? 4 : 0) + 1 + (size_t)p.pathLen * p.hashSize;
    const uint8_t *pay = raw + at;
    const size_t plen = len - at;
    uint8_t me[32];
    model.pubKey(me);
    Sent *s = nullptr;
    // its hash says which one it is; else ours by who it's from, and from then on by its hash
    for (Sent &x : sent)
        if (nowMs - x.sentMs <= kEchoMs && x.known && x.hash == h) {
            s = &x;
            break;
        }
    for (Sent &x : sent) {
        if (s || nowMs - x.sentMs > kEchoMs)
            break; // newest first
        if (!x.known && ((x.kind == ADVERT && type == 4 && plen >= 32 && !memcmp(pay, me, 32) && signedAdvert(pay, plen)) ||
                         (x.kind == DIRECT && type == 2 && plen >= 2 && pay[0] == x.dst && pay[1] == me[0])))
            s = &x, x.hash = h, x.known = true;
    }
    if (!p.pathLen && s && s != &tst.other)
        return; // our own transmission, picked up by a second radio here: nobody passed it on
    Report r;
    r.at = here(), r.hasSnr = true, r.snr = snr4 / 4.0;
    for (int i = 0; i < p.pathLen; i++)
        r.path.push_back(hexUp(raw + at - (size_t)(p.pathLen - i) * p.hashSize, p.hashSize));
    // another node's test: its advert, heard here
    if (!s && !tst.self && (tst.state == Test::LISTEN || tst.state == Test::HEARD) && type == 4 && plen >= 32 &&
        (tst.other.known ? tst.other.hash == h : idKey(pay) == tst.key && signedAdvert(pay, plen))) {
        s = &tst.other;
        s->hash = h, s->known = true;
        r.who = "THISZERO", r.name = "This Zero";
        if (tst.state == Test::LISTEN)
            tst.state = Test::HEARD, tst.until = std::min(tst.until, nowMs + kAfterMs);
    }
    if (!s)
        return;
    if (s->copies < 65535)
        s->copies++, s->nHops = -1;
    s->far = std::max(s->far, p.pathLen);
    auto same = std::find_if(s->echoes.begin(), s->echoes.end(), [&](const Report &e) { return e.path == r.path; });
    if (same != s->echoes.end())
        same->snr = std::max(same->snr, r.snr);
    else if (s->echoes.size() < kEchoes)
        s->echoes.push_back(r);
    ver++;
    if (s->id && s->kind == CHANNEL)
        model.repeated(s->id, (uint8_t)std::min<int>(s->copies, 255), s->far);
}

std::string Reach::serverName() const
{
    for (int i = 0; i < kReachServerCount; i++)
        if (host == kReachServers[i].host)
            return kReachServers[i].name;
    return host;
}
bool Reach::setServer(const std::string &h)
{
    if (!h.empty() && !hostOk(h))
        return false;
    host = h;
    endJob();
    if (tst.state != Test::IDLE && tst.state != Test::DONE)
        tst.base = false, tst.note = h.empty() ? "" : "The server was changed during the test, so it can't tell the new advert from older ones.";
    if (tst.state == Test::READY)
        tst.haveBefore = true; // that question went with the job: the test goes on without its answer
    linksAt = 0, linkAns = ReachAnswer();
    for (Sent &s : sent)
        s.asked = false, s.info = PacketInfo(), s.error.clear();
    ver++;
    return model.saveData("reach_server", h);
}

Spot Reach::here() const
{
    int32_t la, lo;
    if (model.gpsFix(la, lo) || model.selfPosition(la, lo))
        return Spot::of(la / 1e6, lo / 1e6);
    return Spot();
}

// what a code could be: the server's answer when it is certain, else this radio's own list (nearer, so likelier)
Places Reach::look(const PacketInfo *info, const std::string &code) const
{
    const Places *p = nullptr;
    if (info) {
        const auto it = info->places.find(code);
        if (it != info->places.end())
            p = &it->second;
    }
    if (p && p->sure)
        return *p;
    Places own;
    hx::Contact c;
    for (size_t i = 0; i < model.contactCount(); i++)
        if (model.contactAt(i, c) && c.type == hx::NodeType::Repeater && !(c.key[0] == 'M' && c.key[1] == 'T') &&
            hexUp(c.key, code.size() / 2) == code) {
            own.n++;
            if (own.list.size() < kPlaceList)
                own.list.push_back({c.name, hexUp(c.key, 6), Spot::of(c.lat / 1e6, c.lon / 1e6)});
        }
    if (own.n && (!p || p->list.empty() || p->n > (int)p->list.size())) {
        own.sure = !p && own.n == 1 && code.size() > 2;
        return own;
    }
    return p ? *p : own;
}

const Reach::Sent &Reach::counted(const Sent &s) const
{
    if (s.nHops < 0) {
        const Trip t = trip(s, false);
        s.nHops = (int)t.hops.size(), s.nWatch = (int)t.watchers.size();
    }
    return s;
}
Trip Reach::trip(const Sent &s, bool places) const
{
    std::vector<Report> r = s.echoes;
    r.insert(r.end(), s.info.reports.begin(), s.info.reports.end());
    if (s.asked && !s.info.flood)
        for (Report &x : r)
            x.path.clear();
    Spot from = here();
    if (&s == &tst.other) {
        from = s.info.origin.at;
        hx::Contact c;
        uint8_t k[6];
        if (!from.ok && fromHex(tst.key.substr(0, 12), k, 6) && model.findContact(k, c))
            from = Spot::of(c.lat / 1e6, c.lon / 1e6);
    } else // this radio may be one of the server's observers: it doesn't count as having heard itself
        r.erase(std::remove_if(r.begin(), r.end(), [me = upper(selfKey().substr(0, 12))](const Report &x) { return x.who == me; }), r.end());
    if (!places)
        return follow(r, Look(), from);
    return follow(r, [&](const std::string &c) { return look(s.asked ? &s.info : nullptr, c); }, from);
}

std::string Reach::selfKey() const
{
    uint8_t k[32];
    model.pubKey(k);
    std::string s = hexUp(k, 32);
    for (char &c : s)
        if (c >= 'A')
            c = (char)(c + 32);
    return s;
}

// ---- the server, one question at a time ----
void Reach::endJob()
{
    childStop(job.pid, job.fd);
    job = Job();
}
bool Reach::run(Job::Kind k, const std::vector<std::string> &args, uint32_t no)
{
    if (host.empty() || job.kind != Job::NONE)
        return false;
    std::vector<std::string> a = {"python3", "-I", helper, host};
    a.insert(a.end(), args.begin(), args.end());
    if (!childStart(a, job.pid, job.fd))
        return false;
    job.kind = k, job.no = no, job.since = nowMs, job.out.clear();
    ver++;
    return true;
}
bool Reach::askingFor(uint32_t no) const { return job.kind == Job::PACKET && job.no == no; }

void Reach::ask(uint32_t no, bool again)
{
    Sent *s = find(no);
    if (!s || !s->known || host.empty() || (s->asked && !again) || askingFor(no))
        return;
    if (job.kind == Job::LINKS || job.kind == Job::PACKET) // the page moved on: the older question goes
        endJob();
    s->error.clear();
    if (job.kind != Job::NONE)
        return; // a test's question is out: the page asks again
    if (!run(Job::PACKET, {"packet", idHex(s->hash)}, no))
        s->error = "Reach's helper couldn't start (python3 is needed).";
}
void Reach::askLinks()
{
    if (job.kind == Job::PACKET) // the page moved on
        endJob();
    if (host.empty() || job.kind != Job::NONE)
        return;
    linkAns = ReachAnswer();
    linksAt = 0;
    if (!run(Job::LINKS, {"links", selfKey()}, 0))
        linkAns.error = "Reach's helper couldn't start (python3 is needed).", linksAt = nowMs | 1;
}

void Reach::finished(const std::string &out, bool ok)
{
    ReachAnswer a;
    a.text(out);
    if (!ok && a.error.empty())
        a.error = "No answer from the server.";
    const Job::Kind k = job.kind;
    const uint32_t no = job.no;
    job = Job();
    ver++;
    if (k == Job::PACKET) {
        Sent *s = find(no);
        if (!s)
            return;
        if (a.gotPacket) {
            s->nHops = -1, s->info = std::move(a.packet), s->asked = true, s->error.clear();
            if (testSent() == s && tst.state == Test::LISTEN && !s->info.reports.empty())
                tst.state = Test::HEARD, tst.until = std::min(tst.until, nowMs + kAfterMs);
        } else
            s->error = a.error.empty() ? "This server hasn't seen that packet." : a.error;
    } else if (k == Job::LINKS) {
        linkAns = std::move(a), linksAt = nowMs | 1;
    } else if (k == Job::BEFORE) {
        tst.before = a.adverts, tst.haveBefore = true, tst.base = a.error.empty();
        tst.note = a.error;
    } else if (k == Job::ADVERTS) {
        tst.note = a.error;
        Sent *s = const_cast<Sent *>(testSent());
        for (const std::string &h : a.adverts) // newest first: the first one that wasn't there before
            if (s && !s->known && std::find(tst.before.begin(), tst.before.end(), h) == tst.before.end() && fromHex(h, s->hash.data(), 8)) {
                s->known = true;
                break;
            }
    }
}

void Reach::pollFds(std::vector<int> &out) const
{
    if (job.fd >= 0)
        out.push_back(job.fd);
}

void Reach::poll(uint32_t ms)
{
    nowMs = ms;
    if (job.kind != Job::NONE) {
        int st = 0;
        if (childReap(job.pid, job.fd, job.out, kOutMax, st)) {
            const std::string o = std::move(job.out);
            finished(o, WIFEXITED(st) && WEXITSTATUS(st) == 0);
        } else if (ms - job.since > kJobMs) {
            childStop(job.pid, job.fd);
            finished("E\tThe server took too long.", false);
        }
    }
    testPoll(ms);
    if (trc.state == Trace::WAIT && (int32_t)(ms - trc.until) >= 0)
        trc.state = Trace::LOST, ver++;
}

// ---- testing a node: does anybody hear it? ----
const Reach::Sent *Reach::testSent() const { return tst.self ? byNo(tst.no) : tst.other.no ? &tst.other : nullptr; }

bool Reach::startTest(std::string key, std::string name) // copies: a test repeated passes its own, which is reset here
{
    if (!model.radioUp() || (!key.empty() && key.size() != 64))
        return false;
    endJob();
    tst = Test();
    tst.self = key.empty();
    tst.key = tst.self ? selfKey() : key;
    tst.name = tst.self ? model.nodeName() : clean(name, 31);
    tst.state = Test::READY;
    tst.until = nowMs + kTestMs;
    if (!tst.self) {
        tst.other.no = nextNo++, tst.other.kind = ADVERT, tst.other.what = tst.name, tst.other.t = model.now(), tst.other.sentMs = nowMs;
    }
    tst.haveBefore = !run(Job::BEFORE, {"adverts", tst.key}, 0); // the adverts it has already, so the new one stands out
    ver++;
    return true;
}
void Reach::stopTest()
{
    if (tst.state != Test::IDLE && tst.state != Test::DONE)
        endJob();
    tst = Test();
    ver++;
}
void Reach::testPoll(uint32_t ms)
{
    if (tst.state == Test::IDLE || tst.state == Test::DONE)
        return;
    if (tst.state == Test::READY && tst.haveBefore && !tst.asked) {
        if (tst.self && !model.sendAdvert(true)) {
            tst.note = "The radio isn't connected.";
            return testDone();
        }
        tst.asked = true; // this radio's own: onSent says which one it is, once it has gone out
        if (!tst.self)
            tst.state = Test::LISTEN;
        tst.until = ms + kTestMs, tstPollAt = ms + 4000;
        ver++;
        return;
    }
    if ((int32_t)(ms - tst.until) >= 0)
        return testDone();
    const Sent *s = testSent();
    if (tst.state == Test::LISTEN && s && !s->echoes.empty())
        tst.state = Test::HEARD, tst.until = std::min(tst.until, ms + kAfterMs), ver++;
    if (tst.state == Test::READY || host.empty() || !s || job.kind != Job::NONE || (int32_t)(ms - tstPollAt) < 0)
        return;
    tstPollAt = ms + 7000;
    if (s->known)
        run(Job::PACKET, {"packet", idHex(s->hash)}, s->no);
    else if (tst.base) // without the list from before, an old advert would pass for the new one
        run(Job::ADVERTS, {"adverts", tst.key}, s->no);
}
void Reach::testDone()
{
    tst.state = Test::DONE;
    ver++;
    if (const Sent *s = testSent(); s && verdict(9).tested) {
        const Trip t = trip(*s);
        Past p;
        p.name = tst.name, p.t = model.now(), p.direct = t.direct(), p.repeats = (int)t.hops.size(), p.watchers = (int)t.watchers.size(), p.km = t.farKm;
        pasts.insert(pasts.begin(), p);
        if (pasts.size() > 20)
            pasts.resize(20);
        savePast();
    }
}
Verdict Reach::verdict(int sf) const
{
    const Sent *s = testSent();
    Verdict v;
    v.tone = Verdict::WARN;
    if (!s || (tst.self && !tst.asked)) { // it never went: that says nothing about who can hear it
        v.tested = false, v.title = "The advert wasn't sent";
        v.tips = {tst.note.empty() ? "The radio didn't take it. Is it connected?" : tst.note};
    } else if (!s->known && !tst.note.empty()) {
        v.tested = false, v.title = "No result", v.tips = {tst.note};
    } else
        v = judge(trip(*s), sf, !host.empty());
    return v;
}
const Reach::Past *Reach::before() const
{
    bool skip = tst.state == Test::DONE; // its own result is the newest
    for (const Past &p : pasts)
        if (p.name == tst.name) {
            if (!skip)
                return &p;
            skip = false;
        }
    return nullptr;
}
void Reach::savePast() const
{
    std::string o;
    char b[160];
    for (const Past &p : pasts) {
        snprintf(b, sizeof(b), "%u\t%d\t%d\t%d\t%.1f\t%s\n", (unsigned)p.t, p.direct, p.repeats, p.watchers, p.km, p.name.c_str());
        o += b;
    }
    model.saveData("reach_tests", o);
}
void Reach::loadPast()
{
    std::string s;
    if (!model.loadData("reach_tests", s) || s.size() > 8192)
        return;
    for (const std::string &l : split(s, '\n', 21)) {
        const std::vector<std::string> f = split(l, '\t', 6);
        double t, d, r, w, km;
        if (f.size() == 6 && number(f[0], 0, 4294967295.0, t) && number(f[1], 0, 1000, d) && number(f[2], 0, 1000, r) && number(f[3], 0, 1000, w) &&
            number(f[4], -1, 20100, km))
            pasts.push_back({clean(f[5], 31), (uint32_t)t, (int)d, (int)r, (int)w, km});
    }
}

// ---- tracing a route: one packet along exactly these repeaters and back ----
int Reach::traceBytes() const
{
    int32_t mode = 0;
    model.getSetting("hash_mode", mode);
    return mode >= 1 ? 2 : 1;
}
bool Reach::startTrace(const std::vector<std::string> &codes, std::string &err)
{
    const size_t n = (size_t)traceBytes();
    if (codes.empty() || codes.size() > 6)
        return err = "Pick one to six repeaters", false;
    if (trc.state == Trace::WAIT)
        return err = "A trace is still on its way", false;
    if (traced && nowMs - lastTraceAt < kTraceGapMs)
        return err = "Wait a few seconds between traces", false;
    std::vector<uint8_t> path;
    auto put = [&](const std::string &c) {
        uint8_t b[2];
        if (c.size() != n * 2 || !fromHex(c, b, n))
            return false;
        path.insert(path.end(), b, b + n);
        return true;
    };
    for (const std::string &c : codes) // out...
        if (!put(c))
            return err = "That route can't be traced", false;
    for (size_t i = codes.size() - 1; i-- > 0;) // ...and back the same way
        put(codes[i]);
    Trace t;
    model.randomBytes((uint8_t *)&t.tag, 4);
    if (!model.sendTrace(t.tag, (uint8_t)(n - 1), path))
        return err = "The radio isn't connected", false;
    t.codes = codes, t.path = path, t.state = Trace::WAIT, t.at = nowMs;
    t.until = nowMs + 8000 + 3000 * (uint32_t)(codes.size() * 2);
    trc = t;
    lastTraceAt = nowMs, traced = true;
    ver++;
    return true;
}
void Reach::onTrace(uint32_t tag, uint8_t flags, const uint8_t *path, size_t pathLen, const int8_t *snrs, size_t n)
{
    const size_t sz = (size_t)1 << (flags & 3);
    if ((trc.state != Trace::WAIT && trc.state != Trace::LOST) || tag != trc.tag || sz > 2 || !pathLen || pathLen % sz || n != pathLen / sz + 1 ||
        pathLen != trc.path.size() || memcmp(path, trc.path.data(), pathLen))
        return; // only the route that was asked for, as it was asked
    trc.legs.clear();
    std::string was; // "" this radio
    for (size_t i = 0; i < n; i++) {
        const std::string to = i + 1 < n ? hexUp(path + i * sz, sz) : "";
        trc.legs.push_back({was, to, snrs[i] / 4.0, true});
        was = to;
    }
    trc.state = Trace::DONE;
    ver++;
}
} // namespace hz
