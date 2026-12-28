// Hoptics-MC: text from the mesh made safe to show. Channel messages, room posts, names and a repeater's command
// answers are strangers' bytes: MeshCore checks a direct message's text is UTF-8, but not a channel's. Header only,
// free of the Arduino core and LVGL, so the PC tests and the fuzzer run the same code. MIT licence.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string>

namespace hxtext
{
// s (up to max bytes, or to its NUL) as well-formed UTF-8 (RFC 3629): a byte that doesn't start a whole, shortest-form
// character, a surrogate or anything past U+10FFFF becomes U+FFFD; control characters and DEL become a space, except a
// newline when lines is true. A name (lines false) also loses what can make one line pretend to be another: the
// direction overrides and isolates (U+202A-202E, U+2066-2069) and the line and paragraph separators (U+2028, U+2029)
// become a space. Never reads past max bytes or the NUL; s may be null.
inline std::string clean(const char *s, size_t max, bool lines)
{
    std::string o;
    if (!s)
        return o;
    const unsigned char *p = (const unsigned char *)s;
    size_t n = 0;
    while (n < max && p[n])
        n++;
    o.reserve(n);
    static const char BAD[] = "\xEF\xBF\xBD"; // U+FFFD
    for (size_t i = 0; i < n;) {
        const unsigned char c = p[i];
        if (c < 0x80) {
            if (c == '\n' && lines)
                o += '\n';
            else
                o += (c < 0x20 || c == 0x7f) ? ' ' : (char)c;
            i++;
            continue;
        }
        size_t len;
        uint32_t cp, minCp;
        if (c >= 0xC2 && c <= 0xDF)
            len = 2, cp = c & 0x1F, minCp = 0x80;
        else if (c >= 0xE0 && c <= 0xEF)
            len = 3, cp = c & 0x0F, minCp = 0x800;
        else if (c >= 0xF0 && c <= 0xF4)
            len = 4, cp = c & 0x07, minCp = 0x10000;
        else {
            o += BAD; // a continuation byte on its own, 0xC0/0xC1 (always overlong) or 0xF5 and up
            i++;
            continue;
        }
        bool ok = i + len <= n;
        for (size_t k = 1; ok && k < len; k++) {
            if ((p[i + k] & 0xC0) != 0x80)
                ok = false;
            else
                cp = (cp << 6) | (p[i + k] & 0x3F);
        }
        if (ok && (cp < minCp || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)))
            ok = false;
        if (!ok) {
            o += BAD; // drop only the lead byte: what follows is read again on its own
            i++;
            continue;
        }
        if ((cp >= 0x80 && cp <= 0x9F) || // C1 controls
            (!lines && ((cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069) || cp == 0x2028 || cp == 0x2029)))
            o += ' ';
        else
            o.append((const char *)p + i, len);
        i += len;
    }
    return o;
}

// clean() into a fixed buffer of n bytes (n >= 1), cut between whole characters so it stays well-formed
inline void cleanInto(const char *s, size_t max, char *out, size_t n, bool lines)
{
    if (!out || !n)
        return;
    std::string c = clean(s, max, lines);
    if (c.size() > n - 1) {
        size_t cut = n - 1;
        while (cut && ((unsigned char)c[cut] & 0xC0) == 0x80)
            cut--;
        c.resize(cut);
    }
    memcpy(out, c.c_str(), c.size() + 1);
}
// A name as it goes inside a mention, @[Name]: no brackets or control characters, 32 characters at
// most. The name comes off the radio, so without this a sender could end the mention early, or
// carry a newline into the message and make one line pretend to be another. Run clean() first for
// well-formed UTF-8; this cuts on a character, never through a UTF-8 sequence.
inline std::string mention(const std::string &in)
{
    std::string o;
    unsigned chars = 0;
    for (unsigned char c : in) {
        if (c == '[' || c == ']' || c < 0x20 || c == 0x7F)
            continue;
        if ((c & 0xC0) != 0x80) {
            if (chars >= 32)
                break;
            chars++;
        }
        o += (char)c;
    }
    while (!o.empty() && o.back() == ' ')
        o.pop_back();
    return o;
}
} // namespace hxtext
