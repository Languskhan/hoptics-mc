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

std::string fontSafe(const std::string &s, const lv_font_t *font)
{
    if (!font)
        return s;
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
        lv_font_glyph_dsc_t g;
        if (cp == ' ') {
            if (!o.empty() && o.back() != ' ') // one space where a dropped character left two
                o += ' ';
        } else if (lv_font_get_glyph_dsc(font, &g, cp, 0) && !g.is_placeholder) {
            o.append(s, i, len);
        }
        i += len;
    }
    if (!o.empty() && o.back() == ' ') // leading spaces were never added; a trailing one goes
        o.pop_back();
    return o;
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
        if (a.rows[i].name != b.rows[i].name || a.rows[i].hours != b.rows[i].hours)
            return false;
    return true;
}

bool same(const std::vector<QPoint> &a, const std::vector<QPoint> &b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); i++)
        if (a[i].name != b[i].name || a[i].rssi != b[i].rssi || a[i].snr4 != b[i].snr4 ||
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
        if (x.name != y.name || x.lat != y.lat || x.lon != y.lon || x.snr4 != y.snr4 || x.hops != y.hops ||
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
