// Hoptics-MC: the small text work the web server and the backups need, kept free of the Arduino core so the PC tests
// run the same code (harness/parse): a path on the card as the page sends it, the URL's %-escapes, and JSON read one
// object at a time (the page's requests and the backup files are flat objects and arrays of them). MIT licence.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>

namespace hxparse
{
// %xx undone ('+' stays '+': the page encodes with encodeURIComponent). False: it doesn't fit, a % is broken, or the
// result would hold a NUL
bool urlDecode(const char *in, char *out, size_t n);
// a path on the card from the page, made plain: "/" or "/name/name". Refused (false): not starting with '/', a name
// that is "." or "..", or ends in a dot or a space (FAT drops those, so it would be another file), control characters,
// a backslash or one of :*?"<>| (not allowed on FAT), a name over 255 bytes, or the whole not fitting in n.
// Repeated and trailing slashes are dropped
bool cleanPath(const char *in, char *out, size_t n);
const char *baseName(const char *path); // the last name in a clean path ("" for "/")

// ---- JSON
struct Value {
    const char *p = nullptr; // where it starts (a string: just after its opening quote)
    size_t n = 0;            // how long (a string: up to its closing quote, escapes still in)
    char kind = 0;           // 's' string, 'n' number, 'o' object, 'a' array, 'b' true or false, 'z' null
};
const char *ws(const char *p, const char *end);
// one value at p (no spaces before it): what it is, and the character after it; nullptr: not JSON (or nested deeper
// than 16)
const char *value(const char *p, const char *end, Value &v);
bool is(const Value &key, const char *name); // a key (as read, escapes not undone) is this name
bool text(const Value &v, char *out, size_t n); // a string, decoded to UTF-8; false: not a string, or too long
double number(const Value &v, double def);      // a number (def if it isn't one)
// a whole number in [lo, hi]: def when it isn't a number, isn't finite or is out of range (a cast of 1e30 to an int is
// undefined in C++, so a backup file can't set a field to whatever that cast happens to give)
long integer(const Value &v, long lo, long hi, long def);
// a whole number in [0, 4294967295] (long is 32 bits on the ESP32, so integer() can't reach the top half): def otherwise
uint32_t u32(const Value &v, uint32_t def);
bool hex(const Value &v, uint8_t *out, size_t n); // a string of exactly 2n hex digits
// a Host header that names this node on the local network: an IP address, a one-word name, or a name under .local,
// .lan, .home, .home.arpa, .internal or .localdomain (the port ignored). Anything else is a name on the internet: a
// website pointing its own name at the node (DNS rebinding) to try PINs from a visitor's browser. No header: true
bool localHost(const char *host);
// the JSON string whose opening quote is just before p, decoded to UTF-8 (\n, \t and control characters become
// spaces, \uXXXX and surrogate pairs become UTF-8, half a pair becomes U+FFFD). False: too long for out, it never ends, or a
// \u isn't followed by four hex digits
bool jsonText(const char *p, char *out, size_t n);
// s as a JSON string. Text from the radio is strangers' text: quotes, backslashes, control characters and <>& are
// escaped, so it can only ever be a string in the page
void jsonString(std::string &o, const char *s);

// the object at p (spaces before it allowed): f(key, value) for each field, in order; p ends just after it
template <class F> bool object(const char *&p, const char *end, F &&f)
{
    p = ws(p, end);
    if (p >= end || *p != '{')
        return false;
    p = ws(p + 1, end);
    if (p < end && *p == '}')
        return ++p, true;
    for (;;) {
        Value k, v;
        p = value(p, end, k);
        if (!p || k.kind != 's')
            return false;
        p = ws(p, end);
        if (p >= end || *p != ':')
            return false;
        p = value(ws(p + 1, end), end, v);
        if (!p)
            return false;
        f(k, v);
        p = ws(p, end);
        if (p < end && *p == ',') {
            p = ws(p + 1, end);
            continue;
        }
        if (p < end && *p == '}')
            return ++p, true;
        return false;
    }
}

// the array at p: f(value) for each element, in order; p ends just after it
template <class F> bool array(const char *&p, const char *end, F &&f)
{
    p = ws(p, end);
    if (p >= end || *p != '[')
        return false;
    p = ws(p + 1, end);
    if (p < end && *p == ']')
        return ++p, true;
    for (;;) {
        Value v;
        p = value(p, end, v);
        if (!p)
            return false;
        f(v);
        p = ws(p, end);
        if (p < end && *p == ',') {
            p = ws(p + 1, end);
            continue;
        }
        if (p < end && *p == ']')
            return ++p, true;
        return false;
    }
}

// ---- the page's requests (whole bodies, NUL not needed: [p, end))
// POST /api/remote: {"a":"<action>","k":"<12 hex>","pw":"..." or "x":"..."}. action: 1 login, 2 status, 3 neigh,
// 4 acl, 5 telem, 6 cmd, 7 close (0: none of these). False: not that shape, an unknown action, a bad key, a text too
// long for text (n bytes), or no key (only close needs none). text is wiped on false: it may hold a password
enum RemoteAct : uint8_t { RA_NONE, RA_LOGIN, RA_STATUS, RA_NEIGH, RA_ACL, RA_TELEM, RA_CMD, RA_CLOSE };
bool remoteBody(const char *p, const char *end, uint8_t &action, uint8_t key[6], char *text, size_t n);
// POST /api/send: {"c":<channel 0-255>,"text":"..."} or {"r":"<room's 12 hex>","text":"..."}: exactly one of c and
// r, c a whole number in range (256 must not wrap to 0, Public). False: bad request; tooLong: the text didn't fit or
// is empty
bool sendBody(const char *p, const char *end, int &channel, bool &room, uint8_t key[6], char *text, size_t n, bool &tooLong);
// POST /api/settings: {"name":"...","radio":{"freq":909.875,"bw":62.5,"sf":9,"cr":5,"tx":22},"hash":1}, each part
// optional but at least one there. name: 1-31 bytes of UTF-8, not only spaces. radio: all five fields, freq 150-2500
// MHz, bw one of LoRa's bandwidths, sf 5-12, cr 5-8, tx -9 to 30 dBm (the board's own limit is checked when it is
// applied). hash: the path hash size, 0-2 (1, 2 or 3 bytes). feed: true or false, the node's own connection to the live
// feed. feedServer: the CoreScope server's address, up to 95 plain characters with no spaces, quotes or backslashes, ""
// to remove it (its shape is checked when it is applied); on its own or with feed only, so a refused address can't
// leave half a change behind. feedRegion: "SMF" or "SMF,RNO", only those regions' observers, "" for all (hx_region.h);
// on its own, or with feedServer or feed. A field given twice, or of the wrong kind: false
struct Settings {
    bool hasName = false, hasRadio = false, hasServer = false;
    char server[96] = "";
    bool hasRegion = false;
    char region[32] = ""; // hxregion::TEXT_MAX, tidied up
    char name[32] = "";
    float freq = 0, bw = 0;
    uint8_t sf = 0, cr = 0;
    int8_t tx = 0;
    int8_t hash = -1; // -1: not given
    int8_t feed = -1; // -1: not given, 0 off, 1 on
    int8_t gps = -1;  // the same, for the attached GPS module; only ever on its own
    int8_t battFull = -1; // the battery is full now (1), or undo that calibration (0); only ever on its own
};
bool settingsBody(const char *p, const char *end, Settings &out);
// POST /api/reach: {"k":"<lookup>","a":"<its hash, key, codes or name>","d":<days 0-7>} (d may be left out). Only the
// shape is checked here; hxreach::reachPath decides what each lookup may hold. False: not that, or one is too long
bool reachBody(const char *p, const char *end, char *kind, size_t kn, char *arg, size_t an, int &days);
// POST /api/trace: {"p":"<2 hex digits for each of 1-16 repeaters, there and back>"}. n: how many
bool traceBody(const char *p, const char *end, uint8_t codes[16], int &n);
// POST /api/advert: {"flood":true} (out to the whole mesh) or {"flood":false} (zero hop: only nodes in direct range).
// False: not that shape, or flood given twice or not true/false
bool advertBody(const char *p, const char *end, bool &flood);
// POST /api/chq: {"op":"status","n":1}, {"op":"help","s":"note"} and the like: the Team tab's actions (Chasqui). op:
// status, help, pos, quick, answer, mark, unmark, beacon, auto, repeat (CHQ_*); n a whole number 0-15; s text of up
// to n bytes. False: not that shape, an unknown op, n out of range or not whole, s too long, a key given twice
enum ChqOp : uint8_t { CHQ_NONE, CHQ_STATUS, CHQ_HELP, CHQ_POS, CHQ_QUICK, CHQ_ANSWER, CHQ_MARK, CHQ_UNMARK, CHQ_BEACON, CHQ_AUTO, CHQ_REPEAT };
// la, lo: where a "mark" goes, both or neither (NAN: at this radio's own position), never with another action
bool chqBody(const char *p, const char *end, uint8_t &op, int &num, char *text, size_t n, double &la, double &lo);
} // namespace hxparse
