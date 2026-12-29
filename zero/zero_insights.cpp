// Hoptics Zero: the Insights charts' shared helpers (the charts themselves: zero_ins_flow.cpp, zero_ins_heat.cpp,
// zero_ins_quality.cpp)
#include "zero_insights.h"

namespace hz
{
namespace ins
{

std::string screenName(const std::string &s, size_t maxBytes)
{
    // well-formed UTF-8 only: control characters dropped (a name stays one line); a broken, overlong, surrogate or
    // past-U+10FFFF sequence becomes '?' (the fonts would draw it as a box). It stops one character past the cap,
    // so a 10 KB name costs no more than a short one, then cuts on a whole character and adds "..."
    std::string o;
    o.reserve(maxBytes + 4);
    const size_t n = s.size();
    for (size_t i = 0; i < n && o.size() <= maxBytes;) {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x80) {
            if (c >= 0x20 && c != 0x7f)
                o += (char)c;
            i++;
            continue;
        }
        size_t len = 0;
        uint32_t cp = 0, min = 0;
        if ((c & 0xE0) == 0xC0)
            len = 2, cp = c & 0x1F, min = 0x80;
        else if ((c & 0xF0) == 0xE0)
            len = 3, cp = c & 0x0F, min = 0x800;
        else if ((c & 0xF8) == 0xF0)
            len = 4, cp = c & 0x07, min = 0x10000;
        bool ok = len && len <= n - i;
        for (size_t k = 1; ok && k < len; k++) {
            const unsigned char d = (unsigned char)s[i + k];
            if ((d & 0xC0) != 0x80)
                ok = false;
            else
                cp = (cp << 6) | (d & 0x3F);
        }
        ok = ok && cp >= min && cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF);
        if (ok && cp < 0xA0) { // a C1 control: dropped, like the ASCII ones
            i += len;
            continue;
        }
        if (ok) {
            o.append(s, i, len);
            i += len;
        } else {
            o += '?';
            i++;
        }
    }
    if (o.size() <= maxBytes)
        return o;
    const bool dots = maxBytes > 3; // room for "..." (a smaller cap gets a plain cut: never past it)
    size_t cut = dots ? maxBytes - 3 : maxBytes;
    while (cut > 0 && ((unsigned char)o[cut] & 0xC0) == 0x80)
        cut--;
    o.resize(cut);
    return dots ? o + "..." : o;
}

