// Hoptics Zero: the packets behind the TV's charts. A store of every packet of the last 24 hours (the log read back
// at start, then each one as it's heard), and the Packets page: a list filtered to what was clicked (a node, a
// repeater, an hour, a kind, how they came), each packet opened down to its fields, its path hop by hop and, for the
// packets heard since Hoptics started, the bytes as they came off the air with MeshCore's header taken apart.
// Everything here is outside input (names over the air, bytes from the radio, lines from a log file): every read is
// bounds-checked, every name cleaned before it reaches the screen. MIT licence, see LICENSE.
#include "zero_dash.h"
#include "zero_model.h"
#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace hz
{

namespace
{
// the dashboard's palette (as in the other zero_dash files)
const lv_color_t TEXT = lv_color_hex(0xE6EDF3), MUTED = lv_color_hex(0x8695A5), CYAN = lv_color_hex(0x22D3EE),
                 GREEN = lv_color_hex(0x34D399), VIOLET = lv_color_hex(0xA78BFA);

lv_obj_t *pkLabel(lv_obj_t *parent, const lv_font_t *f, lv_color_t c, const char *t)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, t);
    return l;
}

void pkText(lv_obj_t *l, const std::string &t) // only when it changed; what the font can't draw never shows as a box
{
    if (!l)
        return;
    const std::string v = ins::tvText(t.c_str(), lv_obj_get_style_text_font(l, LV_PART_MAIN));
    if (strcmp(lv_label_get_text(l), v.c_str()) != 0)
        lv_label_set_text(l, v.c_str());
}

void shown(lv_obj_t *o, bool on)
{
    if (!o)
        return;
    if (on)
        lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

std::string hex(const uint8_t *b, size_t n, const char *sep = "")
{
    std::string o;
    char t[4];
    for (size_t i = 0; i < n; i++) {
        snprintf(t, sizeof t, "%02x", b[i]);
        if (i && *sep)
            o += sep;
        o += t;
    }
    return o;
}

std::string clock(uint32_t t, bool date)
{
    tm g{};
    const time_t tt = t;
    char b[32];
    if (!localtime_r(&tt, &g) || !strftime(b, sizeof b, date ? "%b %d  %H:%M:%S" : "%H:%M:%S", &g))
        return "?";
    return b;
}

std::string hm(uint32_t t)
{
    tm g{};
    const time_t tt = t;
    char b[16];
    if (!localtime_r(&tt, &g) || !strftime(b, sizeof b, "%H:%M", &g))
        return "?";
    return b;
}

const char *hopWords(int h)
{
    return h < 0 ? "path not known" : h == 0 ? "direct" : h == 1 ? "1 repeater" : "2+ repeaters";
}
} // namespace

// ---- the store ----

void Dashboard::remember(Pk &&p)
{
    const uint32_t now = (uint32_t)time(nullptr);
    if (p.t + 86400 <= now || p.t > now + 3600)
        return; // older than a day, or dated well past the clock (a damaged line): kept out, as add() keeps them out
    p.seq = pkSeq++;
    if (p.raw.size() > 256)
        p.raw.resize(256); // a LoRa packet is at most 255 bytes
    pkStore.push_back(std::move(p));
    // oldest first: what has aged past a day, and whatever is past the cap, goes from the front (a seq is never reused,
    // so the page's list finds a packet gone rather than another one in its place)
    while (!pkStore.empty() && (pkStore.size() > kPkMax || pkStore.front().t + 86400 <= now))
        pkStore.pop_front();
}

const Dashboard::Pk *Dashboard::packetBySeq(uint64_t seq) const
{
    if (pkStore.empty() || seq < pkStore.front().seq)
        return nullptr;
    const uint64_t i = seq - pkStore.front().seq; // seqs are consecutive from the front (only the front is removed)
    return i < pkStore.size() ? &pkStore[(size_t)i] : nullptr;
}

