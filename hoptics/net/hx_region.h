// The live feed's region filter: which observers belong to the regions the owner picked. A CoreScope server can cover
// many regions, and its live messages say which observer heard a packet but not where that observer is. Its observer
// list (/api/observers) does: Scan reads that list as it arrives, a byte at a time, and keeps only the keys that
// match, so the list (100 KB and more) is never held in memory. Free of the Arduino core: the PC tests and the fuzzer
// run the same code.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace hxregion
{
constexpr size_t TEXT_MAX = 32; // the regions as text, "SMF" or "SMF,RNO": up to 8 codes of 3, and the NUL
constexpr int KEY_LEN = 6;      // bytes of an observer's public key that are kept
constexpr int MAX_KEYS = 256;   // observers a filter can hold

// what was typed -> "SMF,RNO": three letters or digits each, upper case, commas or spaces between. "" (or only
// spaces) is every region. False, with out empty, for anything else or more than 8 codes
inline bool clean(const char *s, char out[TEXT_MAX])
{
    out[0] = 0;
    if (!s)
        return false;
    size_t o = 0;
    while (true) {
        while (*s == ' ' || *s == ',')
            s++;
        if (!*s)
            break;
        char c[3];
        for (int i = 0; i < 3; i++, s++) {
            c[i] = *s >= 'a' && *s <= 'z' ? (char)(*s - 'a' + 'A') : *s;
            if (!((c[i] >= 'A' && c[i] <= 'Z') || (c[i] >= '0' && c[i] <= '9')))
                return out[0] = 0, false; // a NUL ends up here too, so s never passes the end
        }
        if ((*s && *s != ' ' && *s != ',') || o + (o ? 1 : 0) + 3 >= TEXT_MAX)
            return out[0] = 0, false;
        if (o)
            out[o++] = ',';
        memcpy(out + o, c, 3);
        out[o += 3] = 0;
    }
    return true;
}

// is code one of the regions (as clean() wrote them)? Upper or lower case
inline bool has(const char *regions, const char *code)
{
    char one[TEXT_MAX];
    if (!clean(code, one) || strlen(one) != 3)
        return false;
    for (const char *p = regions; strlen(p) >= 3; p += p[3] ? 4 : 3)
        if (!memcmp(p, one, 3))
            return true;
    return false;
}

inline int hexVal(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// Reads {"observers":[{"id":"<64 hex>","iata":"SMF",...},...]}. Only an observer's own id and iata count, not ones in
// an object inside it. done() is true once the whole document has closed: a list cut short is never used
class Scan
{
  public:
    Scan(const char *regions, uint8_t (*keys)[KEY_LEN], int max) : regions(regions), keys(keys), max(max) {}
    // the next byte. False: the text isn't a list this can read, stop
    bool feed(char c)
    {
        if (bad || (closed && !space(c)))
            return !(bad = true);
        if (inStr) {
            if (esc)
                esc = false, put('\\'); // no key or code has an escape in it: one that does matches nothing
            else if (c == '\\')
                esc = true;
            else if (c == '"') {
                inStr = false;
                endString();
            } else
                put(c);
            return true;
        }
        switch (c) {
        case '"':
            inStr = true, n = 0, over = false;
            break;
        case '[':
            if (++depth > 32)
                bad = true;
            if (!list)
                list = depth;
            break;
        case '{':
            if (++depth > 32)
                bad = true;
            if (inObserver())
                haveId = haveArea = false, value = false, name = F_OTHER;
            break;
        case ']':
        case '}':
            if (!depth)
                return !(bad = true);
            if (c == '}' && inObserver() && haveId && haveArea)
                add();
            if (c == ']' && depth == list)
                list = 0;
            closed = --depth == 0;
            break;
        case ':':
            if (inObserver())
                value = true;
            break;
        case ',':
            if (inObserver())
                value = false, name = F_OTHER;
            break;
        default:
            if (!depth && !space(c)) // "404 page not found"
                bad = true;
        }
        return !bad;
    }
    bool done() const { return closed && !bad; }
    int count() const { return found; }

  private:
    enum Name : uint8_t { F_OTHER, F_ID, F_IATA };
    const char *regions;
    uint8_t (*keys)[KEY_LEN];
    int max, found = 0, depth = 0, list = 0; // list: the depth inside the array being read, 0 outside one
    char s[16];                              // the start of the string being read (an id is only needed that far)
    uint8_t n = 0, key[KEY_LEN];
    Name name = F_OTHER;
    bool inStr = false, esc = false, over = false, value = false, haveId = false, haveArea = false, bad = false, closed = false;

    static bool space(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }
    bool inObserver() const { return list && depth == list + 1; }
    void put(char c)
    {
        if (n < sizeof(s) - 1)
            s[n++] = c;
        else
            over = true;
    }
    void endString()
    {
        if (!inObserver())
            return;
        s[n] = 0;
        if (!value)
            name = over ? F_OTHER : !strcmp(s, "id") ? F_ID : !strcmp(s, "iata") ? F_IATA : F_OTHER;
        else if (name == F_ID) {
            haveId = n >= 2 * KEY_LEN;
            for (int i = 0; i < KEY_LEN && haveId; i++) {
                const int a = hexVal(s[2 * i]), b = hexVal(s[2 * i + 1]);
                haveId = a >= 0 && b >= 0;
                key[i] = haveId ? (uint8_t)(a << 4 | b) : 0;
            }
        } else if (name == F_IATA)
            haveArea = !over && has(regions, s);
    }
    void add()
    {
        for (int i = 0; i < found; i++)
            if (!memcmp(keys[i], key, KEY_LEN))
                return;
        if (found < max)
            memcpy(keys[found++], key, KEY_LEN);
    }
};
} // namespace hxregion
