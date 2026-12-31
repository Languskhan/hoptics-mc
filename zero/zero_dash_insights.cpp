// Hoptics Zero: the TV dashboard's Insights page, two views of three charts each (zero_ins_*.cpp), fed from what the
// dashboard already keeps. Mesh: how each MeshCore node reaches us (direct, or the repeater each flood came through
// last), packets per hour for the last 24 hours, and signal. Radio: where the nodes are (their advertised positions
// round ours), packets per hour by how they reached us with the noise floor, and the kinds of packets with three gauges.
// Everything here comes from the air, so every number is treated as hostile: sums are made in 64 bits and clamped,
// lists are cut to what the charts draw, nothing indexes past an array. MIT licence, see LICENSE.
//
// Layout, in 960x540 design units (px = 2 units on a 1080p TV). The top row (y 46..76): "Insights", the view buttons
// Mesh and Radio, a line saying what each chart's time span is. Cards from y 84 to 528. A chart sits in its card under
// the title: (card w - 16) x (card h - 16 - 22) units, so at 1080p (2 w - 32) x (2 h - 76) px:
//   Mesh:  Relay flow  x 12,  y 84,  936 x 226 -> 1840 x 376 px
//          Activity    x 12,  y 320, 536 x 208 -> 1040 x 340 px
//          Link quality x 560, y 320, 388 x 208 -> 744 x 340 px
//   Radio: Radar       x 12,  y 84,  420 x 444 -> 808 x 812 px  (left, full height: a map reads best near square)
//          Traffic 24h x 444, y 84,  504 x 194 -> 976 x 312 px  (top right: 24 columns want the width)
//          Mix, limits x 444, y 290, 504 x 238 -> 976 x 400 px  (bottom right: the ring beside its three gauges, which
//                                                               need about 400 px to show all three whole)
#include "zero_dash.h"
#include "zero_theme.h"
#include "zero_model.h"
#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <unordered_map>

namespace hz
{

namespace
{
// the dashboard's palette (as in zero_dash.cpp and zero_dash_pages.cpp)
const lv_color_t &BG = pal.bg, &CARD = pal.card, &LINE = pal.line, &TEXT = pal.text, &MUTED = pal.muted,
                 &CYAN = pal.cyan, &GREEN = pal.green, &AMBER = pal.amber, &RED = pal.red, &BLUE = pal.blue,
                 &VIOLET = pal.violet;

lv_obj_t *insLabel(lv_obj_t *parent, const lv_font_t *f, lv_color_t c, const char *t)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, t);
    return l;
}

void insText(lv_obj_t *l, const char *t) // only when it changed: no redraw for nothing
{
    if (!l)
        return;
    // what the label's font can't draw becomes a plain look-alike or is left out: never a hollow box
    const std::string v = ins::tvText(t, lv_obj_get_style_text_font(l, LV_PART_MAIN));
    if (strcmp(lv_label_get_text(l), v.c_str()) != 0)
        lv_label_set_text(l, v.c_str());
}

// (a node stays the same part when the chart's rows change places)
bool samePart(const ins::Pick &a, const ins::Pick &b) { return a.kind == b.kind && (a.index == b.index || !a.key.empty()) && a.hour == b.hour && a.layer == b.layer && a.key == b.key; }

uint32_t clamp32(uint64_t v) { return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v; }

bool isMt(const std::string &key) { return key.rfind("MT ", 0) == 0; }

} // namespace

// the labels the flow makes itself ("Direct", "Others", "Other repeaters", "Hash ab", "YOU"): a node or repeater that
// names itself like one of these (names come over the air) is shown so it can't pass for one. Compared on the letters
// and digits alone, any case: the chart drops control characters, spaces at the ends and anything its font can't
// draw, so "Direct\x07" or " Direct" would otherwise show as "Direct"
bool Dashboard::flowWord(const std::string &n)
{
    std::string k;
    for (unsigned char c : n)
        if (c < 0x80 && isalnum(c))
            k += (char)tolower(c);
    if (k == "direct" || k == "others" || k == "otherrepeaters" || k == "you")
        return true;
    return k.size() > 4 && k.compare(0, 4, "hash") == 0 &&
           std::all_of(k.begin() + 4, k.end(), [](char c) { return isxdigit((unsigned char)c) != 0; });
}

// our own Meshtastic node, as the other pages leave it out ("" when there's none)
std::string Dashboard::insightsSelf() const
{
    if (!model.meshtasticSelf())
        return std::string();
    char b[16];
    snprintf(b, sizeof(b), "MT !%08x", (unsigned)model.meshtasticSelf());
    return b;
}

// ---- the data ----