// the last hop as the flow names it: the one repeater with that hash, by its name; its hash when none (or several)
// has it, when it names the sender itself, or when it looks like one of the flow's own labels. "Direct": heard
// straight from the sender. "": no last hop (a routed packet, Meshtastic)
std::string Dashboard::carrierLabel(const Pk &p, std::map<std::string, std::string> &labels) const
{
    if (p.mt)
        return std::string();
    if (p.hops == 0)
        return "Direct";
    if (p.lastHop.empty() || p.hops < 0)
        return std::string();
    auto it = labels.find(p.lastHop);
    if (it == labels.end()) {
        if (labels.size() > 4096)
            labels.clear(); // a hostile spread of hashes: looked up again rather than kept without end
        it = labels.emplace(p.lastHop, repeaterName(p.lastHop)).first;
    }
    const std::string &who = it->second;
    return who.empty() || who == p.key || flowWord(who) ? "Hash " + p.lastHop : who;
}

bool Dashboard::pkMatch(const Pk &p, const PkFilter &f, std::map<std::string, std::string> &labels) const
{
    if (f.proto >= 0 && (f.proto == MT) != p.mt)
        return false;
    if (f.t0 && p.t < f.t0)
        return false;
    if (f.t1 && p.t >= f.t1)
        return false;
    if (f.hops != -2 && (p.hops < 0 ? -1 : std::min(p.hops, 2)) != f.hops)
        return false;
    if (!f.kind.empty()) {
        const std::string k = mixName(p.type, p.mt);
        if (f.kind == "Other" && !f.kindNot.empty()) {
            if (std::find(f.kindNot.begin(), f.kindNot.end(), k) != f.kindNot.end())
                return false;
        } else if (k != f.kind) {
            return false;
        }
    }
    std::string carrier;
    bool carrierKnown = false;
    auto carrierOf = [&]() -> const std::string & {
        if (!carrierKnown)
            carrier = carrierLabel(p, labels), carrierKnown = true;
        return carrier;
    };
    if (!f.carrier.empty()) {
        const std::string &c = carrierOf();
        if (f.carrier == "Other repeaters") {
            if (c.empty() || c == "Direct" || std::find(f.carrierNot.begin(), f.carrierNot.end(), c) != f.carrierNot.end())
                return false;
        } else if (c != f.carrier) {
            return false;
        }
    }
    if (!f.node.empty()) {
        // its own packets, and the floods it carried to us last (a repeater: the Activity chart counts both)
        if (p.key != f.node) {
            if (p.mt || p.lastHop.empty() || p.hops <= 0)
                return false;
            auto it = labels.find(p.lastHop);
            if (it == labels.end()) {
                if (labels.size() > 4096)
                    labels.clear();
                it = labels.emplace(p.lastHop, repeaterName(p.lastHop)).first;
            }
            if (it->second != f.node)
                return false;
        }
    } else if (!f.nodeNot.empty()) {
        if (std::find(f.nodeNot.begin(), f.nodeNot.end(), p.key) != f.nodeNot.end())
            return false;
    }
    return true;
}

std::vector<const Dashboard::Pk *> Dashboard::packetsMatching(const PkFilter &f, size_t max) const
{
    std::vector<const Pk *> v;
    std::map<std::string, std::string> labels; // last-hop hash -> its repeater's name, looked up once per hash
    for (auto it = pkStore.rbegin(); it != pkStore.rend() && v.size() < max; ++it)
        if (pkMatch(*it, f, labels))
            v.push_back(&*it);
    return v;
}

std::string Dashboard::filterTitle(const PkFilter &f) const
{
    std::string t;
    auto part = [&](const std::string &s) {
        if (!t.empty())
            t += "  \xE2\x80\xA2  "; // a bullet: the TV fonts have it
        t += s;
    };
    if (!f.node.empty())
        part((isRepeater(f.node) ? "from or through " : "from ") + ins::screenName(f.node, 40));
    else if (!f.nodeNot.empty())
        part("from the quieter nodes");
    if (f.carrier == "Direct")
        part("heard direct");
    else if (f.carrier == "Other repeaters")
        part("through the quieter repeaters");
    else if (!f.carrier.empty())
        part("last hop " + ins::screenName(f.carrier, 40));
    if (f.t0 && f.t1)
        part(hm(f.t0) + "-" + hm(f.t1));
    if (!f.kind.empty())
        part(f.kind == "Other" ? std::string("other kinds") : ins::screenName(f.kind, 30));
    if (f.hops != -2)
        part(hopWords(f.hops));
    if (f.proto == MC && f.node.empty())
        part("MeshCore");
    else if (f.proto == MT && f.node.empty())
        part("Meshtastic");
    return t.empty() ? std::string("every packet") : t;
}

