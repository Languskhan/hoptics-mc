// Hoptics Zero: text parsers with no screen code (see zero_text.h). MIT licence, see LICENSE.
#include "zero_text.h"
#include "hx_link.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace hz
{

int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

bool fromHex(const std::string &h, uint8_t *out, size_t n)
{
    if (h.size() != n * 2)
        return false;
    for (size_t i = 0; i < n; i++) {
        const int a = hexv(h[2 * i]), b = hexv(h[2 * i + 1]);
        if (a < 0 || b < 0)
            return false;
        out[i] = (uint8_t)(a * 16 + b);
    }
    return true;
}

std::string urlDecode(const std::string &s)
{
    std::string o;
    for (size_t i = 0; i < s.size() && o.size() < 64; i++) {
        if (s[i] == '+') {
            o += ' ';
        } else if (s[i] == '%' && i + 2 < s.size() && hexv(s[i + 1]) >= 0 && hexv(s[i + 2]) >= 0) {
            o += (char)(hexv(s[i + 1]) * 16 + hexv(s[i + 2]));
            i += 2;
        } else {
            o += s[i];
        }
    }
    return o;
}

std::string urlEncode(const char *s)
{
    std::string o;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~') {
            o += (char)*p;
        } else if (*p == ' ') {
            o += '+';
        } else {
            char b[4];
            snprintf(b, sizeof(b), "%%%02X", *p);
            o += b;
        }
    }
    return o;
}

// printable, short: what a QR or a helper may put on the screen
std::string clean(const std::string &s, size_t max)
{
    char out[256];
    safeText(out, std::min(sizeof(out), max + 1), (const uint8_t *)s.data(), s.size());
    return out;
}

bool parseMeshcoreUri(const std::string &uri, std::string &kind, std::string &name, std::string &hex, int &type)
{
    if (uri.size() > 400)
        return false;
    std::string u = uri;
    while (!u.empty() && (u.back() == '\n' || u.back() == '\r' || u.back() == ' '))
        u.pop_back();
    const char *c = "meshcore://contact/add?", *ch = "meshcore://channel/add?";
    std::string q;
    if (u.rfind(c, 0) == 0)
        kind = "contact", q = u.substr(strlen(c));
    else if (u.rfind(ch, 0) == 0)
        kind = "channel", q = u.substr(strlen(ch));
    else
        return false;
    name.clear();
    hex.clear();
    type = 1;
    size_t i = 0;
    while (i <= q.size()) {
        size_t e = q.find('&', i);
        if (e == std::string::npos)
            e = q.size();
        const std::string kv = q.substr(i, e - i);
        const size_t eq = kv.find('=');
        if (eq != std::string::npos) {
            const std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
            if (k == "name")
                name = clean(urlDecode(v), 31);
            else if (k == "public_key" || k == "secret")
                hex = v;
            else if (k == "type")
                type = v.size() == 1 && v[0] >= '1' && v[0] <= '4' ? v[0] - '0' : 0;
        }
        i = e + 1;
    }
    uint8_t tmp[32];
    if (kind == "contact")
        return !name.empty() && type >= 1 && fromHex(hex, tmp, 32);
    return !name.empty() && fromHex(hex, tmp, 16);
}

bool alertLine(const std::string &line, std::string &id, std::string &text)
{
    // "ALERT<TAB>id<TAB>text" from alerts.py; anything else is ignored
    if (line.rfind("ALERT\t", 0) != 0)
        return false;
    const size_t t2 = line.find('\t', 6);
    if (t2 == std::string::npos || t2 - 6 == 0 || t2 - 6 > 200)
        return false;
    id = clean(line.substr(6, t2 - 6), 200);
    text = clean(line.substr(t2 + 1), 130);
    return !id.empty() && text.size() >= 5;
}

bool writeRequest(const std::string &path, const char *word)
{
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
    if (fd < 0)
        return false;
    const size_t n = strlen(word);
    const bool ok = ::write(fd, word, n) == (ssize_t)n;
    return ::close(fd) == 0 && ok;
}

namespace
{
// the TV switch's one word in PATH ("desktop" or "hoptics", with or without a newline), read safely
bool tvOwnerIs(const char *path, const char *word)
{
    const size_t wl = strlen(word);
    const int fd = ::open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        return false;
    char b[16];
    const ssize_t n = ::read(fd, b, sizeof(b));
    ::close(fd);
    return n > 0 && ((size_t)n == wl || ((size_t)n == wl + 1 && b[wl] == '\n')) && memcmp(b, word, wl) == 0;
}
} // namespace

bool tvDesktop(const char *path)
{
    return tvOwnerIs(path, "desktop");
}

bool tvHoptics(const char *path)
{
    return tvOwnerIs(path, "hoptics");
}

} // namespace hz