// Who reaches us and through which repeater. Only MeshCore: a Meshtastic packet carries no route.
// The counts are the node's direct and via tallies, kept since Hoptics started (the 24 h read back from the log at start
// included) and never aged out, so the card says "since start", not "24 h". A node keeps the first 8 different last
// hops it was heard through (zero_dash.cpp add()); past that a new one takes the quietest one's place and its count, so a
// node's total stays right and only its quiet hops can read a little high.
ins::Flow Dashboard::insightsFlow(std::vector<std::string> *senderKeys) const
{
    struct Src {
        const std::string *name;
        uint64_t total = 0;
        std::vector<std::pair<std::string, uint64_t>> to; // carrier label -> packets
    };
    std::vector<Src> src;
    std::map<std::string, uint64_t> repTotal; // every repeater label, packets carried for every sender
    // the names of the last-hop hashes, looked up once each and only for the busiest kNamed: a lookup scans every
    // repeater contact, and 3000 nodes x 8 hostile last hops could be 24000 different hashes every 5 s. A hash past
    // those carried too little to get a carrier of its own (it lands in "Other repeaters" either way), so it is
    // shown by its hash
    constexpr size_t kNamed = 256;
    std::unordered_map<std::string, std::string> named;
    {
        std::unordered_map<std::string, uint64_t> byHash;
        for (const auto &kv : nodes)
            if (!isMt(kv.first))
                for (const auto &v : kv.second.via)
                    byHash[v.first] += v.second;
        std::vector<std::pair<const std::string *, uint64_t>> busy;
        busy.reserve(byHash.size());
        for (const auto &h : byHash)
            if (h.second)
                busy.push_back({&h.first, h.second});
        const size_t keep = std::min(busy.size(), kNamed);
        std::partial_sort(busy.begin(), busy.begin() + (std::ptrdiff_t)keep, busy.end(), [](const auto &a, const auto &b) {
            return a.second != b.second ? a.second > b.second : *a.first < *b.first;
        });
        for (size_t i = 0; i < keep; i++)
            named.emplace(*busy[i].first, repeaterName(*busy[i].first));
    }
    uint64_t directAll = 0;
    for (const auto &kv : nodes) {
        const Node &n = kv.second;
        if (isMt(kv.first))
            continue;
        Src s;
        s.name = &kv.first;
        if (n.direct) {
            s.to.push_back({std::string(), n.direct}); // "": heard direct
            s.total += n.direct;
            directAll += n.direct;
        }
        for (const auto &v : n.via) {
            if (!v.second)
                continue;
            // a repeater doesn't forward a flood it sent itself, so a last hop that names the sender means another
            // repeater shares its hash: say the hash rather than claim the sender carried its own packet. A repeater
            // named like one of the flow's own labels ("Direct" above all) is shown by its hash too
            static const std::string unnamed; // "": shown by its hash
            const auto w = named.find(v.first);
            const std::string &who = w != named.end() ? w->second : unnamed;
            const std::string label = who.empty() || who == kv.first || flowWord(who) ? "Hash " + v.first : who;
            auto it = std::find_if(s.to.begin(), s.to.end(), [&](const auto &p) { return p.first == label; });
            if (it != s.to.end())
                it->second += v.second; // two hashes of one repeater (1 and 2 bytes): one carrier
            else
                s.to.push_back({label, v.second});
            s.total += v.second;
            repTotal[label] += v.second;
        }
        if (s.total)
            src.push_back(std::move(s));
    }
    // the busiest first; ties by name, so the same data always gives the same order (set() then skips it)
    std::sort(src.begin(), src.end(), [](const Src &a, const Src &b) {
        return a.total != b.total ? a.total > b.total : *a.name < *b.name;
    });

    ins::Flow f;
    // carriers: the busiest repeaters, then "Other repeaters" when they don't all fit, then "Direct"
    std::vector<std::pair<std::string, uint64_t>> reps(repTotal.begin(), repTotal.end());
    std::sort(reps.begin(), reps.end(), [](const auto &a, const auto &b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    const size_t slots = (size_t)ins::kFlowCarriers - (directAll ? 1 : 0);
    const size_t shown = reps.size() <= slots ? reps.size() : slots - 1;
    std::map<std::string, int> carrierAt;
    for (size_t i = 0; i < shown; i++) {
        carrierAt[reps[i].first] = (int)f.carriers.size();
        f.carriers.push_back(reps[i].first);
    }
    const int otherAt = reps.size() > shown ? (int)f.carriers.size() : -1;
    if (otherAt >= 0)
        f.carriers.push_back("Other repeaters");
    const int directAt = directAll ? (int)f.carriers.size() : -1;
    if (directAt >= 0)
        f.carriers.push_back("Direct");

    // senders: the busiest, the rest merged into "Others" (their packets kept, so the totals still add up)
    const size_t nSend = src.size() <= (size_t)ins::kFlowSenders ? src.size() : (size_t)ins::kFlowSenders - 1;
    for (size_t i = 0; i < nSend; i++)
        f.senders.push_back(flowWord(*src[i].name) ? "\"" + *src[i].name + "\"" : *src[i].name);
    if (src.size() > nSend)
        f.senders.push_back("Others");
    if (senderKeys) { // what each sender stands for, for a click on it: its node, or "" for Others
        senderKeys->clear();
        for (size_t i = 0; i < nSend; i++)
            senderKeys->push_back(*src[i].name);
        if (src.size() > nSend)
            senderKeys->push_back(std::string());
    }
    std::vector<std::vector<uint64_t>> sum(f.senders.size(), std::vector<uint64_t>(f.carriers.size(), 0));
    for (size_t i = 0; i < src.size(); i++) {
        auto &row = sum[std::min(i, f.senders.size() - 1)];
        for (const auto &t : src[i].to) {
            int c = directAt;
            if (!t.first.empty()) {
                auto it = carrierAt.find(t.first);
                c = it != carrierAt.end() ? it->second : otherAt;
            }
            if (c >= 0 && (size_t)c < row.size())
                row[(size_t)c] += t.second;
        }
    }
    for (size_t i = 0; i < sum.size(); i++)
        for (size_t c = 0; c < sum[i].size(); c++)
            if (sum[i][c])
                f.links.push_back({(int)i, (int)c, clamp32(sum[i][c])});
    return f;
}

// Packets an hour from the busiest nodes (MeshCore and Meshtastic), the last 24 hours: their own and what they relayed
ins::Heat Dashboard::insightsHeat(uint32_t now) const
{
    ins::Heat h;
    const std::string self = insightsSelf();
    std::vector<std::pair<const std::pair<const std::string, Node> *, uint32_t>> v; // (name, node), heard in 24 h
    for (const auto &kv : nodes)
        if (const uint32_t n = kv.second.heard24(now); n && kv.first != self)
            v.push_back({&kv, n});
    std::sort(v.begin(), v.end(), [](const auto &a, const auto &b) {
        return a.second != b.second ? a.second > b.second : a.first->first < b.first->first;
    });
    if (v.size() > (size_t)ins::kHeatRows)
        v.resize((size_t)ins::kHeatRows);
    const uint32_t nowH = now / 3600;
    for (const auto &p : v) {
        const Node &n = p.first->second;
        ins::HeatRow r;
        r.name = r.key = p.first->first;
        for (uint32_t k = 0; k < 24; k++) {
            if (nowH < 23 - k)
                continue; // before 1970: a clock that isn't set yet
            const uint32_t hour = nowH - 23 + k; // [23] = this hour
            const size_t slot = hour % 24;
            if (n.hHour[slot] == hour)
                r.hours[k] = (uint32_t)n.hOwn[slot] + n.hRelay[slot];
        }
        h.rows.push_back(std::move(r));
    }
    // the hour buckets are UTC hours (t / 3600, as the Node records them). The label is the local hour at the middle
    // of this hour's bucket: the same as the local hour where the offset is whole hours, and the bucket's own centre
    // (xx:00) where it's a half hour (India, parts of Australia), never an hour off
    tm lt{};
    const time_t tt = (time_t)nowH * 3600 + 1800;
    if (localtime_r(&tt, &lt))
        h.nowHour = std::max(0, std::min(23, lt.tm_hour));
    return h;
}

// Every node with a signal of its own (heard direct, or relaying to us): its average RSSI (since start), its last SNR,
// what was heard from it in 24 h (bubble size: one time span for all, so a node quiet today is the smallest bubble,
// not a big one from an old all-time count), how its latest packet came (hops), and whether it's a repeater.
// Every signal kept is one heard straight from the node (add() keeps a sender's only when it came direct, and a
// repeater's when it passed a flood on to us). So a repeater that passes floods on to us is direct (0), whatever path
// its own latest advert took through the mesh (or none heard yet, hops -1): we hear it ourselves, and the plotted
// signal is that. Other nodes show how their latest packet came: one heard direct once but now through repeaters
// says its link to you comes and goes
std::vector<ins::QPoint> Dashboard::insightsQuality(uint32_t now) const
{
    std::vector<ins::QPoint> q;
    const std::string self = insightsSelf();
    for (const auto &kv : nodes) {
        const Node &n = kv.second;
        if (!n.rssiN || kv.first == self)
            continue; // no signal heard (nothing to place), or our own Meshtastic node
        const int64_t avg = n.rssiSum / (int64_t)n.rssiN; // rssiN > 0, int64 / positive: no overflow
        const int rssi = (int)std::max<int64_t>(-200, std::min<int64_t>(50, avg));
        if (!rssi)
            continue; // 0 means unknown to the chart
        ins::QPoint p;
        p.name = p.key = kv.first;
        p.rssi = rssi;
        p.snr4 = std::max(-160, std::min(160, n.lastSnr4)); // +-40 dB
        p.packets = n.heard24(now);
        p.hops = n.hops < 0 || n.relayed ? 0 : std::min(n.hops, 3);
        p.repeater = !isMt(kv.first) && isRepeater(kv.first);
        q.push_back(std::move(p));
    }
    std::sort(q.begin(), q.end(), [](const ins::QPoint &a, const ins::QPoint &b) {
        return a.packets != b.packets ? a.packets > b.packets : a.name < b.name;
    });
    if (q.size() > (size_t)ins::kQPoints)
        q.resize((size_t)ins::kQPoints);
    return q;
}

// ---- the Radio view's data ----

// Where the nodes are, round us. Our position: the one the MeshCore radio's adverts carry (its self info), else a GPS
// fix; none of either and the chart says so. The nodes: every contact (MeshCore, and Meshtastic nodes the model
// lists) that told us a position, heard in the last 24 hours, busiest first. Positions come over the air:
// anything off the Earth is left out here, and one implausibly far is the chart's to count and leave out (kRadarMaxKm).
// Signal and hops as the link-quality chart has them: a node we have a signal of our own from is heard direct
ins::Radar Dashboard::insightsRadar(uint32_t now) const
{
    ins::Radar r;
    int32_t la = 0, lo = 0;
    if (model.selfPosition(la, lo) || (model.gpsFix(la, lo) && (la || lo))) {
        if (la >= -90000000 && la <= 90000000 && lo >= -180000000 && lo <= 180000000) // a GPS fix is outside input too
            r.haveSelf = true, r.lat = la, r.lon = lo;
    }
    // our own Meshtastic node is in the model's list under its node number: not one of "the others"
    uint8_t selfKey[6] = {};
    const uint32_t mtSelf = model.meshtasticSelf();
    if (mtSelf)
        selfKey[0] = 'M', selfKey[1] = 'T', selfKey[2] = (uint8_t)(mtSelf >> 24), selfKey[3] = (uint8_t)(mtSelf >> 16),
        selfKey[4] = (uint8_t)(mtSelf >> 8), selfKey[5] = (uint8_t)mtSelf;
    const std::string self = insightsSelf();
    std::vector<ins::RadarNode> v;
    std::map<std::string, bool> seenName; // a name once (two contacts can share one)
    std::string selfName;                  // our own Meshtastic node's name in the list (it is no one "around")
    const size_t nc = std::min<size_t>(model.contactCount(), 10000);
    hx::Contact c;
    for (size_t i = 0; i < nc; i++) {
        if (!model.contactAt(i, c) || !c.hasPos || (!c.lat && !c.lon))
            continue;
        if (c.lat < -90000000 || c.lat > 90000000 || c.lon < -180000000 || c.lon > 180000000)
            continue;
        if (mtSelf && !memcmp(c.key, selfKey, 6)) {
            selfName.assign(c.name, strnlen(c.name, sizeof(c.name)));
            continue;
        }
        const std::string name(c.name, strnlen(c.name, sizeof(c.name)));
        if (name.empty() || name == self || seenName.count(name))
            continue;
        auto it = nodes.find(name);
        if (it == nodes.end())
            continue;
        const Node &n = it->second;
        const uint32_t h24 = n.heard24(now);
        if (!h24)
            continue; // not heard in 24 h: not "around" now
        seenName[name] = true;
        ins::RadarNode rn;
        rn.name = rn.key = name;
        rn.lat = c.lat, rn.lon = c.lon;
        const bool direct = n.rssiN > 0; // a signal of its own: heard straight (see insightsQuality)
        rn.hops = direct && (n.hops < 0 || n.relayed) ? 0 : n.hops < 0 ? -1 : std::min(n.hops, 3);
        rn.snr4 = direct && rn.hops == 0 ? std::max(-160, std::min(160, n.lastSnr4)) : 0;
        rn.repeater = c.type == hx::NodeType::Repeater;
        rn.packets = h24;
        v.push_back(std::move(rn));
    }
    std::sort(v.begin(), v.end(), [](const ins::RadarNode &a, const ins::RadarNode &b) {
        return a.packets != b.packets ? a.packets > b.packets : a.name < b.name;
    });
    // a few times what the chart draws: it leaves out (and counts) positions past kRadarMaxKm, and the ones it can place
    // must still fill it
    if (v.size() > (size_t)ins::kRadarNodes * 4)
        v.resize((size_t)ins::kRadarNodes * 4);
    // the rest of the nodes heard in 24 h (no position, or past that cap; ourselves aside) are counted, so the chart's
    // "N not shown" is all of them. Every node handed over is one of these, so the difference can't go below 0
    uint64_t heard = 0;
    for (const auto &kv : nodes)
        if (kv.first != self && (selfName.empty() || kv.first != selfName) && kv.second.heard24(now))
            heard++;
    r.extraNotShown = (uint32_t)std::min<uint64_t>(UINT32_MAX, heard > v.size() ? heard - v.size() : 0);
    r.nodes = std::move(v);
    return r;
}

// a packet type as the log and the radios name it, in plain words. Meshtastic's text is its own slice: it can't tell
// a channel message from a direct one here. Anything else keeps its own name (cut short: it may come from a damaged
// log line), so nothing is hidden
std::string Dashboard::mixName(const std::string &t, bool mt)
{
    static const std::pair<const char *, const char *> mc[] = {
        {"ADVERT", "Adverts"},          {"TEXT", "Direct messages"},   {"GROUP_TEXT", "Channel messages"},
        {"ACK", "Acks"},                {"PATH", "Path replies"},      {"TRACE", "Traces"},
        {"REQ", "Requests, replies"},   {"RESP", "Requests, replies"}, {"ANON_REQ", "Requests, replies"},
        {"GROUP_DATA", "Channel data"}, {"MULTIPART", "Other"},        {"CONTROL", "Other"},
        {"RAW", "Other"},               {"OTHER", "Other"}};
    static const std::pair<const char *, const char *> mtn[] = {
        {"TEXT", "Meshtastic text"}, {"POSITION", "Positions"},    {"TELEMETRY", "Telemetry"},
        {"NODEINFO", "Node info"},   {"ROUTING", "Routing"},       {"TRACEROUTE", "Traceroutes"}};
    if (mt) {
        for (const auto &m : mtn)
            if (t == m.first)
                return m.second;
    } else {
        for (const auto &m : mc)
            if (t == m.first)
                return m.second;
    }
    return ins::screenName(t, 24);
}

namespace
{
int clampInt(int64_t v) { return (int)std::max<int64_t>(INT_MIN / 2, std::min<int64_t>(INT_MAX / 2, v)); }
} // namespace

// The kinds of packets heard, both radios, over what the hour buckets really hold (up to 24 h: the log read back at
// start fills them), and three gauges, each from a number the radio really reports:
//  - Your transmit time and Time receiving: the share of the last hour (at least 10 minutes of readings) the MeshCore
//    radio spent sending, and receiving packets, from its own two counters (its radio stats, whole seconds; MeshCore's
//    companion sends both). The mark is your own average since the readings began: Hoptics' start, or the radio's
//    restart, a counter that jumped (another radio) or a gap in its stats, which start the readings again. Receive time counts packets only: noise and
//    signals it couldn't decode aren't in it, so it isn't how busy the channel is. No legal limit is drawn: the US
//    915 MHz band has no duty-cycle rule for this, and the radio doesn't tell us which band rules apply.
//  - Noise floor: the radio's latest reading against its median over the last 24 h (a reading every 5 minutes).
// (Packets an hour, against the usual hour, is what the traffic chart beside it shows.)
ins::Mix Dashboard::insightsMix(uint32_t now) const
{
    ins::Mix m;
    const uint32_t nowH = now / 3600;
    std::map<std::string, uint64_t> byName;
    uint64_t otherSum = 0, total = 0;
    uint32_t oldest = nowH + 1;
    for (int pr = 0; pr < 2; pr++) {
        uint64_t typed = 0, all = 0;
        for (int i = 0; i < 24; i++) {
            const uint32_t h = hourIdx[(size_t)i];
            if (h + 24 > nowH && h <= nowH && hourCount[(size_t)pr][(size_t)i]) {
                all += hourCount[(size_t)pr][(size_t)i];
                oldest = std::min(oldest, h);
            }
        }
        for (const auto &kv : types[(size_t)pr]) {
            const uint64_t n = sum24(kv.second, nowH);
            if (!n)
                continue;
            byName[mixName(kv.first, pr == MT)] += n;
            typed += n;
        }
        // kinds past the 40 the dashboard keeps a name for are still counted (as Other), so the total is honest
        if (all > typed)
            otherSum += all - typed;
        total += all;
    }
    if (auto it = byName.find("Other"); it != byName.end()) {
        otherSum += it->second;
        byName.erase(it);
    }
    std::vector<std::pair<std::string, uint64_t>> v(byName.begin(), byName.end());
    std::sort(v.begin(), v.end(), [](const auto &a, const auto &b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    const size_t room = (size_t)ins::kMixSlices - (otherSum ? 1 : 0);
    if (v.size() > room) { // the quietest go into Other, their packets kept
        const size_t keep = (size_t)ins::kMixSlices - 1;
        for (size_t i = keep; i < v.size(); i++)
            otherSum += v[i].second;
        v.resize(keep);
    }
    for (const auto &p : v)
        m.slices.push_back({p.first, clamp32(p.second)});
    if (otherSum)
        m.slices.push_back({"Other", clamp32(otherSum)});
    m.windowS = total && oldest <= nowH ? std::min<uint64_t>(86400, (uint64_t)now - (uint64_t)oldest * 3600) : 0;

    // 1. your transmit time, and (3., after the noise floor) time receiving: the same reckoning on each counter
    auto airGauge = [this](const char *label, uint32_t AirSample::*field, const char *missing) {
        ins::Gauge g;
        g.label = label, g.unit = "%";
        if (airSamples.size() >= 2) {
            const AirSample &a = airSamples.front(), &b = airSamples.back();
            const uint32_t dt = b.t - a.t;
            const bool known = a.*field != 0xFFFFFFFFu && b.*field != 0xFFFFFFFFu;
            if (dt >= 600 && known) {
                const double pct = (double)(b.*field - a.*field) / (dt * 10.0); // ms / (s * 1000) * 100
                g.value10 = clampInt(std::llround(pct * 10));
                g.have = true;
                // the average since the readings began (airFirst is the oldest reading, so this spans dt or more)
                const uint32_t dts = b.t - airFirst.t;
                const bool firstKnown = airFirst.*field != 0xFFFFFFFFu;
                const double avg = firstKnown && dts ? (double)(b.*field - airFirst.*field) / (dts * 10.0) : pct;
                g.mark10 = clampInt(std::llround(avg * 10));
                char t[80];
                snprintf(t, sizeof(t), "your average %.1f%%", g.mark10 / 10.0);
                g.markLabel = t;
                // short enough for one line: a crowded card gives each note one line, and a longer one was cut
                snprintf(t, sizeof(t), "last %u min, from the radio's counter", (unsigned)std::min<uint32_t>(60, dt / 60));
                g.note = t;
                // the scale: 0 to 5 %, doubled until it holds both
                int hi = 50;
                while (hi < 1000 && (hi < g.value10 || hi < g.mark10))
                    hi *= 2;
                g.lo10 = 0, g.hi10 = hi;
            } else if (dt >= 600) {
                g.note = missing;
            }
        }
        if (!g.have) {
            g.haveMark = false;
            if (g.note.empty())
                g.note = "needs 10 minutes of the radio's stats";
        }
        return g;
    };
    m.gauges.push_back(airGauge("Your transmit time", &AirSample::tx, "the radio's stats don't say"));
    // 2. noise floor
    {
        ins::Gauge g;
        g.label = "Noise floor", g.unit = " dBm";
        const int nf = model.stats().noiseFloor;
        if (nf) {
            g.have = true;
            g.value10 = nf * 10;
            int16_t tl[288];
            const int n = model.noiseTimeline(tl, 288);
            std::vector<int> r;
            for (int i = 0; i < n; i++)
                if (tl[i])
                    r.push_back(tl[i]);
            // the note compares with the usual only when there is one, and says only what the numbers show
            char t[80];
            if (r.size() >= 6) { // half an hour of readings or more
                std::nth_element(r.begin(), r.begin() + (std::ptrdiff_t)(r.size() / 2), r.end());
                const int usual = r[r.size() / 2];
                g.mark10 = usual * 10;
                snprintf(t, sizeof(t), "your usual %d", usual);
                g.markLabel = t;
                const int d = nf - usual;
                if (d >= 6)
                    snprintf(t, sizeof(t), "%d dB above your usual: something nearby may be noisy", d);
                else if (d <= -6)
                    snprintf(t, sizeof(t), "%d dB below your usual: quieter than usual", -d);
                else
                    snprintf(t, sizeof(t), "about your usual (lower is quieter)");
                g.note = t;
            } else {
                g.haveMark = false, g.mark10 = g.value10;
                g.markLabel = "usual: after 30 min";
                g.note = "lower is quieter";
            }
            g.lo10 = std::min(-1300, g.value10 - 50), g.hi10 = std::max(-700, g.value10 + 50);
            g.lo10 = std::min(g.lo10, g.mark10 - 50), g.hi10 = std::max(g.hi10, g.mark10 + 50);
        } else {
            g.haveMark = false, g.note = "no reading from the radio yet";
        }
        m.gauges.push_back(g);
    }
    // 3. time receiving (packets only)
    {
        ins::Gauge g = airGauge("Time receiving", &AirSample::rx, "this radio's firmware doesn't report it");
        if (g.have) { // what it counts says more here than where the number comes from
            const size_t at = g.note.find(", from");
            g.note = g.note.substr(0, at) + ", packets only";
        }
        m.gauges.push_back(g);
    }
    return m;
}

void Dashboard::insightsAirSample(uint32_t now, uint32_t airtimeTxMs, uint32_t airtimeRxMs)
{
    const AirSample in{now, airtimeTxMs, airtimeRxMs};
    // a counter that went back (the radio restarted), a clock that went back, or a gap of over 10 minutes (the clock
    // set forward, as when the time first comes from the network, or no readings for a while): start again, as the
    // old readings don't make one stretch of time with the new. A receive counter that stops or starts being reported
    // starts them again too. So does a counter that went up by more than the time that passed (a different radio
    // plugged in, or a bad frame): no radio sends or receives for longer than the clock ran, and a share over 100 %
    // would be nonsense. The counters are whole seconds, so a second of slack each way
    auto jumped = [&](uint32_t from, uint32_t to) {
        return (uint64_t)(to - from) > (uint64_t)(now - airSamples.back().t) * 1000 + 2000;
    };
    const bool restart = airSamples.empty() || in.tx < airSamples.back().tx || now < airSamples.back().t ||
                         now - airSamples.back().t > 600 ||
                         (in.rx == 0xFFFFFFFFu) != (airSamples.back().rx == 0xFFFFFFFFu) ||
                         (in.rx != 0xFFFFFFFFu && in.rx < airSamples.back().rx) ||
                         jumped(airSamples.back().tx, in.tx) ||
                         (in.rx != 0xFFFFFFFFu && jumped(airSamples.back().rx, in.rx));
    if (restart) {
        airSamples.clear();
        airFirst = in;
        airSamples.push_back(in);
        return;
    }
    if (now - airSamples.back().t < 60)
        return; // once a minute is plenty
    airSamples.push_back(in);
    while (airSamples.size() > 2 && airSamples.front().t + 3600 + 60 < now)
        airSamples.pop_front(); // the last hour (and the minute before it)
    while (airSamples.size() > 120)
        airSamples.pop_front();
}

// Packets per hour by how they reached us (both radios, counted as they arrive: add()), and the noise floor per hour
// (the average of that hour's 5-minute readings; the readings' times are counted back from now, 5 minutes apart, so
// a reading can land in the hour next to its own at an hour's edge)
ins::Traffic Dashboard::insightsTraffic(uint32_t now) const
{
    ins::Traffic t;
    const uint32_t nowH = now / 3600;
    for (uint32_t k = 0; k < 24; k++) {
        if (nowH < 23 - k)
            continue;
        const uint32_t hour = nowH - 23 + k;
        const size_t slot = hour % 24;
        if (hourIdx[slot] == hour) {
            t.direct[k] = hopCount[0][slot];
            t.one[k] = hopCount[1][slot];
            t.more[k] = hopCount[2][slot];
        }
    }
    int16_t tl[288];
    const int n = model.noiseTimeline(tl, 288);
    int64_t sum[24] = {};
    int cnt[24] = {};
    for (int i = 0; i < n; i++) {
        if (!tl[i])
            continue;
        const uint32_t back = (uint32_t)(n - 1 - i) * 300;
        if (back > now)
            continue;
        const uint32_t h = (now - back) / 3600;
        if (h > nowH || nowH - h > 23)
            continue;
        const size_t k = 23 - (nowH - h);
        sum[k] += tl[i], cnt[k]++;
    }
    for (int k = 0; k < 24; k++)
        if (cnt[k])
            t.noise[(size_t)k] = (int16_t)std::max<int64_t>(-200, std::min<int64_t>(0, sum[k] / cnt[k]));
    tm lt{};
    const time_t tt = (time_t)nowH * 3600 + 1800; // as insightsHeat: the local hour at the middle of this hour's bucket
    if (localtime_r(&tt, &lt))
        t.nowHour = std::max(0, std::min(23, lt.tm_hour));
    return t;
}

std::string Dashboard::insightsTrafficNote(const ins::Traffic &t, uint32_t now)
{
    uint64_t n = 0;
    int first = -1;
    for (int k = 0; k < 24; k++) {
        const uint64_t h = (uint64_t)t.direct[(size_t)k] + t.one[(size_t)k] + t.more[(size_t)k];
        if (h && first < 0)
            first = k;
        n += h;
    }
    char b[96];
    const uint32_t w = first < 0 ? 0 : (uint32_t)(23 - first) * 3600 + now % 3600; // the first hour's start to now
    if (!n)
        snprintf(b, sizeof(b), "nothing heard yet");
    // "with a known path": a direct-routed MeshCore packet doesn't say how many repeaters it came through, so it's
    // in Packet mix's total but not here (the two totals differ by those)
    else if (w < 3600)
        snprintf(b, sizeof(b), "%llu packets with a known path, last %u min", (unsigned long long)n, std::max<uint32_t>(1, w / 60));
    else
        snprintf(b, sizeof(b), "%llu packets with a known path, last %u h", (unsigned long long)n, (w + 1799) / 3600);
    return b;
}

// ---- the page ----

bool Dashboard::insightsLiveForTest() const
{
    for (lv_obj_t *o : {insFlow.obj(), insHeat.obj(), insQuality.obj(), insRadar.obj(), insTraffic.obj(), insMix.obj()})
        if (!o || lv_obj_get_screen(o) != scr || scr != lv_display_get_screen_active(disp))
            return false;
    return true;
}

namespace
{
const char *const kViewSub[2] = {
    "Flow and signal: since Hoptics started (with the log's last 24 h).  Activity: the last 24 h.",
    "Positions from adverts.  Traffic and packet mix: the last 24 h.  Gauges: the last hour."};
} // namespace

// the view shown: its charts' data built now, the other view's left alone (nothing is built for a view nobody sees)
void Dashboard::insView(int v)
{
    v = v ? 1 : 0;
    insViewNow = v;
    insLeave();
    for (int i = 0; i < 2; i++) {
        if (insViewObj[i])
            lv_obj_set_hidden(insViewObj[i], i != v);
        if (insViewBtn[i]) {
            if (i == v)
                lv_obj_add_state(insViewBtn[i], LV_STATE_CHECKED);
            else
                lv_obj_remove_state(insViewBtn[i], LV_STATE_CHECKED);
        }
    }
    insText(insSub, kViewSub[v]);
    if (page == P_INSIGHTS)
        renderInsights(true);
}

// The layout: see the top of this file. Both views are made at once (so a switch is instant and a layout rebuild
// makes both again); only the shown one is filled
void Dashboard::buildInsights()
{
    lv_obj_t *pg = pageObj[P_INSIGHTS];
    // a rebuilt layout: build() deletes the old screen only after this one is made. Each chart's create() below
    // first lets go of its old object, and a chart only forgets an object that is still its own, so that late delete
    // leaves the new charts alone (dash_test: a rebuild while on Insights)
    insAt = 0;
    for (auto &n : insNote)
        n = nullptr;
    insMark = nullptr;
    insViewObj[0] = insViewObj[1] = insViewBtn[0] = insViewBtn[1] = insSub = nullptr;
    if (!pg)
        return;
    const int P = P_INSIGHTS;

    for (int i = 0; i < 2; i++) { // each view: a see-through layer over the page, under the top row
        lv_obj_t *v = lv_obj_create(pg);
        lv_obj_remove_style_all(v);
        lv_obj_set_size(v, W, H);
        lv_obj_set_scrollable(v, false);
        lv_obj_set_clickable(v, false);
        insViewObj[i] = v;
    }
    // the top row (made after the views, so it sits over them): the title, the two views, what time each chart covers
    lv_obj_t *top = lv_obj_create(pg);
    lv_obj_remove_style_all(top);
    lv_obj_set_size(top, px(936), px(30));
    lv_obj_set_pos(top, px(12), px(46));
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, px(8), 0);
    lv_obj_set_scrollable(top, false);
    lv_obj_t *t = insLabel(top, fHead, TEXT, "Insights");
    lv_obj_set_style_pad_right(t, px(6), 0);
    insViewBtn[0] = button(top, "Mesh", TEXT, P, [this] { insView(0); });
    insViewBtn[1] = button(top, "Radio", TEXT, P, [this] { insView(1); });
    insSub = insLabel(top, fSmall, MUTED, "");
    lv_obj_set_style_pad_left(insSub, px(6), 0);
    lv_obj_set_flex_grow(insSub, 1);
    lv_obj_set_style_min_width(insSub, 0, 0);
    lv_label_set_long_mode(insSub, LV_LABEL_LONG_DOT);

    ins::Style st;
    st.small = fSmall, st.body = fBody, st.head = fHead;
    st.bg = BG, st.card = CARD, st.line = LINE, st.text = TEXT, st.muted = MUTED;
    st.cyan = CYAN, st.green = GREEN, st.blue = BLUE, st.violet = VIOLET, st.amber = AMBER, st.red = RED;
    if (paletteTheme() >= kThemePack) { // the heat map from the card's colour up to the theme's
        st.ramped = true;
        for (int k = 0; k < 8; k++)
            st.ramp[k] = lv_color_eq(CYAN, TEXT) ? lv_color_mix(TEXT, pal.card2, (uint8_t)(k * 36)) // E-paper: one ink, even steps
                         : k < 5 ? lv_color_mix(CYAN, pal.card2, (uint8_t)(k * 52)) : lv_color_mix(TEXT, CYAN, (uint8_t)((k - 5) * 60));
    }
    st.scale = std::max(1, px(1));

    // a card with its chart under the title, and a note in the room right of the title. A small screen's letters are
    // bigger for its size: the title is the short one there
    const int topU = 22; // the title's room
    auto chartIn = [&](int view, int x, int y, int w, int h, const char *title, const char *shortTitle, lv_color_t accent, int which,
                       auto &chart) {
        lv_obj_t *c = card(insViewObj[view], x, y, w, h, H < 900 ? shortTitle : title, accent);
        lv_obj_t *tl = lv_obj_get_child(c, 1), *nl = insNote[which] = insLabel(c, fSmall, MUTED, "");
        lv_obj_update_layout(tl);
        lv_label_set_long_mode(nl, LV_LABEL_LONG_DOT);
        lv_obj_set_width(nl, std::max(px(20), px(w - 16) - (int)lv_obj_get_width(tl) - px(10)));
        dashLines(nl);
        lv_obj_set_style_text_align(nl, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(nl, LV_ALIGN_TOP_RIGHT, 0, px(1));
        if (lv_obj_t *o = chart.create(c, px(w) - 2 * px(8), px(h) - 2 * px(8) - px(topU), st))
            lv_obj_set_pos(o, 0, px(topU));
    };
    chartIn(0, 12, 84, 936, 226, "RELAY FLOW: WHO REACHES YOU, AND THE REPEATER THAT CARRIED THEM (MESHCORE, SINCE START)",
            "RELAY FLOW: WHO REACHES YOU, SINCE START", CYAN, 0, insFlow);
    chartIn(0, 12, 320, 536, 208, "ACTIVITY, 24 H: PACKETS PER HOUR", "PACKETS PER HOUR, 24 H", AMBER, 1, insHeat);
    chartIn(0, 560, 320, 388, 208, "LINK QUALITY (SIGNAL SINCE START)", "LINK QUALITY", GREEN, 2, insQuality);
    chartIn(1, 12, 84, 420, 444, "WHERE THEY ARE (FROM THEIR ADVERTS)", "WHERE THEY ARE", CYAN, 3, insRadar);
    chartIn(1, 444, 84, 504, 194, "TRAFFIC, 24 H: HOW PACKETS REACHED YOU", "TRAFFIC, 24 H", BLUE, 4, insTraffic);
    chartIn(1, 444, 290, 504, 238, "PACKET MIX AND YOUR RADIO", "PACKET MIX", VIOLET, 5, insMix);
    // every chart opens the packets behind it: the part clicked, or stepped to with the keys (insKey()); all of them when it
    // has no parts
    const auto charts = insCharts();
    for (int i = 0; i < 6; i++)
        if (charts[(size_t)i])
            act(charts[(size_t)i], P, [this, i] {
                lv_indev_t *in = lv_indev_active(); // null: sent by the keys' OK, not a click
                insClick(i, in ? ptX : -1, in ? ptY : -1);
            });
    insIn = -1;
    insMark = lv_obj_create(pg); // round the part the keys are on
    lv_obj_remove_style_all(insMark);
    lv_obj_set_style_border_width(insMark, std::max(2, px(2)), 0);
    lv_obj_set_style_border_color(insMark, TEXT, 0);
    lv_obj_set_style_radius(insMark, px(4), 0);
    lv_obj_set_clickable(insMark, false);
    lv_obj_set_hidden(insMark, true);
    insView(insViewNow); // the view shown before a rebuild stays shown
}

void Dashboard::renderInsights(bool force)
{
    if (insIn >= 0)
        insMove(0, 0); // its data may have moved the part under the mark
    const uint32_t t = lv_tick_get();
    if (!force && (int32_t)(t - insAt) < 5000) // signed: right across the tick counter's wrap
        return;
    insAt = t;
    const uint32_t now = (uint32_t)time(nullptr);
    char b[96];

    if (insViewNow == 1) {
        if (insRadar.obj()) {
            const ins::Radar r = insightsRadar(now);
            if (!r.haveSelf)
                snprintf(b, sizeof(b), "your position isn't set");
            else
                snprintf(b, sizeof(b), "heard in 24 h, with a position");
            insText(insNote[3], b);
            insRadar.set(r);
        }
        if (insTraffic.obj()) {
            const ins::Traffic tr = insightsTraffic(now);
            insText(insNote[4], insightsTrafficNote(tr, now).c_str());
            insTraffic.set(tr);
        }
        if (insMix.obj()) {
            const ins::Mix m = insightsMix(now);
            uint64_t n = 0;
            for (const auto &sl : m.slices)
                n += sl.packets;
            if (n && m.windowS < 3600)
                snprintf(b, sizeof(b), "%llu packets, last %u min", (unsigned long long)n, (unsigned)std::max<uint64_t>(1, m.windowS / 60));
            else if (n)
                snprintf(b, sizeof(b), "%llu packets, last %u h", (unsigned long long)n, (unsigned)((m.windowS + 1799) / 3600));
            else
                snprintf(b, sizeof(b), "nothing heard yet");
            insText(insNote[5], b);
            insMix.set(m);
        }
        return;
    }

    if (!insFlow.obj() && !insHeat.obj() && !insQuality.obj())
        return;
    const ins::Flow f = insightsFlow(&insFlowKeys);
    insFlowData = f;
    uint64_t total = 0;
    for (const auto &l : f.links)
        total += l.packets;
    size_t senders = 0; // as the flow counts them: MeshCore nodes with a packet heard direct or through a repeater
    for (const auto &kv : nodes)
        senders += !isMt(kv.first) && (kv.second.direct || std::any_of(kv.second.via.begin(), kv.second.via.end(),
                                                                        [](const auto &v) { return v.second != 0; }));
    if (total)
        snprintf(b, sizeof(b), "%llu packets from %zu node%s", (unsigned long long)total, senders, senders == 1 ? "" : "s");
    else
        snprintf(b, sizeof(b), "no MeshCore packets yet");
    insText(insNote[0], b);
    if (insFlow.obj())
        insFlow.set(f);

    const ins::Heat h = insightsHeat(now);
    if (h.rows.empty())
        snprintf(b, sizeof(b), "nothing heard yet");
    else
        snprintf(b, sizeof(b), "the busiest %zu, %s = busier", h.rows.size(), pal.light ? "darker" : "lighter");
    insText(insNote[1], b);
    if (insHeat.obj())
        insHeat.set(h);

    const std::vector<ins::QPoint> q = insightsQuality(now);
    if (q.empty())
        snprintf(b, sizeof(b), "no signals yet");
    else
        snprintf(b, sizeof(b), "%zu node%s", q.size(), q.size() == 1 ? "" : "s");
    insText(insNote[2], b);
    // the link bands follow the MeshCore radio's spreading factor (a higher SF hears weaker signals); one the radio
    // hasn't reported (0) or out of LoRa's range leaves the chart on its default (SF7)
    const int sf = model.radio().sf;
    if (sf >= 5 && sf <= 12)
        insQuality.setSf(sf);
    if (insQuality.obj())
        insQuality.set(q);
}

// ---- the keys inside a chart ----

std::array<lv_obj_t *, 6> Dashboard::insCharts() const
{
    return {insFlow.obj(), insHeat.obj(), insQuality.obj(), insRadar.obj(), insTraffic.obj(), insMix.obj()};
}

std::vector<Dashboard::InsPart> Dashboard::insParts(int which) const
{
    std::vector<InsPart> v;
    lv_obj_t *o = which >= 0 && which < 6 ? insCharts()[(size_t)which] : nullptr;
    if (!o)
        return v;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int d = std::max(2, px(3));
    std::vector<int> n; // how many points each piece has
    for (int y = a.y1 + d / 2; y <= a.y2; y += d)
        for (int x = a.x1 + d / 2; x <= a.x2; x += d) {
            const ins::Pick p = insightsPickForTest(which, x, y);
            if (p.kind == ins::Pick::NONE)
                continue;
            size_t i = 0; // the same part's piece this point touches
            for (; i < v.size(); i++)
                if (samePart(v[i].p, p) && x >= v[i].box.x1 - 2 * d && x <= v[i].box.x2 + 2 * d && y <= v[i].box.y2 + 2 * d)
                    break;
            if (i == v.size())
                v.push_back({p, {x, y, x, y}, x, y}), n.push_back(0);
            lv_area_t &b = v[i].box;
            b.x1 = std::min(b.x1, x), b.x2 = std::max(b.x2, x), b.y2 = std::max(b.y2, y);
            n[i]++;
            if (std::abs(x - (b.x1 + b.x2) / 2) + std::abs(y - (b.y1 + b.y2) / 2) < std::abs(v[i].x - (b.x1 + b.x2) / 2) + std::abs(v[i].y - (b.y1 + b.y2) / 2))
                v[i].x = x, v[i].y = y;
        }
    // a part in two pieces (a slice of the ring, and its line in the list): the wide, box-like one stands for it
    auto full = [&](size_t i) { return (double)n[i] * d * d / (v[i].box.y2 - v[i].box.y1 + d); };
    std::vector<InsPart> r;
    for (size_t i = 0; i < v.size(); i++) {
        bool best = true;
        for (size_t k = 0; k < v.size() && best; k++)
            best = k == i || !samePart(v[i].p, v[k].p) || full(i) > full(k) || (full(i) == full(k) && i < k);
        if (best)
            r.push_back(v[i]);
    }
    for (InsPart &p : r)
        p.box = {p.box.x1 - d, p.box.y1 - d, p.box.x2 + d, p.box.y2 + d};
    return r;
}

// to the next part that way (0, 0: the same one, where it is now)
void Dashboard::insMove(int dx, int dy)
{
    const auto v = insParts(insIn);
    if (v.empty())
        return insLeave();
    int at = -1;
    size_t near = 0; // gone: the one now nearest to where it was
    auto off = [&](const InsPart &p) { return std::labs((long)p.x - insPart.x) + std::labs((long)p.y - insPart.y); };
    for (size_t i = 0; i < v.size(); i++) {
        if (samePart(v[i].p, insPart.p))
            at = (int)i;
        if (off(v[i]) < off(v[near]))
            near = i;
    }
    insPart = v[at >= 0 ? (size_t)at : near];
    if (dx || dy) {
        std::vector<lv_area_t> boxes;
        for (const InsPart &p : v)
            boxes.push_back(p.box);
        if (const int to = towards(boxes, insPart.box, dx, dy); to >= 0)
            insPart = v[(size_t)to];
    }
    lv_obj_set_pos(insMark, insPart.box.x1, insPart.box.y1);
    lv_obj_set_size(insMark, lv_area_get_width(&insPart.box), lv_area_get_height(&insPart.box));
    lv_obj_set_hidden(insMark, false);
    insText(insSub, "Arrows pick a part, OK opens its packets, ESC lets go.");
}

void Dashboard::insLeave()
{
    if (insIn < 0)
        return;
    insIn = -1;
    lv_obj_set_hidden(insMark, true);
    insText(insSub, kViewSub[insViewNow]);
}

bool Dashboard::insKey(Key k)
{
    const auto charts = insCharts();
    if (insIn >= 0 && (!focused || focused != charts[(size_t)insIn])) // the highlight went elsewhere: so do the keys
        insLeave();
    if (insIn < 0) {
        const auto it = std::find(charts.begin(), charts.end(), focused);
        if (k != K_OK || !focused || it == charts.end() || insParts((int)(it - charts.begin())).empty())
            return false; // (nothing in it to step over: OK opens the page as it does anywhere)
        insIn = (int)(it - charts.begin()), insPart = InsPart();
        insMove(0, 0);
        return true;
    }
    switch (k) {
    case K_LEFT: insMove(-1, 0); return true;
    case K_RIGHT: insMove(1, 0); return true;
    case K_UP: insMove(0, -1); return true;
    case K_DOWN: insMove(0, 1); return true;
    case K_OK: {
        const int which = insIn;
        insMove(0, 0);
        insClick(which, insPart.x, insPart.y);
        return true;
    }
    case K_BACK: insLeave(); return true;
    default: return false;
    }
}

// ---- a click on a chart: the packets behind the part clicked ----

ins::Pick Dashboard::insightsPickForTest(int which, int x, int y) const
{
    switch (which) {
    case 0: return insFlow.pick(x, y);
    case 1: return insHeat.pick(x, y);
    case 2: return insQuality.pick(x, y);
    case 3: return insRadar.pick(x, y);
    case 4: return insTraffic.pick(x, y);
    case 5: return insMix.pick(x, y);
    default: return ins::Pick();
    }
}

void Dashboard::insClick(int which, int x, int y)
{
    const ins::Pick p = x < 0 || y < 0 ? ins::Pick() : insightsPickForTest(which, x, y);
    PkFilter f;
    // a column of 24 hours ([23] = this one, as the charts have them): that hour's span
    const uint32_t nowH = (uint32_t)time(nullptr) / 3600;
    auto hourSpan = [&](int k) {
        if (k >= 0 && k <= 23 && nowH >= (uint32_t)(23 - k)) {
            f.t0 = (nowH - (uint32_t)(23 - k)) * 3600;
            f.t1 = f.t0 + 3600;
        }
    };
    switch (which) {
    case 0: // the flow: MeshCore, a sender (or the busiest's Others), a carrier (or Other repeaters, or Direct)
        f.proto = MC;
        if (p.kind == ins::Pick::SENDER && p.index >= 0 && (size_t)p.index < insFlowKeys.size()) {
            f.node = insFlowKeys[(size_t)p.index];
            if (f.node.empty()) // Others: every sender but the ones the chart names
                for (const std::string &k : insFlowKeys)
                    if (!k.empty())
                        f.nodeNot.push_back(k);
        } else if (p.kind == ins::Pick::CARRIER && p.index >= 0 && (size_t)p.index < insFlowData.carriers.size()) {
            f.carrier = insFlowData.carriers[(size_t)p.index];
            if (f.carrier == "Other repeaters")
                for (const std::string &c : insFlowData.carriers)
                    if (c != "Other repeaters" && c != "Direct")
                        f.carrierNot.push_back(c);
        }
        break;
    case 1: // activity: a node, and the hour when a cell
        if (p.kind == ins::Pick::ROW || p.kind == ins::Pick::CELL)
            f.node = p.key;
        if (p.kind == ins::Pick::CELL)
            hourSpan(p.hour);
        break;
    case 2: // link quality, the radar: a node
    case 3:
        if (p.kind == ins::Pick::NODE)
            f.node = p.key;
        break;
    case 4: // traffic: the hour, and how its packets came when a layer
        if (p.kind == ins::Pick::HOUR) {
            hourSpan(p.hour);
            f.hops = p.layer;
            if (f.hops < 0)
                f.hops = -2;
        }
        break;
    case 5: // the mix: a kind (Other: none of the named ones)
        if (p.kind == ins::Pick::SLICE) {
            f.kind = p.key;
            if (f.kind == "Other")
                for (const ins::MixSlice &sl : insMix.shown().slices) // as drawn: set() may have merged some
                    if (sl.name != "Other")
                        f.kindNot.push_back(sl.name);
        }
        break;
    default: return;
    }
    openPackets(f);
}

} // namespace hz