namespace
{
// a plain look-alike for a character the fonts have no glyph for (the TV's Montserrat is ASCII plus a few signs): the
// "fancy text" letters people put in names (math alphabets, small capitals, circled and fullwidth letters), accented
// Latin, and the typographic punctuation phones send (curly quotes, dashes, "..."). nullptr: none (the character is left
// out). The result is ASCII except U+2022, which the caller checks against the font like any other character
const char *lookAlike(uint32_t cp, char one[2])
{
    auto ch = [one](int c) -> const char * {
        one[0] = (char)c;
        one[1] = 0;
        return one;
    };
    // U+00C0-U+017F: the base letter; '.' marks a character with none
    static const char kLatin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    static const char kExtA[] = "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTt"
                                "TtTtUuUuUuUuUuUuWwYyYZzZzZzs";
    static_assert(sizeof(kLatin1) == 64 + 1 && sizeof(kExtA) == 128 + 1, "one letter per character");
    if (cp >= 0xC0 && cp <= 0xFF)
        return ch(kLatin1[cp - 0xC0]);
    if (cp >= 0x100 && cp <= 0x17F)
        return ch(kExtA[cp - 0x100]);
    if (cp >= 0xFF01 && cp <= 0xFF5E) // fullwidth ASCII
        return ch((int)(cp - 0xFEE0));
    if (cp >= 0x1D400 && cp <= 0x1D6A3) { // math alphabets: 13 runs of A-Z a-z (the gaps in them are unassigned)
        const uint32_t k = (cp - 0x1D400) % 52;
        return ch(k < 26 ? 'A' + (int)k : 'a' + (int)(k - 26));
    }
    if (cp >= 0x1D7CE && cp <= 0x1D7FF) // math digits: 5 runs of 0-9
        return ch('0' + (int)((cp - 0x1D7CE) % 10));
    if (cp >= 0x24B6 && cp <= 0x24CF)
        return ch('A' + (int)(cp - 0x24B6)); // circled capitals
    if (cp >= 0x24D0 && cp <= 0x24E9)
        return ch('a' + (int)(cp - 0x24D0)); // circled small letters
    if (cp >= 0x2460 && cp <= 0x2468)
        return ch('1' + (int)(cp - 0x2460)); // circled 1-9
    if (cp >= 0x1F130 && cp <= 0x1F189 && (cp - 0x1F130) % 32 < 26) // squared and negative circled/squared capitals
        return ch('A' + (int)((cp - 0x1F130) % 32));
    if (cp >= 0x2080 && cp <= 0x2089)
        return ch('0' + (int)(cp - 0x2080)); // subscript digits
    if (cp >= 0x2074 && cp <= 0x2079)
        return ch('4' + (int)(cp - 0x2074)); // superscript 4-9
    switch (cp) {
    case 0x2070: return ch('0');
    case 0xB9: return ch('1');
    case 0xB2: return ch('2');
    case 0xB3: return ch('3');
    // small capitals and other letter shapes
    case 0x1D00: return ch('A');
    case 0x0299: case 0x1D03: case 0x0181: return ch('B');
    case 0x1D04: case 0x0187: return ch('C');
    case 0x1D05: case 0x018A: return ch('D');
    case 0x1D07: return ch('E');
    case 0xA730: case 0x0191: return ch('F');
    case 0x0262: case 0x0193: return ch('G');
    case 0x029C: return ch('H');
    case 0x026A: return ch('I');
    case 0x1D0A: return ch('J');
    case 0x1D0B: case 0x0198: return ch('K');
    case 0x029F: case 0x1D0C: return ch('L');
    case 0x1D0D: return ch('M');
    case 0x0274: case 0x019D: return ch('N');
    case 0x1D0F: return ch('O');
    case 0x1D18: case 0x01A4: return ch('P');
    case 0x0280: return ch('R');
    case 0xA731: return ch('S');
    case 0x1D1B: case 0x01AC: return ch('T');
    case 0x1D1C: return ch('U');
    case 0x1D20: case 0x01B2: return ch('V');
    case 0x1D21: return ch('W');
    case 0x028F: case 0x01B3: return ch('Y');
    case 0x1D22: case 0x01B5: return ch('Z');
    case 0x0180: return ch('b');
    case 0x0188: return ch('c');
    case 0x0192: return ch('f');
    case 0x0199: return ch('k');
    case 0x0272: return ch('n');
    case 0x01A5: return ch('p');
    case 0x01AD: return ch('t');
    case 0x01B4: return ch('y');
    case 0x01B6: return ch('z');
    // punctuation
    case 0x2018: case 0x2019: case 0x201A: case 0x201B: case 0x2032: case 0x02BC: case 0xB4: return ch('\'');
    case 0x201C: case 0x201D: case 0x201E: case 0x2033: case 0xAB: case 0xBB: return ch('"');
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: case 0x2212: return ch('-');
    case 0x2026: return "...";
    case 0xB7: case 0x2219: case 0x22C5: case 0x30FB: return "\xE2\x80\xA2"; // middle dots: the font's bullet
    case 0x221E: return "inf";
    case 0xA0: case 0x2002: case 0x2003: case 0x2004: case 0x2005: case 0x2006: case 0x2007: case 0x2008: case 0x2009:
    case 0x200A: case 0x202F: case 0x205F: case 0x3000: return ch(' ');
    default: return nullptr;
    }
}

// the font (with its fallbacks) has a real glyph for cp
bool drawable(const lv_font_t *font, uint32_t cp)
{
    lv_font_glyph_dsc_t g;
    return lv_font_get_glyph_dsc(font, &g, cp, 0) && !g.is_placeholder;
}

// what fontSafe and tvText share: each character the font can draw kept, one it can't swapped for its look-alike
// when the font draws that, else left out. tidy: spaces trimmed and runs made one (names); otherwise spaces and
// newlines are kept as they are (screen text)
std::string fontText(const std::string &s, const lv_font_t *font, bool tidy)
{
    std::string o;
    o.reserve(s.size());
    const size_t n = s.size();
    for (size_t i = 0; i < n;) {
        // one character; a broken sequence (not screenName's output) is dropped a byte at a time, never kept: a stray
        // continuation byte such as 0xB0 would otherwise pass as the font's degree sign and reach LVGL half-formed
        const unsigned char c = (unsigned char)s[i];
        const size_t len = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        bool ok = len && len <= n - i;
        uint32_t cp = len == 1 ? c : c & (0x7F >> len);
        for (size_t k = 1; ok && k < len; k++) {
            ok = ((unsigned char)s[i + k] & 0xC0) == 0x80;
            cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
        }
        if (!ok) {
            i++;
            continue;
        }
        if (cp == ' ') {
            if (!tidy || (!o.empty() && o.back() != ' ')) // tidy: one space where a dropped character left two
                o += ' ';
        } else if (cp == '\n') {
            if (!tidy)
                o += '\n';
        } else if (drawable(font, cp)) {
            o.append(s, i, len);
        } else {
            char one[2];
            const char *a = lookAlike(cp, one);
            if (a && *a) {
                // every character of the look-alike is ASCII but the bullet: the bullet's glyph is checked, else '-'
                if ((unsigned char)a[0] >= 0x80)
                    a = drawable(font, 0x2022) ? a : "-";
                if (!(tidy && a[0] == ' ' && !a[1] && (o.empty() || o.back() == ' ')))
                    o += a;
            }
        }
        i += len;
    }
    if (tidy && !o.empty() && o.back() == ' ') // leading spaces were never added; a trailing one goes
        o.pop_back();
    return o;
}
} // namespace

