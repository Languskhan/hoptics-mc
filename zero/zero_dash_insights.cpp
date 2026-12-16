// Hoptics Zero: the TV dashboard's Insights page. Three charts (zero_ins_*.cpp) fed from what the dashboard already
// keeps per node: how each MeshCore node reaches us (direct, or the repeater each flood came through last), its packets
// per hour for the last 24 hours, and its signal. Everything here comes from the air, so every number is treated as
// hostile: sums are made in 64 bits and clamped, lists are cut to what the charts draw, nothing indexes past an array.
// MIT licence, see LICENSE.
#include "zero_dash.h"
#include "zero_model.h"
#include <algorithm>
#include <cctype>
#include <climits>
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
const lv_color_t BG = lv_color_hex(0x0A0F14), CARD = lv_color_hex(0x131B24), LINE = lv_color_hex(0x243141),
                 TEXT = lv_color_hex(0xE6EDF3), MUTED = lv_color_hex(0x8695A5), DIM = lv_color_hex(0x55636F),
                 CYAN = lv_color_hex(0x22D3EE), GREEN = lv_color_hex(0x34D399), AMBER = lv_color_hex(0xFBBF24),
                 RED = lv_color_hex(0xF87171), BLUE = lv_color_hex(0x60A5FA), VIOLET = lv_color_hex(0xA78BFA);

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
    if (l && strcmp(lv_label_get_text(l), t) != 0)
        lv_label_set_text(l, t);
}

uint32_t clamp32(uint64_t v) { return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v; }

bool isMt(const std::string &key) { return key.rfind("MT ", 0) == 0; }

// the labels the flow makes itself ("Direct", "Others", "Other repeaters", "Hash ab", "YOU"): a node or repeater that
// names itself like one of these (names come over the air) is shown so it can't pass for one. Compared on the letters
// and digits alone, any case: the chart drops control characters, spaces at the ends and anything its font can't
// draw, so "Direct\x07" or " Direct" would otherwise show as "Direct"
bool flowWord(const std::string &n)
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
} // namespace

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
// hops it was heard through (zero_dash.cpp add()); floods through a ninth aren't counted, so the flow never overstates.
ins::Flow Dashboard::insightsFlow() const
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
        r.name = p.first->first;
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
        p.name = kv.first;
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

// ---- the page ----

bool Dashboard::insightsLiveForTest() const
{
    for (lv_obj_t *o : {insFlow.obj(), insHeat.obj(), insQuality.obj()})
        if (!o || lv_obj_get_screen(o) != scr || scr != lv_display_get_screen_active(disp))
            return false;
    return true;
}

// Layout (960x540 design units): the title row as on Nodes, then the relay flow across the full width (a Sankey reads
// left to right and needs the width for its ribbons and the names at both ends), and under it the heat map (24 columns:
// wide) beside the link-quality scatter. All three show at once: a TV across a room is glanced at, not clicked through.
void Dashboard::buildInsights()
{
    lv_obj_t *pg = pageObj[P_INSIGHTS];
    // a rebuilt layout: build() deletes the old screen only after this one is made. Each chart's create() below
    // first lets go of its old object, and a chart only forgets an object that is still its own, so that late delete
    // leaves the new charts alone (dash_test: a rebuild while on Insights)
    insAt = 0;
    for (auto &n : insNote)
        n = nullptr;
    if (!pg)
        return;

    lv_obj_t *t = insLabel(pg, fHead, TEXT, "Insights");
    lv_obj_set_pos(t, px(14), px(48));
    lv_obj_t *sub = insLabel(pg, fBody, MUTED,
                             "Updated every 5 s.  Flow and signal: since Hoptics started (with the log's last 24 h).  "
                             "Activity: the last 24 h.");
    lv_obj_align_to(sub, t, LV_ALIGN_OUT_RIGHT_MID, px(12), px(2));
    lv_obj_set_width(sub, px(780));
    lv_label_set_long_mode(sub, LV_LABEL_LONG_DOT);

    ins::Style st;
    st.small = fSmall, st.body = fBody, st.head = fHead;
    st.bg = BG, st.card = CARD, st.line = LINE, st.text = TEXT, st.muted = MUTED;
    st.cyan = CYAN, st.green = GREEN, st.blue = BLUE, st.violet = VIOLET, st.amber = AMBER, st.red = RED;
    st.scale = std::max(1, px(1));

    // a card with its chart under the title, and a note on the right of the title
    auto place = [&](int x, int y, int w, int h, const char *title, lv_color_t accent, int which) -> lv_obj_t * {
        lv_obj_t *c = card(pg, x, y, w, h, title, accent);
        insNote[which] = insLabel(c, fSmall, DIM, "");
        lv_obj_align(insNote[which], LV_ALIGN_TOP_RIGHT, 0, px(1));
        return c;
    };
    const int top = 22; // the title's room
    auto fit = [&](lv_obj_t *o) {
        if (o)
            lv_obj_set_pos(o, 0, px(top));
    };
    lv_obj_t *c1 = place(12, 84, 936, 226, "RELAY FLOW: WHO REACHES YOU, AND THE REPEATER THAT CARRIED THEM (MESHCORE, SINCE START)",
                         CYAN, 0);
    fit(insFlow.create(c1, px(936) - 2 * px(8), px(226) - 2 * px(8) - px(top), st));
    lv_obj_t *c2 = place(12, 320, 536, 208, "ACTIVITY, 24 H: PACKETS PER HOUR", AMBER, 1);
    fit(insHeat.create(c2, px(536) - 2 * px(8), px(208) - 2 * px(8) - px(top), st));
    lv_obj_t *c3 = place(560, 320, 388, 208, "LINK QUALITY (SIGNAL SINCE START)", GREEN, 2);
    fit(insQuality.create(c3, px(388) - 2 * px(8), px(208) - 2 * px(8) - px(top), st));
}

void Dashboard::renderInsights(bool force)
{
    if (!insFlow.obj() && !insHeat.obj() && !insQuality.obj())
        return;
    const uint32_t t = lv_tick_get();
    if (!force && (int32_t)(t - insAt) < 5000) // signed: right across the tick counter's wrap
        return;
    insAt = t;
    const uint32_t now = (uint32_t)time(nullptr);
    char b[96];

    const ins::Flow f = insightsFlow();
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
        snprintf(b, sizeof(b), "the busiest %zu, lighter = busier", h.rows.size());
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

} // namespace hz
