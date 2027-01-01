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

// ---- a name as one font can draw it. Names on the mesh use "fancy" letters (𝒛 𝟞 ᴋ Ɲ Ⓐ 🅰 Ｚ) that no font on the
// boards has, and LVGL draws each one as an empty box. A character the font lacks becomes the plain letter it is made
// to look like, a mark that only shapes the one before it (emoji variation, joiner, skin tone) is left out, and
// anything else the font can't draw is dropped rather than shown as a box.

// the plain ASCII letter or digit a styled one stands for, 0 if none
inline uint32_t plainOf(uint32_t c)
{
    static const char AZ[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    if (c >= 0x1D400 && c <= 0x1D6A3) // Mathematical Alphanumeric letters: 13 styles of A-Z a-z (bold, script, ...)
        return (uint32_t)AZ[(c - 0x1D400) % 52];
    if (c >= 0x1D7CE && c <= 0x1D7FF) // and 5 styles of 0-9
        return '0' + (c - 0x1D7CE) % 10;
    if (c >= 0xFF01 && c <= 0xFF5E) // full width
        return c - 0xFEE0;
    if (c >= 0x24B6 && c <= 0x24CF) // Ⓐ-Ⓩ
        return 'A' + (c - 0x24B6);
    if (c >= 0x24D0 && c <= 0x24E9) // ⓐ-ⓩ
        return 'a' + (c - 0x24D0);
    if (c >= 0x2460 && c <= 0x2468) // ①-⑨
        return '1' + (c - 0x2460);
    if (c == 0x24EA)
        return '0';
    if ((c >= 0x1F130 && c <= 0x1F149) || (c >= 0x1F150 && c <= 0x1F169) || (c >= 0x1F170 && c <= 0x1F189))
        return 'A' + (c - 0x1F130) % 0x20; // squared, negative circled and negative squared A-Z
    if (c >= 0x1F1E6 && c <= 0x1F1FF) // regional indicators (flag halves)
        return 'A' + (c - 0x1F1E6);
    static const uint16_t LOOK[][2] = { // small capitals and hooked letters, sorted
        {0x0180, 'b'}, {0x0181, 'B'}, {0x0187, 'C'}, {0x0188, 'c'}, {0x018A, 'D'}, {0x0191, 'F'}, {0x0192, 'f'}, {0x0193, 'G'},
        {0x0197, 'I'}, {0x0198, 'K'}, {0x0199, 'k'}, {0x019A, 'l'}, {0x019D, 'N'}, {0x019E, 'n'}, {0x019F, 'O'}, {0x01A4, 'P'},
        {0x01A5, 'p'}, {0x01AB, 't'}, {0x01AC, 'T'}, {0x01AD, 't'}, {0x01AE, 'T'}, {0x01B2, 'V'}, {0x01B3, 'Y'}, {0x01B4, 'y'},
        {0x01B5, 'Z'}, {0x01B6, 'z'}, {0x0253, 'b'}, {0x0257, 'd'}, {0x0260, 'g'}, {0x0262, 'G'}, {0x0266, 'h'}, {0x0268, 'i'},
        {0x026A, 'I'}, {0x0272, 'n'}, {0x0274, 'N'}, {0x0280, 'R'}, {0x0288, 't'}, {0x028B, 'v'}, {0x028F, 'Y'}, {0x0290, 'z'},
        {0x0299, 'B'}, {0x029C, 'H'}, {0x029F, 'L'}, {0x1D00, 'A'}, {0x1D03, 'B'}, {0x1D04, 'C'}, {0x1D05, 'D'}, {0x1D07, 'E'},
        {0x1D0A, 'J'}, {0x1D0B, 'K'}, {0x1D0C, 'L'}, {0x1D0D, 'M'}, {0x1D0E, 'N'}, {0x1D0F, 'O'}, {0x1D18, 'P'}, {0x1D1B, 'T'},
        {0x1D1C, 'U'}, {0x1D20, 'V'}, {0x1D21, 'W'}, {0x1D22, 'Z'}, {0xA730, 'F'}, {0xA731, 'S'}};
    size_t lo = 0, hi = sizeof(LOOK) / sizeof(LOOK[0]);
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (LOOK[mid][0] == c)
            return LOOK[mid][1];
        if (LOOK[mid][0] < c)
            lo = mid + 1;
        else
            hi = mid;
    }
    return 0;
}
// a mark that only changes the character before it: nothing to show on its own
inline bool markOnly(uint32_t c)
{
    return (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0x200B && c <= 0x200F) || (c >= 0x2060 && c <= 0x2064) || c == 0x20E3 ||
           (c >= 0x0300 && c <= 0x036F) || (c >= 0x1F3FB && c <= 0x1F3FF) || (c >= 0xE0000 && c <= 0xE007F);
}
// s as a font can draw it: has(cp) says whether the font has a character. Malformed UTF-8 is dropped. Runs of spaces
// become one, and spaces or a lone separator (· - | •) left at either end go. Empty: nothing in it could be drawn
template <class Has> std::string drawable(const char *s, Has &&has)
{
    std::string o;
    if (!s)
        return o;
    const unsigned char *p = (const unsigned char *)s;
    for (size_t i = 0; p[i];) {
        const unsigned char c = p[i];
        size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        uint32_t cp = len == 1 ? c : len == 2 ? (c & 0x1Fu) : len == 3 ? (c & 0x0Fu) : (c & 0x07u);
        for (size_t k = 1; k < len; k++) {
            if ((p[i + k] & 0xC0) != 0x80) { // includes the NUL: never reads past it
                len = 0;
                break;
            }
            cp = (cp << 6) | (p[i + k] & 0x3Fu);
        }
        if (!len || (len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)) ||
            (cp >= 0xD800 && cp <= 0xDFFF)) { // malformed, overlong or a surrogate: one byte at a time
            i++;
            continue;
        }
        if (cp < 0x80) {
            if (cp >= 0x20 && cp != 0x7F && !(cp == ' ' && (o.empty() || o.back() == ' ')))
                o += (char)cp;
        } else if (has(cp))
            o.append((const char *)p + i, len);
        else if (!markOnly(cp)) {
            const uint32_t a = plainOf(cp);
            if (a)
                o += (char)a;
        }
        i += len;
    }
    for (bool cut = true; cut;) { // trim
        cut = false;
        while (!o.empty() && o.back() == ' ')
            o.pop_back(), cut = true;
        while (!o.empty() && o[0] == ' ')
            o.erase(0, 1), cut = true;
        static const char *const SEP[] = {"\xC2\xB7", "\xE2\x80\xA2", "-", "|"};
        for (const char *t : SEP) {
            const size_t n = strlen(t);
            if (o.size() > n && !o.compare(o.size() - n, n, t) && o[o.size() - n - 1] == ' ')
                o.resize(o.size() - n), cut = true;
            if (o.size() > n && !o.compare(0, n, t) && o[n] == ' ')
                o.erase(0, n), cut = true;
            if (o.size() == n && o == t)
                o.clear(), cut = true;
        }
    }
    return o;
}
} // namespace hxtext