std::string fontSafe(const std::string &s, const lv_font_t *font)
{
    return font ? fontText(s, font, true) : s;
}

std::string tvText(const char *s, const lv_font_t *font)
{
    if (!s)
        return std::string();
    bool ascii = true; // the usual case, and the cheap one: nothing to look up
    for (const char *p = s; *p && ascii; p++)
        ascii = (unsigned char)*p < 0x80;
    if (ascii || !font)
        return s;
    return fontText(s, font, false);
}

namespace
{
// the chart's callbacks off its object (o is null once the object was deleted: each chart clears it then)
void detach(lv_obj_t *&o, void *self)
{
    if (o)
        lv_obj_remove_event_cb_with_user_data(o, nullptr, self);
    o = nullptr;
}
} // namespace

FlowChart::~FlowChart() { detach(o, this); }
RadarChart::~RadarChart() { detach(o, this); }
MixChart::~MixChart() { detach(o, this); }
TrafficChart::~TrafficChart() { detach(o, this); }
HeatChart::~HeatChart() { detach(o, this); }
QualityChart::~QualityChart() { detach(o, this); }

bool same(const Flow &a, const Flow &b)
{
    if (a.senders != b.senders || a.carriers != b.carriers || a.links.size() != b.links.size())
        return false;
    for (size_t i = 0; i < a.links.size(); i++)
        if (a.links[i].from != b.links[i].from || a.links[i].to != b.links[i].to ||
            a.links[i].packets != b.links[i].packets)
            return false;
    return true;
}

bool same(const Heat &a, const Heat &b)
{
    if (a.nowHour != b.nowHour || a.rows.size() != b.rows.size())
        return false;
    for (size_t i = 0; i < a.rows.size(); i++)
        if (a.rows[i].name != b.rows[i].name || a.rows[i].key != b.rows[i].key || a.rows[i].hours != b.rows[i].hours)
            return false;
    return true;
}

bool same(const std::vector<QPoint> &a, const std::vector<QPoint> &b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); i++)
        if (a[i].name != b[i].name || a[i].key != b[i].key || a[i].rssi != b[i].rssi || a[i].snr4 != b[i].snr4 ||
            a[i].packets != b[i].packets || a[i].hops != b[i].hops || a[i].repeater != b[i].repeater)
            return false;
    return true;
}

bool same(const Radar &a, const Radar &b)
{
    if (a.haveSelf != b.haveSelf || a.lat != b.lat || a.lon != b.lon || a.extraNotShown != b.extraNotShown ||
        a.nodes.size() != b.nodes.size())
        return false;
    for (size_t i = 0; i < a.nodes.size(); i++) {
        const RadarNode &x = a.nodes[i], &y = b.nodes[i];
        if (x.name != y.name || x.key != y.key || x.lat != y.lat || x.lon != y.lon || x.snr4 != y.snr4 || x.hops != y.hops ||
            x.repeater != y.repeater || x.packets != y.packets)
            return false;
    }
    return true;
}

bool same(const Mix &a, const Mix &b)
{
    if (a.windowS != b.windowS || a.slices.size() != b.slices.size() || a.gauges.size() != b.gauges.size())
        return false;
    for (size_t i = 0; i < a.slices.size(); i++)
        if (a.slices[i].name != b.slices[i].name || a.slices[i].packets != b.slices[i].packets)
            return false;
    for (size_t i = 0; i < a.gauges.size(); i++) {
        const Gauge &x = a.gauges[i], &y = b.gauges[i];
        if (x.label != y.label || x.unit != y.unit || x.value10 != y.value10 || x.lo10 != y.lo10 ||
            x.hi10 != y.hi10 || x.mark10 != y.mark10 || x.haveMark != y.haveMark || x.markLabel != y.markLabel ||
            x.note != y.note || x.have != y.have)
            return false;
    }
    return true;
}

bool same(const Traffic &a, const Traffic &b)
{
    return a.direct == b.direct && a.one == b.one && a.more == b.more && a.noise == b.noise && a.nowHour == b.nowHour;
}

} // namespace ins
} // namespace hz