// ---- a packet's bytes ----

std::vector<std::pair<std::string, std::string>> Dashboard::decodeRaw(const uint8_t *b, size_t n)
{
    std::vector<std::pair<std::string, std::string>> o;
    if (!b || !n)
        return o;
    n = std::min<size_t>(n, 256);
    char t[160];
    size_t i = 0;
    const uint8_t hdr = b[i++];
    const unsigned route = hdr & 3, type = (hdr >> 2) & 0x0F, ver = hdr >> 6;
    static const char *const kRoute[4] = {"flood, with transport codes", "flood", "direct (routed)",
                                          "direct, with transport codes"};
    static const char *const kType[16] = {"REQ", "RESP", "TEXT", "ACK", "ADVERT", "GROUP_TEXT", "GROUP_DATA", "ANON_REQ",
                                          "PATH", "TRACE", "MULTIPART", "CONTROL", "type 12", "type 13", "type 14", "RAW"};
    snprintf(t, sizeof t, "0x%02x: %s, %s, version %u", hdr, kRoute[route], kType[type], ver + 1);
    o.push_back({"Header", t});
    if (route == 0 || route == 3) {
        if (n - i < 4) {
            o.push_back({"Transport", "cut short"});
            return o;
        }
        snprintf(t, sizeof t, "%02x%02x  %02x%02x", b[i], b[i + 1], b[i + 2], b[i + 3]);
        o.push_back({"Transport", t});
        i += 4;
    }
    if (i >= n) {
        o.push_back({"Path", "cut short"});
        return o;
    }
    const uint8_t pl = b[i++];
    const unsigned hs = (pl >> 6) + 1, hc = pl & 63;
    if (hs == 4) {
        snprintf(t, sizeof t, "0x%02x: not a valid path length", pl);
        o.push_back({"Path", t});
        return o;
    }
    const size_t pathBytes = (size_t)hc * hs;
    if (type == 9) { // TRACE: the path is the SNR each hop heard it with, a quarter dB a byte
        snprintf(t, sizeof t, "%u SNR reading%s so far", hc, hc == 1 ? "" : "s");
        o.push_back({"Trace", t});
    } else if (!hc) {
        o.push_back({"Path", "none (heard straight from the sender)"});
    } else {
        snprintf(t, sizeof t, "%u hop%s, %u-byte hashes", hc, hc == 1 ? "" : "s", hs);
        o.push_back({"Path", t});
    }
    if (pathBytes > n - i) {
        o.push_back({"Path bytes", "cut short"});
        return o;
    }
    if (pathBytes) {
        std::string ph;
        for (size_t k = 0; k < pathBytes; k += hs) {
            if (!ph.empty())
                ph += type == 9 ? "  " : " > ";
            if (type == 9) {
                snprintf(t, sizeof t, "%.2f dB", (int8_t)b[i + k] / 4.0);
                ph += t;
            } else {
                ph += hex(b + i + k, hs);
            }
        }
        o.push_back({type == 9 ? "SNRs" : "Hops", ph});
    }
    i += pathBytes;
    const uint8_t *pay = b + i;
    const size_t pn = n - i;
    snprintf(t, sizeof t, "%zu byte%s", pn, pn == 1 ? "" : "s");
    o.push_back({"Payload", t});
    switch (type) {
    case 4: { // advert: key 32, time 4, signature 64, then flags and what they say is there
        if (pn < 32 + 4 + 64 + 1) {
            o.push_back({"Advert", "cut short"});
            break;
        }
        o.push_back({"Sender key", hex(pay, 8) + "..."});
        const uint32_t at = (uint32_t)pay[32] | (uint32_t)pay[33] << 8 | (uint32_t)pay[34] << 16 | (uint32_t)pay[35] << 24;
        o.push_back({"Advert time", at ? clock(at, true) : std::string("not set")});
        o.push_back({"Signature", hex(pay + 36, 6) + "... (64 bytes)"});
        size_t k = 100;
        const uint8_t fl = pay[k++];
        static const char *const kKind[5] = {"none", "chat", "repeater", "room server", "sensor"};
        std::string fs = (fl & 15) < 5 ? kKind[fl & 15] : "type " + std::to_string(fl & 15);
        if (fl & 0x10)
            fs += ", position";
        if (fl & 0x20)
            fs += ", feature 1";
        if (fl & 0x40)
            fs += ", feature 2";
        if (fl & 0x80)
            fs += ", name";
        snprintf(t, sizeof t, "0x%02x: ", fl);
        o.push_back({"Flags", t + fs});
        if (fl & 0x10) {
            if (pn - k < 8) {
                o.push_back({"Position", "cut short"});
                break;
            }
            const int32_t la = (int32_t)((uint32_t)pay[k] | (uint32_t)pay[k + 1] << 8 | (uint32_t)pay[k + 2] << 16 | (uint32_t)pay[k + 3] << 24);
            const int32_t lo = (int32_t)((uint32_t)pay[k + 4] | (uint32_t)pay[k + 5] << 8 | (uint32_t)pay[k + 6] << 16 | (uint32_t)pay[k + 7] << 24);
            snprintf(t, sizeof t, "%.5f, %.5f", la / 1e6, lo / 1e6);
            o.push_back({"Position", t});
            k += 8;
        }
        for (int bit : {0x20, 0x40})
            if (fl & bit)
                k = std::min(pn, k + 2);
        if ((fl & 0x80) && k < pn)
            o.push_back({"Name", ins::screenName(std::string((const char *)pay + k, std::min<size_t>(pn - k, 32)), 40)});
        break;
    }
    case 0: case 1: case 2: case 8: // REQ, RESP, TEXT, PATH: to and from (a byte of each one's key), a MAC, sealed
        if (pn < 4) {
            o.push_back({"To / from", "cut short"});
            break;
        }
        snprintf(t, sizeof t, "to %02x, from %02x", pay[0], pay[1]);
        o.push_back({"To / from", t});
        snprintf(t, sizeof t, "%zu bytes, encrypted (MAC %02x%02x)", pn - 4, pay[2], pay[3]);
        o.push_back({"Sealed", t});
        break;
    case 7: // ANON_REQ: to, the sender's whole key, a MAC, sealed
        if (pn < 1 + 32 + 2) {
            o.push_back({"Request", "cut short"});
            break;
        }
        snprintf(t, sizeof t, "to %02x, from key %s...", pay[0], hex(pay + 1, 6).c_str());
        o.push_back({"To / from", t});
        snprintf(t, sizeof t, "%zu bytes, encrypted", pn - 35);
        o.push_back({"Sealed", t});
        break;
    case 5: case 6: // GROUP_TEXT, GROUP_DATA: the channel (a byte of its hash), a MAC, sealed
        if (pn < 3) {
            o.push_back({"Channel", "cut short"});
            break;
        }
        snprintf(t, sizeof t, "hash %02x", pay[0]);
        o.push_back({"Channel", t});
        snprintf(t, sizeof t, "%zu bytes, encrypted (MAC %02x%02x)", pn - 3, pay[1], pay[2]);
        o.push_back({"Sealed", t});
        break;
    case 3: // ACK: the checksum of what it answers
        if (pn >= 4)
            o.push_back({"Checksum", hex(pay, 4)});
        break;
    default: break;
    }
    return o;
}

