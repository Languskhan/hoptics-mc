// Hoptics-MC text helpers (see hx_parse.h). MIT licence.
#include "hx_parse.h"
#include "hx_region.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace hxparse
{
namespace
{
int hexDigit(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
// the four hex digits at p as a number, or -1 (stops at a NUL, so never reads past the string)
long hex4(const char *p)
{
    long v = 0;
    for (int i = 0; i < 4; i++) {
        const int d = hexDigit(p[i]);
        if (d < 0)
            return -1;
        v = v * 16 + d;
    }
    return v;
}
} // namespace

bool urlDecode(const char *in, char *out, size_t n)
{
    size_t k = 0;
    for (const char *p = in; *p; p++) {
        char c = *p;
        if (c == '%') {
            const int a = hexDigit(p[1]), b = a < 0 ? -1 : hexDigit(p[2]);
            if (b < 0)
                return false;
            c = (char)(a * 16 + b);
            if (!c)
                return false;
            p += 2;
        }
        if (k + 1 >= n)
            return false;
        out[k++] = c;
    }
    if (!n)
        return false;
    out[k] = 0;
    return true;
}

bool cleanPath(const char *in, char *out, size_t n)
{
    if (!in || in[0] != '/' || n < 2)
        return false;
    size_t k = 0;
    const char *p = in;
    for (;;) {
        while (*p == '/')
            p++;
        if (!*p)
            break;
        const char *s = p;
        while (*p && *p != '/') {
            const unsigned char c = (unsigned char)*p++;
            if (c < 0x20 || c == 0x7f || strchr("\\:*?\"<>|", c))
                return false;
        }
        const size_t len = (size_t)(p - s);
        if (len > 255 || s[len - 1] == '.' || s[len - 1] == ' ') // ".", ".." and any name FAT would change
            return false;
        if (k + 1 + len + 1 > n)
            return false;
        out[k++] = '/';
        memcpy(out + k, s, len);
        k += len;
    }
    if (!k)
        out[k++] = '/';
    out[k] = 0;
    return true;
}

const char *baseName(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

// ---- JSON
const char *ws(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
        p++;
    return p;
}

const char *value(const char *p, const char *end, Value &v)
{
    v = Value();
    if (!p || p >= end)
        return nullptr;
    const char c = *p;
    if (c == '"') {
        const char *s = ++p;
        while (p < end && *p != '"') {
            if (*p == '\\' && ++p >= end)
                return nullptr;
            p++;
        }
        if (p >= end)
            return nullptr;
        v.p = s, v.n = (size_t)(p - s), v.kind = 's';
        return p + 1;
    }
    if (c == '{' || c == '[') { // nested: to its matching end, skipping what is inside strings
        int depth = 0;
        const char *s = p;
        for (; p < end; p++) {
            if (*p == '"') {
                for (p++; p < end && *p != '"'; p++)
                    if (*p == '\\')
                        p++;
                if (p >= end)
                    return nullptr;
            } else if (*p == '{' || *p == '[') {
                if (++depth > 16)
                    return nullptr;
            } else if (*p == '}' || *p == ']') {
                if (--depth == 0) {
                    v.p = s, v.n = (size_t)(p + 1 - s), v.kind = c == '{' ? 'o' : 'a';
                    return p + 1;
                }
            }
        }
        return nullptr;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        const char *s = p;
        while (p < end && (strchr("+-.eE", *p) || (*p >= '0' && *p <= '9')))
            p++;
        v.p = s, v.n = (size_t)(p - s), v.kind = 'n';
        return p;
    }
    static const struct {
        const char *w;
        char kind;
    } words[] = {{"true", 'b'}, {"false", 'b'}, {"null", 'z'}};
    for (const auto &w : words) {
        const size_t len = strlen(w.w);
        if ((size_t)(end - p) >= len && !memcmp(p, w.w, len)) {
            v.p = p, v.n = len, v.kind = w.kind;
            return p + len;
        }
    }
    return nullptr;
}

bool is(const Value &key, const char *name)
{
    return key.kind == 's' && strlen(name) == key.n && !memcmp(key.p, name, key.n);
}

bool text(const Value &v, char *out, size_t n)
{
    return v.kind == 's' && jsonText(v.p, out, n);
}

double number(const Value &v, double def)
{
    if (v.kind == 'b')
        return *v.p == 't' ? 1 : 0;
    if (v.kind != 'n' || v.n >= 32)
        return def;
    char b[32];
    memcpy(b, v.p, v.n);
    b[v.n] = 0;
    char *e;
    const double d = strtod(b, &e);
    return *e ? def : d;
}

long integer(const Value &v, long lo, long hi, long def)
{
    const double d = number(v, NAN);
    if (!(d >= (double)lo && d <= (double)hi)) // NaN, infinity and anything out of range: def (never cast blind)
        return def;
    return (long)d;
}

uint32_t u32(const Value &v, uint32_t def)
{
    const double d = number(v, NAN);
    if (!(d >= 0.0 && d <= 4294967295.0)) // limits in double: exact, and the same on every platform
        return def;
    return (uint32_t)d;
}

bool localHost(const char *host)
{
    if (!host || !*host)
        return true; // no Host header: not a browser, so not a page from another site
    if (*host == '[') // an IPv6 address
        return true;
    char h[64];
    size_t n = strcspn(host, ":"); // the port, if any, goes
    if (n == 0 || n >= sizeof(h))
        return false;
    bool digits = true, dot = false;
    for (size_t i = 0; i < n; i++) {
        char c = host[i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.'))
            return false;
        digits = digits && ((c >= '0' && c <= '9') || c == '.');
        dot = dot || c == '.';
        h[i] = c;
    }
    h[n] = 0;
    if (n && h[n - 1] == '.') // "name.local." is the same name
        h[--n] = 0;
    if (digits || !dot) // an IPv4 address, or a one-word name from the router ("hoptics-1a2b")
        return true;
    // names no one can register on the internet, so no other website can point one at the node
    static const char *const LOCAL[] = {".local", ".lan", ".home", ".home.arpa", ".internal", ".localdomain"};
    for (const char *s : LOCAL) {
        const size_t sn = strlen(s);
        if (n > sn && !strcmp(h + n - sn, s))
            return true;
    }
    return false;
}

bool hex(const Value &v, uint8_t *out, size_t n)
{
    if (v.kind != 's' || v.n != n * 2)
        return false;
    for (size_t i = 0; i < n; i++) {
        const int a = hexDigit(v.p[i * 2]), b = hexDigit(v.p[i * 2 + 1]);
        if (a < 0 || b < 0)
            return false;
        out[i] = (uint8_t)(a * 16 + b);
    }
    return true;
}

bool jsonText(const char *p, char *out, size_t n)
{
    size_t k = 0;
    while (*p && *p != '"') {
        uint32_t c = (uint8_t)*p++;
        if (c == '\\') {
            const char e = *p++;
            if (e == 'n' || e == 'r' || e == 't')
                c = ' ';
            else if (e == 'u') {
                long hi = hex4(p); // exactly four hex digits, or it isn't JSON (and the closing quote stays unread)
                if (hi < 0)
                    return false;
                p += 4;
                c = (uint32_t)hi;
                if (c >= 0xD800 && c < 0xDC00 && p[0] == '\\' && p[1] == 'u') { // a surrogate pair (emoji)
                    const long lo = hex4(p + 2);
                    if (lo >= 0xDC00 && lo < 0xE000) {
                        c = 0x10000 + ((c - 0xD800) << 10) + ((uint32_t)lo - 0xDC00);
                        p += 6;
                    }
                }
                if (c >= 0xD800 && c < 0xE000) // half a pair is no character: never written out as broken UTF-8
                    c = 0xFFFD;
                if (c < 0x20)
                    c = ' ';
                char u[4];
                int m = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
                if (m == 1) u[0] = (char)c;
                else if (m == 2) u[0] = (char)(0xC0 | c >> 6), u[1] = (char)(0x80 | (c & 63));
                else if (m == 3) u[0] = (char)(0xE0 | c >> 12), u[1] = (char)(0x80 | ((c >> 6) & 63)), u[2] = (char)(0x80 | (c & 63));
                else u[0] = (char)(0xF0 | c >> 18), u[1] = (char)(0x80 | ((c >> 12) & 63)), u[2] = (char)(0x80 | ((c >> 6) & 63)), u[3] = (char)(0x80 | (c & 63));
                if (k + m >= n)
                    return false;
                memcpy(out + k, u, m);
                k += m;
                continue;
            } else if (e)
                c = (uint8_t)e;
            else
                return false;
        }
        if (c < 0x20)
            c = ' ';
        if (k + 1 >= n)
            return false;
        out[k++] = (char)c;
    }
    out[k] = 0;
    return *p == '"';
}

void jsonString(std::string &o, const char *s)
{
    o += '"';
    for (const unsigned char *p = (const unsigned char *)s; p && *p; p++) {
        const unsigned char c = *p;
        if (c == '"' || c == '\\') {
            o += '\\';
            o += (char)c;
        } else if (c < 0x20 || c == '<' || c == '>' || c == '&') {
            char b[8];
            snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        } else
            o += (char)c;
    }
    o += '"';
}

bool remoteBody(const char *p, const char *end, uint8_t &action, uint8_t key[6], char *text, size_t n)
{
    char act[8] = "";
    bool haveKey = false, bad = false;
    action = RA_NONE;
    if (n)
        text[0] = 0;
    const bool parsed = object(p, end, [&](const Value &k, const Value &v) {
        if (is(k, "a"))
            bad |= !hxparse::text(v, act, sizeof(act));
        else if (is(k, "k"))
            bad |= !(haveKey = hex(v, key, 6));
        else if (is(k, "pw") || is(k, "x"))
            bad |= !n || !hxparse::text(v, text, n);
    });
    static const char *const names[] = {"", "login", "status", "neigh", "acl", "telem", "cmd", "close"};
    for (uint8_t i = 1; i < sizeof(names) / sizeof(names[0]) && !bad; i++)
        if (!strcmp(act, names[i]))
            action = i;
    if (!parsed || bad || action == RA_NONE || (!haveKey && action != RA_CLOSE)) {
        if (n)
            memset(text, 0, n);
        action = RA_NONE;
        return false;
    }
    return true;
}

bool sendBody(const char *p, const char *end, int &channel, bool &room, uint8_t key[6], char *text, size_t n, bool &tooLong)
{
    long ch = -1;
    bool haveText = false, bad = false, haveC = false;
    room = tooLong = false;
    channel = -1;
    if (n)
        text[0] = 0;
    const bool parsed = object(p, end, [&](const Value &k, const Value &v) {
        if (is(k, "c")) {
            haveC = true;
            const double d = number(v, NAN);
            ch = v.kind == 'n' && d == floor(d) ? integer(v, 0, 255, -1) : -1; // 1.5 is no channel
            bad |= ch < 0;
        } else if (is(k, "r"))
            bad |= !(room = hex(v, key, 6));
        else if (is(k, "text")) {
            haveText = n && hxparse::text(v, text, n);
            tooLong = !haveText;
        }
    });
    if (!parsed || bad || haveC == room)
        return tooLong = false, false;
    if (tooLong || !haveText || !text[0])
        return tooLong = true, false;
    channel = room ? -1 : (int)ch;
    return true;
}

namespace
{
// a whole number in [lo, hi], nothing else (1.5, "9", 1e30 and NaN are not)
bool whole(const Value &v, long lo, long hi, long &out)
{
    if (v.kind != 'n')
        return false;
    const double d = number(v, NAN);
    if (!isfinite(d) || d != floor(d) || d < lo || d > hi)
        return false;
    out = (long)d;
    return true;
}
} // namespace

bool settingsBody(const char *p, const char *end, Settings &out)
{
    out = Settings();
    bool bad = false, seenName = false, seenRadio = false, seenHash = false, seenFeed = false;
    const bool parsed = object(p, end, [&](const Value &k, const Value &v) {
        if (bad)
            return;
        if (is(k, "name")) {
            if (seenName || v.kind != 's' || !text(v, out.name, sizeof(out.name))) {
                bad = true;
                return;
            }
            seenName = true;
            bool any = false;
            for (const char *c = out.name; *c; c++)
                any |= *c != ' ';
            bad |= !any;
            out.hasName = !bad;
        } else if (is(k, "radio")) {
            if (seenRadio || v.kind != 'o') {
                bad = true;
                return;
            }
            seenRadio = true;
            const char *q = v.p;
            bool f = false, b = false, s = false, c = false, t = false;
            const bool ok = object(q, v.p + v.n, [&](const Value &rk, const Value &rv) {
                long n = 0;
                if (is(rk, "freq") && !f) {
                    const double d = rv.kind == 'n' ? number(rv, NAN) : NAN;
                    f = isfinite(d) && d >= 150 && d <= 2500;
                    out.freq = (float)d;
                    bad |= !f;
                } else if (is(rk, "bw") && !b) {
                    static const double BW[] = {7.8, 10.4, 15.6, 20.8, 31.25, 41.7, 62.5, 125, 203.125, 250, 406.25, 500};
                    const double d = rv.kind == 'n' ? number(rv, NAN) : NAN;
                    for (double w : BW)
                        if (isfinite(d) && fabs(d - w) < 0.01)
                            b = true, out.bw = (float)w;
                    bad |= !b;
                } else if (is(rk, "sf") && !s) {
                    s = whole(rv, 5, 12, n);
                    out.sf = (uint8_t)n;
                    bad |= !s;
                } else if (is(rk, "cr") && !c) {
                    c = whole(rv, 5, 8, n);
                    out.cr = (uint8_t)n;
                    bad |= !c;
                } else if (is(rk, "tx") && !t) {
                    t = whole(rv, -9, 30, n);
                    out.tx = (int8_t)n;
                    bad |= !t;
                } else
                    bad = true; // a field twice, or one we don't know: not guessed at
            });
            bad |= !ok || !(f && b && s && c && t);
            out.hasRadio = !bad;
        } else if (is(k, "hash")) {
            long n = 0;
            if (seenHash || !whole(v, 0, 2, n)) {
                bad = true;
                return;
            }
            seenHash = true;
            out.hash = (int8_t)n;
        } else if (is(k, "feed")) {
            if (seenFeed || v.kind != 'b') {
                bad = true;
                return;
            }
            seenFeed = true;
            out.feed = *v.p == 't' ? 1 : 0;
        } else if (is(k, "gps")) {
            if (out.gps >= 0 || v.kind != 'b') {
                bad = true;
                return;
            }
            out.gps = *v.p == 't' ? 1 : 0;
        } else if (is(k, "battFull")) {
            if (out.battFull >= 0 || v.kind != 'b') {
                bad = true;
                return;
            }
            out.battFull = *v.p == 't' ? 1 : 0;
        } else if (is(k, "feedServer")) {
            // an empty string is a real value here (text() may refuse it), so it is told apart first
            if (out.hasServer || v.kind != 's' || (v.n && !text(v, out.server, sizeof(out.server)))) {
                bad = true;
                return;
            }
            out.hasServer = true;
            for (const char *c = out.server; *c; c++)
                bad |= (unsigned char)*c <= 0x20 || (unsigned char)*c >= 0x7f || *c == '"' || *c == '\\';
        } else if (is(k, "feedRegion")) {
            char typed[64] = "";
            static_assert(sizeof(out.region) == hxregion::TEXT_MAX, "a region list must fit");
            if (out.hasRegion || v.kind != 's' || (v.n && !text(v, typed, sizeof(typed))) || !hxregion::clean(typed, out.region)) {
                bad = true;
                return;
            }
            out.hasRegion = true;
        }
    });
    if ((out.hasServer || out.hasRegion) && (out.hasName || out.hasRadio || out.hash >= 0))
        bad = true;
    const bool others = out.hasName || out.hasRadio || out.hasServer || out.hasRegion || out.hash >= 0 || out.feed >= 0;
    if (!parsed || bad || others + (out.gps >= 0) + (out.battFull >= 0) != 1) { // nothing at all, or the GPS or the battery together with something else
        out = Settings();
        return false;
    }
    return true;
}

bool chqBody(const char *p, const char *end, uint8_t &op, int &num, char *text, size_t n, double &la, double &lo)
{
    char o[8] = "";
    int seenOp = 0, seenN = 0, seenS = 0, seenLa = 0, seenLo = 0;
    bool bad = false;
    op = CHQ_NONE, num = 0, la = lo = NAN;
    if (n)
        text[0] = 0;
    const bool parsed = object(p, end, [&](const Value &k, const Value &v) {
        if (is(k, "op"))
            bad |= seenOp++ || !hxparse::text(v, o, sizeof(o));
        else if (is(k, "n")) {
            const double d = number(v, NAN);
            const long x = v.kind == 'n' && d == floor(d) ? integer(v, 0, 15, -1) : -1;
            bad |= seenN++ || x < 0;
            num = (int)(x < 0 ? 0 : x);
        } else if (is(k, "s"))
            bad |= seenS++ || !n || !hxparse::text(v, text, n);
        else if (is(k, "la")) {
            la = v.kind == 'n' ? number(v, NAN) : NAN;
            bad |= seenLa++ || !(la >= -90 && la <= 90);
        } else if (is(k, "lo")) {
            lo = v.kind == 'n' ? number(v, NAN) : NAN;
            bad |= seenLo++ || !(lo >= -180 && lo <= 180);
        }
    });
    static const char *const names[] = {"", "status", "help", "pos", "quick", "answer", "mark", "unmark", "beacon", "auto", "repeat"};
    for (uint8_t i = 1; i < sizeof(names) / sizeof(names[0]) && !bad; i++)
        if (!strcmp(o, names[i]))
            op = i;
    bad |= seenLa != seenLo || (seenLa && op != CHQ_MARK);
    if (!parsed || bad || op == CHQ_NONE) {
        op = CHQ_NONE, num = 0, la = lo = NAN;
        if (n)
            text[0] = 0;
        return false;
    }
    return true;
}

bool advertBody(const char *p, const char *end, bool &flood)
{
    int seen = 0;
    bool bad = false;
    flood = false;
    const bool parsed = object(p, end, [&](const Value &k, const Value &v) {
        if (!is(k, "flood"))
            return; // anything else is left alone
        if (seen++ || v.kind != 'b') {
            bad = true;
            return;
        }
        flood = v.p[0] == 't';
    });
    if (!parsed || bad || seen != 1) {
        flood = false;
        return false;
    }
    return true;
}

bool reachBody(const char *p, const char *end, char *kind, size_t kn, char *arg, size_t an, int &days)
{
    int k1 = 0, a1 = 0, d1 = 0;
    bool bad = false;
    days = 0;
    kind[0] = arg[0] = 0;
    const bool parsed = object(p, end, [&](const Value &k, const Value &v) {
        if (is(k, "k"))
            bad = bad || k1++ || !text(v, kind, kn);
        else if (is(k, "a"))
            bad = bad || a1++ || !text(v, arg, an);
        else if (is(k, "d")) {
            const long d = integer(v, 0, 7, -1);
            bad = bad || d1++ || d < 0;
            days = d < 0 ? 0 : (int)d;
        }
    });
    if (!parsed || bad || k1 != 1 || a1 != 1) {
        kind[0] = arg[0] = 0;
        days = 0;
        return false;
    }
    return true;
}

bool traceBody(const char *p, const char *end, uint8_t codes[16], int &n)
{
    int seen = 0;
    bool bad = false;
    n = 0;
    const bool parsed = object(p, end, [&](const Value &k, const Value &v) {
        if (!is(k, "p"))
            return;
        if (seen++ || v.kind != 's' || !v.n || v.n > 32 || v.n % 2 || !hex(v, codes, v.n / 2))
            bad = true;
        else
            n = (int)(v.n / 2);
    });
    if (!parsed || bad || seen != 1) {
        n = 0;
        return false;
    }
    return true;
}
} // namespace hxparse
