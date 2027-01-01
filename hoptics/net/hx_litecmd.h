// Hoptics-MC Lite: the few commands a bare board takes over its USB port ("hx ssid MyNet"), kept free of the Arduino
// core so the PC tests run the same code (harness/parse). A bare Heltec V4 has no keyboard, so the Wi-Fi name and
// password are typed on a computer and sent down the cable: nothing goes over the air. MIT licence.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "hx_region.h"

namespace hxlitecmd
{
// one line from the port, a byte at a time. A line longer than the buffer is dropped whole (up to its end), never cut
// short and run as something else
struct Line {
    char buf[112] = "";
    uint8_t n = 0;
    bool over = false;
    // true: buf holds a finished line (without its end-of-line); call clear() once it has been used
    bool feed(char c)
    {
        if (c == '\r' || c == '\n') {
            const bool ready = !over && n > 0;
            over = false;
            if (!ready)
                n = 0, buf[0] = 0;
            return ready;
        }
        if (over)
            return false;
        if (n >= sizeof(buf) - 1) { // too long: forget it, and the rest of it
            over = true;
            clear();
            return false;
        }
        buf[n++] = c;
        buf[n] = 0;
        return false;
    }
    void clear() // wipes what was typed (a password may be in it); the compiler may not drop a wipe through a volatile
    {
        volatile char *p = buf;
        for (size_t i = 0; i < sizeof(buf); i++)
            p[i] = 0;
        n = 0;
    }
};

enum Cmd : uint8_t { NONE, HELP, STATUS, SSID, PASS, WEB_ON, WEB_OFF, NEWPIN, TZ, FEED_ON, FEED_OFF, FEED_SERVER, FEED_REGION, GPS, UNKNOWN };

// which command a line is, and where its text starts (SSID, PASS: everything after the one space, spaces included).
// NONE: not ours (no "hx" in front), to be ignored without an answer. UNKNOWN: ours, but no such command
inline Cmd parse(const char *line, const char *&arg)
{
    arg = "";
    if (!line || strncmp(line, "hx", 2) || (line[2] && line[2] != ' '))
        return NONE;
    const char *p = line + 2;
    if (*p == ' ')
        p++;
    static const struct {
        const char *word;
        Cmd cmd;
        bool text;
    } all[] = {{"help", HELP, false},     {"status", STATUS, false},   {"ssid", SSID, true},      {"pass", PASS, true},
               {"web on", WEB_ON, false}, {"web off", WEB_OFF, false}, {"newpin", NEWPIN, false}, {"tz", TZ, true},
               {"feed on", FEED_ON, false}, {"feed off", FEED_OFF, false}, {"feed server", FEED_SERVER, true},
               {"feed region", FEED_REGION, true}, {"gps", GPS, false},
               {"", HELP, false}};
    for (const auto &c : all) {
        const size_t n = strlen(c.word);
        if (strncmp(p, c.word, n))
            continue;
        if (!p[n])
            return c.cmd;
        if (c.text && p[n] == ' ') {
            arg = p + n + 1;
            return c.cmd;
        }
    }
    return UNKNOWN;
}

// printable bytes only (UTF-8 passes): no control characters in a name or password
inline bool printable(const char *s)
{
    for (; *s; s++)
        if ((unsigned char)*s < 0x20 || *s == 0x7f)
            return false;
    return true;
}
// "hx tz -480": the time zone as minutes east of UTC (what a browser knows), -720 to 840 in quarter hours. False: not
// a number in that range, and out is left alone
inline bool tzMinutes(const char *s, int &out)
{
    if (!s || !*s)
        return false;
    const bool neg = *s == '-';
    if (neg || *s == '+')
        s++;
    int v = 0, digits = 0;
    for (; *s >= '0' && *s <= '9'; s++, digits++)
        if (digits >= 3) // 840 at most: a fourth digit is already out of range (and v can't overflow)
            return false;
        else
            v = v * 10 + (*s - '0');
    if (*s || !digits)
        return false;
    v = neg ? -v : v;
    if (v < -720 || v > 840 || v % 15)
        return false;
    out = v;
    return true;
}
// "hx feed server scope.sacmesh.org": a CoreScope address, 1 to 95 plain characters with no spaces (the radio still
// checks its shape before keeping it, hxfeed::splitUrl)
inline bool okFeedServer(const char *s)
{
    if (!s || !*s || strlen(s) >= 96)
        return false;
    for (; *s; s++)
        if ((unsigned char)*s <= 0x20 || (unsigned char)*s >= 0x7f)
            return false;
    return true;
}
// "hx feed region SMF" or "SMF,RNO": out as it is saved. "all" is every region (out empty). False: neither
inline bool feedRegion(const char *s, char out[hxregion::TEXT_MAX])
{
    out[0] = 0;
    if (!s || !*s)
        return false;
    if (!strcmp(s, "all") || !strcmp(s, "ALL")) // ALL is also an airport (Albenga): here it means every region
        return true;
    return hxregion::clean(s, out) && out[0];
}
inline bool okSsid(const char *s) { return s && s[0] && strlen(s) <= 32 && printable(s); }
// WPA passwords are 8 to 63 characters; none at all is an open network
inline bool okPass(const char *s) { return s && (!s[0] || (strlen(s) >= 8 && strlen(s) <= 63)) && printable(s); }
} // namespace hxlitecmd