std::string Dashboard::hexDump(const uint8_t *b, size_t n, size_t maxLines)
{
    std::string o;
    if (!b)
        return o;
    n = std::min<size_t>(n, 256);
    char t[16];
    size_t lines = 0;
    for (size_t i = 0; i < n; i += 16) {
        if (lines == maxLines) {
            snprintf(t, sizeof t, "+%zu", n - i);
            o += std::string(t) + " more bytes";
            break;
        }
        snprintf(t, sizeof t, "%03zx  ", i);
        o += t;
        o += hex(b + i, std::min<size_t>(16, n - i), " ");
        o += '\n';
        lines++;
    }
    if (!o.empty() && o.back() == '\n')
        o.pop_back();
    return o;
}

// ---- the page ----

void Dashboard::openPackets(const PkFilter &f)
{
    pkF = f;
    pkList.clear();
    pkFirst = 0, pkSel = 0;
    if (page == P_PKTS) // a narrower or wider filter from the page itself: in place, so Back still leaves the page
        renderPackets();
    else
        show(P_PKTS);
}

void Dashboard::buildPackets()
{
    lv_obj_t *pg = pageObj[P_PKTS];
    const int P = P_PKTS;
    for (auto &c : pkChip)
        c = nullptr;
    // the top row: back, the title, what the list holds, then a chip for each part of the filter (a click drops it)
    lv_obj_t *top = lv_obj_create(pg);
    lv_obj_remove_style_all(top);
    lv_obj_set_size(top, px(936), px(30));
    lv_obj_set_pos(top, px(12), px(46));
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, px(8), 0);
    lv_obj_remove_flag(top, LV_OBJ_FLAG_SCROLLABLE);
    button(top, LV_SYMBOL_LEFT "  Back", TEXT, P, [this] { back(); });
    lv_obj_t *t = pkLabel(top, fHead, TEXT, "Packets");
    lv_obj_set_style_pad_right(t, px(4), 0);
    for (int i = 0; i < kPkChips; i++) {
        pkChip[(size_t)i] = button(top, "", CYAN, P, [this, i] {
            PkFilter f = pkF; // the part this chip stands for, dropped: the list widens
            switch (pkChipPart[(size_t)i]) {
            case 0: f.node.clear(), f.nodeNot.clear(); break;
            case 1: f.carrier.clear(), f.carrierNot.clear(); break;
            case 2: f.t0 = f.t1 = 0; break;
            case 3: f.kind.clear(), f.kindNot.clear(); break;
            case 4: f.hops = -2; break;
            case 5: f.proto = -1; break;
            default: return;
            }
            openPackets(f);
        });
        shown(pkChip[(size_t)i], false);
    }
    pkRefresh = button(top, LV_SYMBOL_REFRESH "  New", GREEN, P, [this] {
        const uint64_t keep = pkSel;
        pkList.clear(), pkFirst = 0;
        renderPackets();
        if (packetBySeq(keep))
            pkSel = keep, pkDetail();
    });
    shown(pkRefresh, false);

    // the list, newest first
    lv_obj_t *lc = card(pg, 12, 84, 556, 444, nullptr, CYAN);
    pkSub = pkLabel(lc, fSmall, MUTED, "");
    lv_obj_set_pos(pkSub, 0, px(1));
    lv_obj_set_width(pkSub, px(540));
    lv_label_set_long_mode(pkSub, LV_LABEL_LONG_DOT);
    dashLines(pkSub);
    const int rowH = 25;
    for (int i = 0; i < kPkRows; i++) {
        lv_obj_t *r = pkLabel(lc, fSmall, TEXT, "");
        lv_obj_set_pos(r, 0, px(24 + i * rowH));
        lv_obj_set_size(r, px(540), px(rowH)); // the whole pitch: no gap between rows where a click finds nothing
        lv_label_set_long_mode(r, LV_LABEL_LONG_DOT);
        lv_obj_set_style_pad_hor(r, px(6), 0);
        lv_obj_set_style_pad_ver(r, px(3), 0);
        lv_obj_set_style_radius(r, px(4), 0);
        act(r, P, [this, i] {
            const size_t k = pkFirst + (size_t)i;
            if (k < pkList.size()) {
                pkSel = pkList[k];
                pkRows();
                pkDetail();
            }
        });
        pkRow[(size_t)i] = r;
    }
    pkEmpty = pkLabel(lc, fBody, MUTED, "");
    lv_obj_align(pkEmpty, LV_ALIGN_CENTER, 0, 0);
    pkFoot = pkLabel(lc, fSmall, MUTED, "");
    lv_obj_align(pkFoot, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    // the packet shown in full
    lv_obj_t *dc = card(pg, 580, 84, 368, 444, "THE PACKET", VIOLET);
    for (int i = 0; i < kPkFields; i++) {
        lv_obj_t *k = pkLabel(dc, fSmall, MUTED, "");
        lv_obj_set_pos(k, 0, px(22 + i * 17));
        lv_obj_t *v = pkLabel(dc, fSmall, TEXT, "");
        lv_obj_set_pos(v, px(84), px(22 + i * 17));
        lv_obj_set_width(v, px(268));
        lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
        dashLines(v);
        pkKey[(size_t)i] = k, pkVal[(size_t)i] = v;
    }
    pkRaw = pkLabel(dc, fSmall, CYAN, "");
    lv_obj_set_pos(pkRaw, 0, px(22 + kPkFields * 17 + 4));
    lv_obj_set_size(pkRaw, px(352), px(444 - 16 - 22 - kPkFields * 17 - 4 - 30));
    lv_label_set_long_mode(pkRaw, LV_LABEL_LONG_WRAP); // wrapped to its width; the hex is cut to its height (pkDetail)
    // narrower and wider: from what this packet is
    lv_obj_t *acts = lv_obj_create(dc);
    lv_obj_remove_style_all(acts);
    lv_obj_set_size(acts, px(352), LV_SIZE_CONTENT);
    lv_obj_align(acts, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_flex_flow(acts, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(acts, px(6), 0);
    lv_obj_set_style_pad_row(acts, px(4), 0);
    lv_obj_remove_flag(acts, LV_OBJ_FLAG_SCROLLABLE);
    pkBtnNode = button(acts, LV_SYMBOL_EYE_OPEN " Node", TEXT, P, [this] {
        if (const Pk *p = packetBySeq(pkSel))
            if (!p->key.empty() && nodes.count(p->key))
                openNodePage(p->key);
    });
    pkBtnFrom = button(acts, "From it", TEXT, P, [this] {
        if (const Pk *p = packetBySeq(pkSel)) {
            PkFilter f;
            f.node = p->key;
            openPackets(f);
        }
    });
    pkBtnVia = button(acts, "Same last hop", TEXT, P, [this] {
        if (const Pk *p = packetBySeq(pkSel)) {
            std::map<std::string, std::string> labels;
            PkFilter f;
            f.proto = MC;
            f.carrier = carrierLabel(*p, labels);
            if (!f.carrier.empty())
                openPackets(f);
        }
    });
    pkBtnKind = button(acts, "Same kind", TEXT, P, [this] {
        if (const Pk *p = packetBySeq(pkSel)) {
            PkFilter f;
            f.proto = p->mt ? MT : MC;
            f.kind = mixName(p->type, p->mt);
            openPackets(f);
        }
    });
}

void Dashboard::renderPackets()
{
    if (pkList.empty()) { // made once per filter (and on New): the list stays put while it's read
        const auto v = packetsMatching(pkF, kPkMax);
        pkList.reserve(v.size());
        for (const Pk *p : v)
            pkList.push_back(p->seq);
        pkNewest = pkStore.empty() ? 0 : pkStore.back().seq;
        pkFirst = 0;
        if (!pkList.empty() && !packetBySeq(pkSel))
            pkSel = pkList.front();
    }
    // the chips: one per part of the filter
    struct Chip {
        int part;
        std::string text;
    };
    std::vector<Chip> chips;
    if (!pkF.node.empty())
        chips.push_back({0, ins::screenName(pkF.node, 28)});
    else if (!pkF.nodeNot.empty())
        chips.push_back({0, "quieter nodes"});
    if (!pkF.carrier.empty())
        chips.push_back({1, pkF.carrier == "Direct" ? std::string("direct") : pkF.carrier == "Other repeaters"
                                                                                ? std::string("quieter repeaters")
                                                                                : "via " + ins::screenName(pkF.carrier, 24)});
    if (pkF.t0 && pkF.t1)
        chips.push_back({2, hm(pkF.t0) + "-" + hm(pkF.t1)});
    if (!pkF.kind.empty())
        chips.push_back({3, pkF.kind == "Other" ? std::string("other kinds") : ins::screenName(pkF.kind, 24)});
    if (pkF.hops != -2)
        chips.push_back({4, hopWords(pkF.hops)});
    if (pkF.proto >= 0)
        chips.push_back({5, pkF.proto == MT ? "Meshtastic" : "MeshCore"});
    for (int i = 0; i < kPkChips; i++) {
        lv_obj_t *c = pkChip[(size_t)i];
        if (!c)
            continue;
        if ((size_t)i < chips.size()) {
            pkChipPart[(size_t)i] = chips[(size_t)i].part;
            pkText(lv_obj_get_child(c, 0), chips[(size_t)i].text + "  " LV_SYMBOL_CLOSE);
            shown(c, true);
        } else {
            pkChipPart[(size_t)i] = -1;
            shown(c, false);
        }
    }
    char b[200];
    snprintf(b, sizeof b, "%zu packet%s in the last 24 h:  %s", pkList.size(), pkList.size() == 1 ? "" : "s",
             filterTitle(pkF).c_str());
    pkText(pkSub, b);
    pkRows();
    pkDetail();
}

void Dashboard::pkRows()
{
    std::map<std::string, std::string> labels;
    const size_t n = pkList.size();
    pkFirst = n > (size_t)kPkRows ? std::min(pkFirst, n - (size_t)kPkRows) : 0;
    for (int i = 0; i < kPkRows; i++) {
        lv_obj_t *r = pkRow[(size_t)i];
        if (!r)
            continue;
        const size_t k = pkFirst + (size_t)i;
        const Pk *p = k < n ? packetBySeq(pkList[k]) : nullptr;
        if (!p) {
            shown(r, k < n); // aged out of the store since the list was made: an empty row keeps the others in place
            pkText(r, k < n ? std::string("(gone: older than a day)") : std::string());
            continue;
        }
        shown(r, true);
        std::string line = clock(p->t, false) + "   " + mixName(p->type, p->mt) + "   " +
                           (p->key.empty() ? std::string("?") : ins::screenName(p->key, 28));
        const std::string c = carrierLabel(*p, labels);
        if (!c.empty() && c != "Direct")
            line += "   via " + ins::screenName(c, 24);
        char s[48];
        if (p->rssi || p->snr4) {
            snprintf(s, sizeof s, "   %d dBm  %+.1f dB", p->rssi, p->snr4 / 4.0);
            line += s;
        }
        line += std::string("   ") + hopWords(p->hops < 0 ? -1 : std::min(p->hops, 2));
        pkText(r, line);
        const bool sel = p->seq == pkSel;
        lv_obj_set_style_bg_color(r, CYAN, 0);
        lv_obj_set_style_bg_opa(r, sel ? LV_OPA_20 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(r, p->mt ? GREEN : TEXT, 0);
    }
    shown(pkEmpty, n == 0);
    pkText(pkEmpty, pkStore.empty() ? "No packets heard yet." : "None of the last 24 hours' packets match.");
    char b[96];
    if (n > (size_t)kPkRows)
        snprintf(b, sizeof b, "%zu-%zu of %zu   page up/down or the wheel for more", pkFirst + 1,
                 std::min(n, pkFirst + kPkRows), n);
    else
        b[0] = 0;
    pkText(pkFoot, b);
}

void Dashboard::pkDetail()
{
    const Pk *p = packetBySeq(pkSel);
    std::vector<std::pair<std::string, std::string>> f;
    std::string raw;
    if (p) {
        char t[96];
        f.push_back({"Heard", clock(p->t, true) + (p->via.empty() ? std::string() : "  by " + ins::screenName(p->via, 20))});
        f.push_back({"Kind", mixName(p->type, p->mt) + "  (" + ins::screenName(p->type, 16) + ")"});
        f.push_back({"From", p->key.empty() ? std::string("not said (sealed)") : ins::screenName(p->key, 40)});
        if (p->rssi || p->snr4) {
            snprintf(t, sizeof t, "%d dBm   SNR %+.2f dB", p->rssi, p->snr4 / 4.0);
            f.push_back({"Signal", t});
        }
        if (p->mt) {
            f.push_back({"Route", p->hops < 0 ? std::string("hops not said") : std::to_string(p->hops) + " hop(s), its label says"});
        } else {
            f.push_back({"Route", p->direct ? std::string("routed (direct)") : std::string("flooded")});
            // the path hop by hop: each hash, and its repeater where one is known by it
            std::string path;
            const size_t hs = std::max<size_t>(1, std::min<size_t>(3, p->hs));
            const size_t bytes = std::min(sizeof(p->path), (size_t)p->pathLen * hs);
            if (p->type == "TRACE") {
                path = std::to_string(p->pathLen) + " SNR reading(s)";
            } else {
                for (size_t k = 0; k + hs <= bytes; k += hs) {
                    const std::string h = hex(p->path.data() + k, hs);
                    const std::string who = repeaterName(h);
                    if (!path.empty())
                        path += " > ";
                    path += who.empty() ? h : ins::screenName(who, 18);
                }
                if ((size_t)p->pathLen * hs > bytes)
                    path += " > ...";
                if (path.empty())
                    path = p->direct ? "along its route" : "heard straight from the sender";
            }
            f.push_back({"Path", path});
        }
        snprintf(t, sizeof t, "%u bytes", (unsigned)p->len);
        f.push_back({"Size", p->len ? std::string(t) : std::string("not said")});
        if (p->hasHash)
            f.push_back({"Hash", hex(p->hash.data(), 8)});
        if (p->hasKey)
            f.push_back({"Sender key", hex(p->fromKey.data(), 6) + "..."});
        if (p->hasPos) {
            snprintf(t, sizeof t, "%.5f, %.5f", p->lat / 1e6, p->lon / 1e6);
            f.push_back({"Position", t});
        }
        if (!p->raw.empty()) {
            const auto d = decodeRaw(p->raw.data(), p->raw.size());
            for (const auto &kv : d)
                raw += kv.first + ":  " + kv.second + "\n";
            // the hex in the lines left (the last one says how many bytes didn't fit)
            const int32_t lh = std::max<int32_t>(1, lv_font_get_line_height(fSmall));
            const long room = (long)(pkRaw ? lv_obj_get_height(pkRaw) : 0) / lh - (long)d.size() - 1;
            raw += "\n" + hexDump(p->raw.data(), p->raw.size(), (size_t)std::max(1L, room - 1));
        } else if (!p->mt) {
            raw = "Bytes: kept for packets heard since Hoptics started.";
        } else {
            raw = "Meshtastic hands over the decoded packet, not its bytes.";
        }
    } else {
        raw = "Pick a packet on the left.";
    }
    int y = px(22);
    for (int i = 0; i < kPkFields; i++) { // a line each, but the path: up to three
        const bool on = (size_t)i < f.size();
        lv_obj_t *k = pkKey[(size_t)i], *v = pkVal[(size_t)i];
        pkText(k, on ? f[(size_t)i].first : std::string());
        pkText(v, on ? f[(size_t)i].second : std::string());
        int lines = 1;
        if (on && v && f[(size_t)i].first == "Path") {
            const lv_font_t *font = lv_obj_get_style_text_font(v, LV_PART_MAIN);
            lv_point_t s;
            lv_text_get_size(&s, ins::tvText(f[(size_t)i].second.c_str(), font).c_str(), font, 0, 0, px(268), LV_TEXT_FLAG_NONE);
            lines = std::max(1, std::min(3, (int)(s.y / std::max<int32_t>(1, lv_font_get_line_height(font)))));
        }
        if (k && v) {
            dashLines(v, lines);
            lv_obj_set_y(k, y), lv_obj_set_y(v, y);
            y += std::max(px(17), (int)lv_obj_get_style_height(v, LV_PART_MAIN) + px(2));
        }
    }
    pkText(pkRaw, raw);
    // the buttons that need something from this packet
    std::map<std::string, std::string> labels;
    const bool known = p && !p->key.empty();
    for (lv_obj_t *b : {pkBtnNode, pkBtnFrom})
        if (b) {
            if (known)
                lv_obj_remove_state(b, LV_STATE_DISABLED);
            else
                lv_obj_add_state(b, LV_STATE_DISABLED);
        }
    if (pkBtnVia) {
        const std::string c = p ? carrierLabel(*p, labels) : std::string();
        if (!c.empty())
            lv_obj_remove_state(pkBtnVia, LV_STATE_DISABLED);
        else
            lv_obj_add_state(pkBtnVia, LV_STATE_DISABLED);
    }
    if (pkBtnKind) {
        if (p)
            lv_obj_remove_state(pkBtnKind, LV_STATE_DISABLED);
        else
            lv_obj_add_state(pkBtnKind, LV_STATE_DISABLED);
    }
}

void Dashboard::pkCheck()
{
    // while the page shows: how many packets matching it came in since the list was made (the list itself stays put
    // until New is clicked, so a row never moves under the pointer)
    if (!pkRefresh)
        return;
    size_t fresh = 0;
    std::map<std::string, std::string> labels;
    for (auto it = pkStore.rbegin(); it != pkStore.rend() && it->seq > pkNewest && fresh < 999; ++it)
        if (pkMatch(*it, pkF, labels))
            fresh++;
    if (fresh) {
        char b[48];
        snprintf(b, sizeof b, LV_SYMBOL_REFRESH "  %zu new", fresh);
        pkText(lv_obj_get_child(pkRefresh, 0), b);
    }
    shown(pkRefresh, fresh > 0);
    pkRows(); // a packet that aged out says so
}

} // namespace hz
