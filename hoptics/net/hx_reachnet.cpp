// Reach's replies and questions for the node's own screen (see hx_reachnet.h). MIT licence.
#include "hx_reachnet.h"
#include "../ui/hx_text.h"
#include "hx_feed.h"
#include "hx_parse.h"
#include "hx_reachpath.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <new>

namespace hxreachnet
{
using hxparse::Value;
namespace
{
template <class F> bool objectIn(const Value &v, F &&f)
{
    const char *p = v.p;
    return v.kind == 'o' && hxparse::object(p, v.p + v.n, f);
}
template <class F> bool arrayIn(const Value &v, F &&f)
{
    const char *p = v.p;
    return v.kind == 'a' && hxparse::array(p, v.p + v.n, f);
}
// the field called name of the object that is the whole reply
bool top(const char *p, size_t n, const char *name, Value &out)
{
    bool got = false;
    const char *end = p + n;
    return hxparse::object(p, end, [&](const Value &k, const Value &v) {
               if (!got && hxparse::is(k, name))
                   out = v, got = true;
           }) &&
           got;
}
void name(const Value &v, char *out, size_t n) // a name to show: long ones are cut, not dropped
{
    char b[200];
    out[0] = 0;
    if (v.kind != 's')
        return;
    Value c = v;
    if (c.n > 160) { // cut before decoding, never inside an escape
        c.n = 160;
        for (size_t i = 0; i < c.n; i++)
            if (c.p[i] == '\\') {
                const size_t k = i + 1 < v.n && c.p[i + 1] == 'u' ? 6 : 2;
                if (i + k > c.n)
                    c.n = i;
                i += k - 1;
            }
    }
    const std::string whole = std::string(c.p, c.n) + "\""; // jsonText reads up to the closing quote
    if (hxparse::jsonText(whole.c_str(), b, sizeof(b)))
        hxtext::cleanInto(b, sizeof(b), out, n, false);
}
struct Spot {
    double la = 999, lo = 999;
    void field(const Value &k, const Value &v)
    {
        if (hxparse::is(k, "lat"))
            la = hxparse::number(v, 999);
        else if (hxparse::is(k, "lon"))
            lo = hxparse::number(v, 999);
    }
    void put(hxr::Place &p) const
    {
        p.placed = hxr::placedAt(la, lo);
        p.lat = p.placed ? (float)la : 0;
        p.lon = p.placed ? (float)lo : 0;
    }
};
bool key12(const Value &v, char out[13]) // a key's first 12 digits, upper case ("<key>@region" on some servers)
{
    out[0] = 0;
    if (v.kind != 's' || v.n < 12)
        return false;
    for (int i = 0; i < 12; i++)
        if (hxreach::hexVal(v.p[i]) < 0)
            return false;
    for (int i = 0; i < 12; i++)
        out[i] = (char)(v.p[i] >= 'a' ? v.p[i] - 32 : v.p[i]);
    out[12] = 0;
    return true;
}
int code(const char *p, size_t n, uint8_t out[3]) // a path code: its size in bytes, 0 if it isn't one
{
    if (n != 2 && n != 4 && n != 6)
        return 0;
    for (size_t i = 0; i < n; i++)
        if (hxreach::hexVal(p[i]) < 0)
            return 0;
    for (size_t i = 0; i < n / 2; i++)
        out[i] = (uint8_t)(hxreach::hexVal(p[2 * i]) << 4 | hxreach::hexVal(p[2 * i + 1]));
    return (int)(n / 2);
}
int hopAt(const hxr::Packet &pk, const uint8_t *c, int size)
{
    for (int i = 0; i < pk.nh; i++)
        if (pk.hop[i].size == size && !memcmp(pk.hop[i].code, c, (size_t)size))
            return i;
    return -1;
}
// "2026-12-25T07:00:00Z" as unix time, 0 when it isn't one
uint32_t when(const Value &v)
{
    int y, mo, d, h, mi, s;
    char b[24];
    if (v.kind != 's' || v.n < 19)
        return 0;
    memcpy(b, v.p, 19);
    b[19] = 0;
    if (sscanf(b, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &s) != 6 || y < 2020 || y > 2100 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59 ||
        s < 0 || s > 60)
        return 0;
    y -= mo <= 2;
    const long doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1, yoe = y % 400, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    // the server picks the date: past 2038 this overflows a 32-bit long (the ESP32's), and 2100 still fits a uint32_t
    return (uint32_t)(((int64_t)(y / 400) * 146097 + doe - 719468) * 86400 + h * 3600 + mi * 60 + s);
}
uint32_t count(const Value &v) { return v.kind == 'n' ? (uint32_t)hxparse::integer(v, 0, 999999999, 0) : 0; }
} // namespace

bool packet(const char *p, size_t n, hxr::Packet &pk)
{
    Value list;
    if (!top(p, n, "packets", list) || list.kind != 'a')
        return false;
    bool first = true;
    arrayIn(list, [&](const Value &e) {
        if (!first)
            return;
        first = false;
        uint8_t hash[8] = {};
        long type = -1, route = -1;
        uint32_t at = 0;
        Value dec;
        bool same = false;
        if (!objectIn(e, [&](const Value &k, const Value &v) {
                if (hxparse::is(k, "hash"))
                    same = hxparse::hex(v, hash, 8) && !memcmp(hash, pk.hash, 8);
                else if (hxparse::is(k, "payload_type"))
                    type = hxparse::integer(v, 0, 15, -1);
                else if (hxparse::is(k, "route_type"))
                    route = hxparse::integer(v, 0, 3, -1);
                else if (hxparse::is(k, "first_seen"))
                    at = when(v);
                else if (hxparse::is(k, "decoded_json"))
                    dec = v;
            }) ||
            !same)
            return;
        pk.known = true;
        pk.type = (int8_t)type;
        pk.flood = (route == 0 || route == 1) && type != 9; // a trace's path holds signals, not repeaters
        pk.at = at;
        if (type != 4 || dec.kind != 's' || dec.n > 4096)
            return;
        std::string whole(dec.p, dec.n), text(dec.n + 1, '\0'); // JSON inside a string
        whole += '"';
        if (!hxparse::jsonText(whole.c_str(), &text[0], text.size()))
            return;
        const char *q = text.c_str();
        Spot s;
        hxr::Place who;
        char key[13] = "";
        if (hxparse::object(q, q + strlen(q), [&](const Value &k, const Value &v) {
                s.field(k, v);
                if (hxparse::is(k, "pubKey"))
                    key12(v, key);
                else if (hxparse::is(k, "name"))
                    name(v, who.name, sizeof(who.name));
            }) &&
            key[0]) {
            s.put(who);
            pk.from = who;
            memcpy(pk.origin, key, sizeof(key));
        }
    });
    return true;
}

bool traces(const char *p, size_t n, hxr::Packet &pk)
{
    Value list;
    pk.nr = pk.nh = 0;
    pk.cut = false;
    if (!top(p, n, "traces", list) || list.kind != 'a')
        return false;
    int seen = 0;
    return arrayIn(list, [&](const Value &e) {
        if (++seen > 300)
            return;
        hxr::Report r;
        Value path;
        if (!objectIn(e, [&](const Value &k, const Value &v) {
                if (hxparse::is(k, "observer"))
                    key12(v, r.key);
                else if (hxparse::is(k, "observer_name"))
                    name(v, r.who.name, sizeof(r.who.name));
                else if (hxparse::is(k, "snr")) {
                    const double s = hxparse::number(v, -999);
                    if (s >= -32 && s <= 31)
                        r.hasSnr = true, r.snr4 = (int8_t)(s * 4);
                } else if (hxparse::is(k, "path_json"))
                    path = v;
            }) ||
            !r.key[0])
            return;
        if (!r.who.name[0])
            memcpy(r.who.name, r.key, sizeof(r.key));
        char txt[640]; // 64 codes of 6 digits with quotes and commas
        uint8_t c[64][3], size[64];
        int k = 0;
        bool bad = false;
        if (path.kind == 's' && path.n && !(path.n == 4 && !memcmp(path.p, "null", 4))) {
            if (!hxparse::text(path, txt, sizeof(txt)))
                return;
            const char *q = txt;
            if (!hxparse::array(q, txt + strlen(txt), [&](const Value &v) {
                    if (bad || k >= 64 || v.kind != 's' || !(size[k] = (uint8_t)code(v.p, v.n, c[k])))
                        bad = true;
                    else
                        k++;
                }) ||
                bad)
                return; // not a route: the report is no use
        } else if (path.kind && path.kind != 's' && path.kind != 'z')
            return;
        if (pk.nr >= hxr::MAX_REPORTS) {
            pk.cut = true;
            return;
        }
        for (int i = 0; pk.flood && i < k; i++) {
            int at = i < hxr::MAX_PATH ? hopAt(pk, c[i], size[i]) : -1;
            if (at < 0 && i < hxr::MAX_PATH && pk.nh < hxr::MAX_HOPS) {
                hxr::Hop &h = pk.hop[at = pk.nh++];
                h = hxr::Hop();
                memcpy(h.code, c[i], size[i]);
                h.size = size[i];
            }
            if (at < 0) { // the start of the route is kept
                pk.cut = true;
                break;
            }
            r.path[r.n++] = (uint8_t)at;
        }
        pk.report[pk.nr++] = r;
    });
}

bool hopsArg(const hxr::Packet &pk, char *out, size_t n)
{
    size_t o = 0;
    out[0] = 0;
    for (int i = 0; i < pk.nh && i < hxr::MAX_HOPS; i++) {
        char b[9] = "";
        for (int j = 0; j < pk.hop[i].size && j < 3; j++)
            snprintf(b + 2 * j, sizeof(b) - 2 * j, "%02X", pk.hop[i].code[j]);
        const int k = snprintf(out + o, n - o, "%s%s", o ? "," : "", b);
        if (k < 0 || (size_t)k >= n - o) {
            out[o] = 0;
            break;
        }
        o += (size_t)k;
    }
    return o > 0;
}

bool places(const char *p, size_t n, hxr::Packet &pk)
{
    Value map;
    if (!top(p, n, "resolved", map) || map.kind != 'o')
        return false;
    return objectIn(map, [&](const Value &key, const Value &v) {
        uint8_t c[3];
        const int size = code(key.p, key.n, c), at = size ? hopAt(pk, c, size) : -1;
        if (at < 0)
            return; // not one that was asked about
        hxr::Hop &h = pk.hop[at];
        h.n = 0;
        h.sure = false;
        bool unique = false;
        int k = 0;
        objectIn(v, [&](const Value &f, const Value &x) {
            if (hxparse::is(f, "confidence"))
                unique = x.kind == 's' && x.n == 13 && !memcmp(x.p, "unique_prefix", 13);
            else if (hxparse::is(f, "candidates"))
                arrayIn(x, [&](const Value &e) {
                    hxr::Place who;
                    Spot s;
                    if (++k > 60 || !objectIn(e, [&](const Value &g, const Value &y) {
                            s.field(g, y);
                            if (hxparse::is(g, "name"))
                                name(y, who.name, sizeof(who.name));
                        }))
                        return;
                    s.put(who);
                    if (h.n < hxr::MAX_AT)
                        h.at[h.n] = who;
                    if (h.n < 255)
                        h.n++;
                });
        });
        h.sure = unique && h.n == 1;
    });
}

bool observers(const char *p, size_t n, hxr::Packet &pk)
{
    Value list;
    if (!top(p, n, "observers", list) || list.kind != 'a')
        return false;
    int seen = 0;
    return arrayIn(list, [&](const Value &e) {
        if (++seen > 5000)
            return;
        char key[13] = "";
        Spot s;
        if (!objectIn(e, [&](const Value &k, const Value &v) {
                s.field(k, v);
                if (hxparse::is(k, "id"))
                    key12(v, key);
            }) ||
            !key[0])
            return;
        for (int i = 0; i < pk.nr; i++)
            if (!strcmp(pk.report[i].key, key))
                s.put(pk.report[i].who);
    });
}

bool links(const char *p, size_t n, hxr::Links &out)
{
    Value list;
    out.n = 0;
    out.more = 0;
    if (!top(p, n, "links", list) || list.kind != 'a')
        return false;
    int seen = 0;
    return arrayIn(list, [&](const Value &e) {
        hxr::Link l;
        Spot s;
        if (++seen > 300 || !objectIn(e, [&](const Value &k, const Value &v) {
                s.field(k, v);
                if (hxparse::is(k, "name"))
                    name(v, l.who.name, sizeof(l.who.name));
                else if (hxparse::is(k, "pubkey"))
                    key12(v, l.key);
                else if (hxparse::is(k, "we_hear"))
                    l.we = count(v);
                else if (hxparse::is(k, "they_hear"))
                    l.they = count(v);
            }) ||
            (!l.we && !l.they))
            return;
        s.put(l.who);
        if (!l.who.name[0])
            memcpy(l.who.name, l.key, sizeof(l.key));
        int at = out.n; // busiest first
        while (at > 0 && out.link[at - 1].we + out.link[at - 1].they < l.we + l.they)
            at--;
        if (out.n == hxr::MAX_LINKS)
            out.more++;
        if (at >= hxr::MAX_LINKS)
            return;
        for (int i = out.n < hxr::MAX_LINKS ? out.n : hxr::MAX_LINKS - 1; i > at; i--)
            out.link[i] = out.link[i - 1];
        out.link[at] = l;
        if (out.n < hxr::MAX_LINKS)
            out.n++;
    });
}

// ---------------------------------------------------------------- the questions
bool Asker::next(Step s, const char *kind, const char *arg, int d)
{
    static_assert(sizeof(path) >= hxreach::kReachPath, "the longest lookup must fit");
    if (!hxreach::reachPath(kind, arg, d, path, sizeof(path)))
        return false;
    id = hxfeed::ask(hxfeed::SCREEN, url, path);
    since = 0;
    step = s;
    return true;
}

void Asker::finish(const char *why)
{
    step = S_NONE;
    id = 0;
    res.state = why ? hxr::Result::FAILED : hxr::Result::DONE;
    snprintf(res.err, sizeof(res.err), "%s", why ? why : "");
    res.seq++;
}

bool Asker::askPacket(const char *u, const uint8_t hash[8])
{
    if (!u || !u[0] || strlen(u) >= sizeof(url) || step != S_NONE)
        return false;
    strcpy(url, u);
    char h[17];
    for (int i = 0; i < 8; i++)
        snprintf(h + 2 * i, 3, "%02x", hash[i]);
    res.kind = hxr::Result::PACKET;
    res.state = hxr::Result::BUSY;
    res.err[0] = 0;
    new (&res.pk) hxr::Packet(); // in place: 7 KB is too much for a temporary on the main loop's stack
    memcpy(res.pk.hash, hash, 8);
    res.seq++;
    if (!next(S_PACKET, "packet", h, 0))
        finish("That packet can't be looked up");
    return true;
}

bool Asker::askLinks(const char *u, const char *key64)
{
    if (!u || !u[0] || strlen(u) >= sizeof(url) || step != S_NONE || !key64 || strlen(key64) != 64)
        return false;
    strcpy(url, u);
    strcpy(key, key64);
    days = 3;
    res.kind = hxr::Result::LINKS;
    res.state = hxr::Result::BUSY;
    res.err[0] = 0;
    new (&res.links) hxr::Links();
    res.seq++;
    if (!next(S_LINKS, "links", key, days))
        finish("This node's key can't be looked up");
    return true;
}

void Asker::drop(void)
{
    step = S_NONE; // a reply still on its way is thrown away by the feed's task after a minute
    id = 0;
    if (res.state == hxr::Result::BUSY)
        res.state = hxr::Result::IDLE, res.seq++;
}

void Asker::tick(uint32_t ms)
{
    if (step == S_NONE)
        return;
    if (!id) { // a question the page has dropped is still with the server: ours goes once it ends
        if (!since)
            since = ms ? ms : 1;
        id = hxfeed::ask(hxfeed::SCREEN, url, path);
        if (!id && ms - since > 90000)
            finish("Not enough memory");
        return;
    }
    char *b = nullptr, e[64] = "";
    size_t n = 0;
    const int r = hxfeed::take(hxfeed::SCREEN, id, &b, &n, e, sizeof(e));
    if (!r)
        return;
    const Step was = step;
    step = S_NONE;
    bool ok = r > 0;
    const bool none = r < 0 && !strcmp(e, "not found");
    if (ok) {
        ok = was == S_PACKET      ? packet(b, n, res.pk)
             : was == S_TRACES    ? traces(b, n, res.pk)
             : was == S_PLACES    ? places(b, n, res.pk)
             : was == S_OBSERVERS ? observers(b, n, res.pk)
                                  : links(b, n, res.links);
        if (!ok)
            snprintf(e, sizeof(e), "The reply wasn't understood");
    }
    free(b);
    char arg[hxr::MAX_HOPS * 7 + 1];
    if (was == S_LINKS) {
        if (!ok && !none && days > 1) { // a busy server can be slow to add up three days
            days = 1;
            if (next(S_LINKS, "links", key, days))
                return;
        }
        res.links.days = days;
        return finish(ok ? nullptr : none ? "The server doesn't know this node yet" : e);
    }
    if (was == S_PACKET) {
        if (!ok || !res.pk.known)
            return finish(ok || none ? nullptr : e); // not seen: done, with known false
        for (int i = 0; i < 8; i++)
            snprintf(arg + 2 * i, 3, "%02x", res.pk.hash[i]);
        if (next(S_TRACES, "traces", arg, 0))
            return;
    } else if (was == S_TRACES) {
        if (!ok && !none)
            return finish(e);
        if (hopsArg(res.pk, arg, sizeof(arg)) && next(S_PLACES, "hops", arg, 0))
            return;
    }
    if (was != S_OBSERVERS && res.pk.nr && next(S_OBSERVERS, "observers", "", 0)) // the last one: names without it still help
        return;
    finish(nullptr);
}
} // namespace hxreachnet
