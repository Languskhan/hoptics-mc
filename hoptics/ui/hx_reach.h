// Hoptics-MC Reach on the node's own screen: what the page shows (hx_ui_reach.inc) and the sums behind it. A lookup's
// result comes from the role (hoptics/net/hx_reachnet.h asks the server and checks its reply); what this radio sent and
// heard comes from the screens' own packet log. Free of LVGL and the Arduino core, so the PC tests run the same code
// (harness/parse). The sums are Hoptics Scope's reachlib.js, as on the web page (hoptics/web/reach.js). MIT licence.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace hxr
{
constexpr int MAX_HOPS = 40, MAX_REPORTS = 32, MAX_PATH = 16, MAX_LINKS = 24, MAX_AT = 3;

struct Place {
    char name[32] = ""; // a MeshCore name is up to 31 bytes
    float lat = 0, lon = 0;
    bool placed = false;
};
struct Hop { // a path code, and who the server thinks it is
    uint8_t code[3] = {}, size = 0;
    uint8_t n = 0;     // how many repeaters use it (the first MAX_AT are kept)
    bool sure = false; // one only
    Place at[MAX_AT];
};
struct Report { // one observer's copy
    char key[13] = "";
    Place who;
    int8_t snr4 = 0;
    bool hasSnr = false;
    uint8_t n = 0;                  // its route: indexes into Packet::hop, the first repeater first
    uint8_t path[MAX_PATH] = {};
};
struct Packet {
    uint8_t hash[8] = {};
    bool known = false; // the server has seen it
    bool flood = false; // only a flood's path names who carried it
    int8_t type = -1;
    uint32_t at = 0;
    char origin[13] = ""; // an advert's sender: its key, and where it says it is
    Place from;
    uint8_t nh = 0, nr = 0;
    bool cut = false; // there was more than fits
    Hop hop[MAX_HOPS];
    Report report[MAX_REPORTS];
};
struct Link {
    Place who;
    char key[13] = "";
    uint32_t we = 0, they = 0; // times it was heard, times it heard this node
};
struct Links {
    uint8_t days = 0, n = 0;
    uint16_t more = 0;
    Link link[MAX_LINKS]; // busiest first
};
// the role's answer to the last question
struct Result {
    enum Kind : uint8_t { NONE, PACKET, LINKS } kind = NONE;
    enum State : uint8_t { IDLE, BUSY, DONE, FAILED } state = IDLE;
    uint32_t seq = 0; // changes with every change below
    char err[64] = "";
    Packet pk;
    Links links;
};

// ---------------------------------------------------------------- sums
inline bool placedAt(double la, double lo)
{
    return std::isfinite(la) && std::isfinite(lo) && std::fabs(la) <= 85 && std::fabs(lo) <= 180 && !(std::fabs(la) < 0.01 && std::fabs(lo) < 0.01);
}
inline double kmApart(const Place &a, const Place &b) // -1 when either isn't placed
{
    if (!a.placed || !b.placed)
        return -1;
    const double R = 3.14159265358979 / 180, x = std::sin((b.lat - a.lat) * R / 2), y = std::sin((b.lon - a.lon) * R / 2);
    const double s = x * x + std::cos(a.lat * R) * std::cos(b.lat * R) * y * y;
    return 12742.0 * std::asin(std::sqrt(s < 1 ? s : 1));
}
inline double snrLimit(int sf) { return sf >= 5 && sf <= 12 ? -2.5 * (sf - 4) : -12.5; } // the weakest LoRa can read (Semtech)
inline int tone(double snr, int sf) // 2 good, 1 fair, 0 weak
{
    const double m = snr - snrLimit(sf);
    return m >= 10 ? 2 : m >= 5 ? 1 : 0;
}

// a packet's trip: the server's reports and what this radio heard itself, as nodes on a map
struct Stop {
    uint8_t code[3] = {}, size = 0;
    Place at;
    bool guess = false;
    int depth = 0; // hops from the sender
    int up = -1;   // the stop before it, -1 the sender
};
struct Seer { // an observer
    Place at;
    int8_t snr4 = 0;
    bool hasSnr = false;
    std::vector<int> path; // stops, first to last
    double km = -1;        // from the sender (or this radio)
};
struct Trip {
    std::vector<Stop> stops;
    std::vector<Seer> seers;
    double farKm = -1;
    int hops = 0;
    int find(const uint8_t *code, int size) const
    {
        for (size_t i = 0; i < stops.size(); i++)
            if (stops[i].size == size && !memcmp(stops[i].code, code, (size_t)size))
                return (int)i;
        return -1;
    }
};
// the repeater a code most likely is: the only one, else the one nearest the stop before it
inline bool choose(const Hop *h, const Place &near, Place &out)
{
    out = Place();
    if (!h || !h->n)
        return true;
    const int n = h->n < MAX_AT ? h->n : MAX_AT;
    int best = 0;
    double d0 = -1;
    for (int i = 0; i < n; i++) {
        const double d = kmApart(near, h->at[i]);
        if (d >= 0 && (d0 < 0 || d < d0))
            best = i, d0 = d;
    }
    out = h->at[best];
    return !h->sure;
}
struct Heard { // a copy this radio heard itself: its route
    uint8_t n = 0, size = 1;
    uint8_t path[16] = {};
};
// known(code, size): a repeater this radio knows by that code, for codes the server can't name
template <class F>
void follow(const Packet *pk, const std::vector<Heard> &mine, const Place &sender, const Place &me, const char *myKey, F &&known, Trip &t)
{
    t = Trip();
    const Place base = sender.placed ? sender : me;
    auto add = [&](const uint8_t *code, int size, const Hop *h, int up, int depth) {
        int i = t.find(code, size);
        if (i >= 0) {
            if (depth < t.stops[(size_t)i].depth) // a shorter way there: the line drawn is the shortest
                t.stops[(size_t)i].depth = depth, t.stops[(size_t)i].up = up;
            return i;
        }
        Stop s;
        memcpy(s.code, code, (size_t)size);
        s.size = (uint8_t)size;
        s.depth = depth;
        s.up = up;
        Place near = base;
        for (int k = up, g = 0; k >= 0 && g < 64; k = t.stops[(size_t)k].up, g++)
            if (t.stops[(size_t)k].at.placed) {
                near = t.stops[(size_t)k].at;
                break;
            }
        s.guess = choose(h, near, s.at);
        Place own;
        if ((!h || !h->n || (!h->sure && !s.at.placed)) && known(code, size, own))
            s.at = own, s.guess = size < 2;
        t.stops.push_back(s);
        return (int)t.stops.size() - 1;
    };
    if (pk && pk->known)
        for (int i = 0; i < pk->nr && i < MAX_REPORTS; i++) {
            const Report &r = pk->report[i];
            if (myKey && myKey[0] && !strcmp(r.key, myKey))
                continue; // this radio's own report
            Seer s;
            s.at = r.who, s.snr4 = r.snr4, s.hasSnr = r.hasSnr;
            int up = -1;
            for (int j = 0; pk->flood && j < r.n && j < MAX_PATH; j++) {
                if (r.path[j] >= pk->nh || r.path[j] >= MAX_HOPS)
                    break;
                const Hop &h = pk->hop[r.path[j]];
                if (h.size < 1 || h.size > 3)
                    break;
                up = add(h.code, h.size, &h, up, j + 1);
                s.path.push_back(up);
            }
            s.km = kmApart(base, s.at);
            bool dup = false;
            for (Seer &o : t.seers) // the same observer twice: its shortest route
                if (!strcmp(o.at.name, s.at.name) && s.at.name[0]) {
                    dup = true;
                    if (s.path.size() < o.path.size())
                        o = s;
                }
            if (!dup)
                t.seers.push_back(s);
        }
    for (const Heard &h : mine) {
        int up = -1;
        for (int j = 0; j < h.n && (j + 1) * h.size <= (int)sizeof(h.path); j++)
            up = add(h.path + j * h.size, h.size, nullptr, up, j + 1);
    }
    for (const Stop &s : t.stops) {
        t.hops = t.hops > s.depth ? t.hops : s.depth;
        const double d = s.guess ? -1 : kmApart(base, s.at);
        t.farKm = d > t.farKm ? d : t.farKm;
    }
    for (const Seer &s : t.seers)
        t.farKm = s.km > t.farKm ? s.km : t.farKm;
}

// the answer to "does this radio get out?" (reachlib.js testVerdict, the same words)
struct Verdict {
    int tone = 0; // 2 good, 1 fair, 0 bad
    const char *title = "";
    std::string tip;
    int direct = 0, repeaters = 0, observers = 0;
    double km = -1;
};
inline Verdict verdict(const Trip &t, int sf, bool asked)
{
    Verdict v;
    int beside = 0;
    double best = -99;
    for (const Stop &s : t.stops)
        if (s.depth == 1)
            v.direct++;
    for (const Seer &s : t.seers)
        if (s.path.empty()) {
            v.direct++;
            if (s.km >= 0 && s.km < 0.25)
                beside++;
            if (s.hasSnr && s.snr4 / 4.0 > best)
                best = s.snr4 / 4.0;
        }
    v.direct -= beside;
    v.repeaters = (int)t.stops.size(), v.observers = (int)t.seers.size(), v.km = t.farKm;
    if (!v.direct && !beside && t.stops.empty() && t.seers.empty()) {
        v.title = "Nobody heard it";
        v.tip = asked ? "Check the antenna, and that frequency, bandwidth and spreading factor match your mesh. It may still be getting out: only repeaters, and observers on "
                        "your server, can show up here."
                      : "Check the antenna, and that frequency, bandwidth and spreading factor match your mesh. No server was asked, so only repeaters this radio can hear show up.";
        return v;
    }
    const bool weak = best > -99 && best < snrLimit(sf) + 3;
    v.tone = v.direct >= 3 && !weak ? 2 : 1;
    v.title = v.tone == 2 ? "Working well" : v.direct >= 2 && !weak ? "Getting out" : v.direct ? "Getting out, barely" : beside ? "Only heard right next to it" : "Heard, but not directly";
    if (weak) {
        char b[160];
        snprintf(b, sizeof(b), "The best direct signal was %.1f dB. SF%d stops working near %.1f dB. Try the antenna higher or outside.", best, sf, snrLimit(sf));
        v.tip = b;
    } else if (v.direct == 1)
        v.tip = "Only one radio heard it directly. If that one goes down, this node is cut off. A higher or clearer spot usually finds a second.";
    else if (beside && !v.direct)
        v.tip = "Only radios right next to it heard it directly. Test it from where it will live.";
    return v;
}
} // namespace hxr
