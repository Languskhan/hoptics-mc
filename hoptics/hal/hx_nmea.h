// The GPS receiver's text, checked before the NMEA library (MicroNMEA) sees any of it. The receiver is an outside
// device on a socket: every byte is treated as hostile (SECURITY.md). MicroNMEA checks the checksum but not the number
// of fields, their lengths or their ranges, and marks a fix valid before it has read the position.
//
// Gate collects one line and hands it on only when all of it is well-formed; anything else is dropped whole, never
// trimmed or clamped. The rules are the Cardputer Zero's (zero/hx_gps.cpp), made strict where MicroNMEA reads fixed
// widths. Plain C++ with no Arduino calls and no allocation: harness/nmea tests it, harness/fuzz/fuzz_nmea.cpp fuzzes
// it. The dashboard builds use the same file from m7/src (harness/nmea/run.sh fails if the two differ). MIT licence.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace hxnmea
{
constexpr size_t MAX_LINE = 99;  // MicroNMEA's buffer (100 with its end); the standard's own limit is 82
constexpr int MAX_FIELDS = 32;   // the ID included

struct Field {
    const char *s;
    size_t n;
};

inline bool digits(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (s[i] < '0' || s[i] > '9')
            return false;
    return true;
}
inline int two(const char *s) { return (s[0] - '0') * 10 + (s[1] - '0'); }

// 1 to maxInt digits, then maybe a point and up to maxFrac more. Nothing else: no sign, no exponent, no spaces
inline bool number(Field f, size_t minInt, size_t maxInt, size_t maxFrac)
{
    size_t i = 0;
    while (i < f.n && f.s[i] >= '0' && f.s[i] <= '9')
        i++;
    if (i < minInt || i > maxInt)
        return false;
    if (i == f.n)
        return true;
    return f.s[i] == '.' && f.n - i - 1 <= maxFrac && digits(f.s + i + 1, f.n - i - 1);
}
inline bool numberOrEmpty(Field f, size_t maxInt, size_t maxFrac) { return !f.n || number(f, 1, maxInt, maxFrac); }

// hhmmss.ss or .sss, or empty. MicroNMEA steps over nine characters whatever is there, so a shorter time would make it
// read the next field from the wrong place
inline bool timeOk(Field f)
{
    if (!f.n)
        return true;
    return f.n >= 9 && f.n <= 10 && digits(f.s, 6) && f.s[6] == '.' && digits(f.s + 7, f.n - 7) && two(f.s) <= 23 &&
           two(f.s + 2) <= 59 && two(f.s + 4) <= 60;
}
inline bool dateOk(Field f) // ddmmyy, or empty
{
    return !f.n || (f.n == 6 && digits(f.s, 6) && two(f.s) >= 1 && two(f.s) <= 31 && two(f.s + 2) >= 1 && two(f.s + 2) <= 12);
}

// ddmm.mmmm (latitude) or dddmm.mmmm (longitude) with its hemisphere; both empty is allowed only without a fix
inline bool coordOk(Field v, Field h, bool lat, bool fix)
{
    if (!v.n && !h.n)
        return !fix;
    const size_t w = lat ? 2 : 3;
    if (h.n != 1 || !(lat ? (h.s[0] == 'N' || h.s[0] == 'S') : (h.s[0] == 'E' || h.s[0] == 'W')) || !number(v, w + 2, w + 2, 8))
        return false;
    int deg = 0;
    for (size_t i = 0; i < w; i++)
        deg = deg * 10 + (v.s[i] - '0');
    const int min = two(v.s + w), most = lat ? 90 : 180;
    if (min > 59 || deg > most)
        return false;
    if (deg < most)
        return true;
    for (size_t i = w; i < v.n; i++) // exactly 90 or 180: nothing past it
        if (v.s[i] != '0' && v.s[i] != '.')
            return false;
    return true;
}

// $xxGGA: time, lat, N/S, lon, E/W, quality, satellites, HDOP, altitude, M, geoid, M, age, station
inline bool ggaOk(const Field *f, int n)
{
    if (n != 15 || f[6].n != 1 || f[6].s[0] < '0' || f[6].s[0] > '8')
        return false;
    const bool fix = f[6].s[0] != '0';
    Field alt = f[9];
    if (alt.n && alt.s[0] == '-')
        alt.s++, alt.n--;
    return timeOk(f[1]) && coordOk(f[2], f[3], true, fix) && coordOk(f[4], f[5], false, fix) && numberOrEmpty(f[7], 2, 0) &&
           (f[7].n < 2 || two(f[7].s) <= 64) && numberOrEmpty(f[8], 4, 3) && (f[9].n ? number(alt, 1, 5, 4) : true);
}

// $xxRMC: time, A/V, lat, N/S, lon, E/W, speed, course, date, variation, E/W, then mode and status on newer receivers
inline bool rmcOk(const Field *f, int n)
{
    if (n < 12 || n > 14 || f[2].n != 1 || (f[2].s[0] != 'A' && f[2].s[0] != 'V'))
        return false;
    const bool fix = f[2].s[0] == 'A';
    return timeOk(f[1]) && coordOk(f[3], f[4], true, fix) && coordOk(f[5], f[6], false, fix) && numberOrEmpty(f[7], 4, 4) &&
           numberOrEmpty(f[8], 3, 4) && dateOk(f[9]);
}

inline int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

// One whole line without its line end: "$" ... "*hh"
inline bool lineOk(const char *s, size_t n)
{
    if (!s || n < 10 || n > MAX_LINE || s[0] != '$' || s[n - 3] != '*')
        return false;
    uint8_t sum = 0;
    for (size_t i = 1; i < n - 3; i++) {
        if (s[i] < 0x20 || s[i] > 0x7e || s[i] == '$' || s[i] == '*')
            return false;
        sum ^= (uint8_t)s[i];
    }
    const int hi = hexv(s[n - 2]), lo = hexv(s[n - 1]);
    if (hi < 0 || lo < 0 || sum != hi * 16 + lo)
        return false;
    Field f[MAX_FIELDS];
    int c = 0;
    const char *from = s + 1, *end = s + n - 3;
    for (const char *p = from;; p++) {
        if (p != end && *p != ',')
            continue;
        if (c == MAX_FIELDS)
            return false;
        f[c++] = {from, (size_t)(p - from)};
        if (p == end)
            break;
        from = p + 1;
    }
    if (c < 2 || f[0].n != 5) // two letters for the system, three for the sentence; makers' own ($P...) aren't used
        return false;
    for (size_t i = 0; i < 5; i++)
        if (!((f[0].s[i] >= 'A' && f[0].s[i] <= 'Z') || (f[0].s[i] >= '0' && f[0].s[i] <= '9')))
            return false;
    if (!memcmp(f[0].s + 2, "GGA", 3))
        return ggaOk(f, c);
    if (!memcmp(f[0].s + 2, "RMC", 3))
        return rmcOk(f, c);
    return true; // the others (GSA, GSV, VTG...) only count as "the receiver is understood"; GSA's one digit is checked where it is read
}

class Gate
{
  public:
    enum Got : uint8_t { More, Good, Bad };
    // One byte in. Good: line() is a whole checked sentence. Bad: a line ended and was dropped.
    Got feed(char c)
    {
        if (c == '\r' || c == '\n' || c == '\0') {
            const size_t len = n;
            const bool bad = over;
            n = 0;
            over = false;
            if (!len && !bad)
                return More; // an empty line, or the second half of \r\n
            buf[len] = '\0';
            return !bad && lineOk(buf, len) ? Good : Bad;
        }
        if (n < MAX_LINE)
            buf[n++] = c;
        else
            over = true; // too long: all of it is dropped at its end
        return More;
    }
    const char *line(void) const { return buf; }

  private:
    char buf[MAX_LINE + 1] = {};
    uint8_t n = 0;
    bool over = false;
};
} // namespace hxnmea
