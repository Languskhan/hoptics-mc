// Hoptics Zero: the cap's GPS. MIT licence, see LICENSE.
#include "hx_gps.h"
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#include <vector>

namespace hz
{

namespace
{
const speed_t kBaud[] = {B115200, B9600, B38400};

int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

// ddmm.mmmm + hemisphere -> degrees * 1e6; false when malformed
bool coord(const std::string &v, const std::string &h, bool isLat, int32_t &out)
{
    if (v.size() < 4 || v.size() > 16 || h.size() != 1)
        return false;
    for (char c : v)
        if (!(isdigit((unsigned char)c) || c == '.'))
            return false;
    const double raw = strtod(v.c_str(), nullptr);
    const double deg = floor(raw / 100.0), min = raw - deg * 100.0;
    if (min >= 60.0)
        return false;
    double d = deg + min / 60.0;
    if (h[0] == 'S' || h[0] == 'W')
        d = -d;
    else if (h[0] != 'N' && h[0] != 'E')
        return false;
    if (fabs(d) > (isLat ? 90.0 : 180.0))
        return false;
    out = (int32_t)lround(d * 1e6);
    return true;
}
} // namespace

Gps::~Gps()
{
    if (fd_ >= 0)
        close(fd_);
}

bool Gps::line(const char *s, size_t n, uint32_t ms)
{
    if (n < 10 || n > 100 || s[0] != '$')
        return false;
    const char *star = (const char *)memchr(s, '*', n);
    if (!star || (size_t)(star - s) + 3 > n)
        return false;
    uint8_t sum = 0;
    for (const char *p = s + 1; p < star; p++)
        sum ^= (uint8_t)*p;
    const int h1 = hexv(star[1]), h2 = hexv(star[2]);
    if (h1 < 0 || h2 < 0 || sum != (uint8_t)(h1 * 16 + h2))
        return false;
    std::vector<std::string> f;
    std::string cur;
    for (const char *p = s + 1; p < star; p++) {
        if (*p == ',') {
            f.push_back(cur);
            cur.clear();
        } else {
            cur += *p;
        }
    }
    f.push_back(cur);
    if (f.empty() || f[0].size() != 5)
        return false;
    st.present = true;
    const std::string t = f[0].substr(2);
    if (t == "RMC" && f.size() >= 7) {
        int32_t la, lo;
        if (f[2] == "A" && coord(f[3], f[4], true, la) && coord(f[5], f[6], false, lo)) {
            st.fix = true;
            st.lat = la;
            st.lon = lo;
            st.fixAt = ms;
        } else if (f[2] == "V") {
            st.fix = false;
        }
    } else if (t == "GGA" && f.size() >= 8) {
        const int q = atoi(f[6].c_str()), sats = atoi(f[7].c_str());
        if (sats >= 0 && sats <= 64)
            st.sats = sats;
        if (q == 0)
            st.fix = false;
    }
    return true;
}

void Gps::poll(uint32_t ms)
{
    if (fd_ < 0) {
        if (path.empty() || path == "off" || (int32_t)(ms - openAt) < 0)
            return;
        openAt = ms + 10000;
        fd_ = open(path.c_str(), O_RDONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        if (fd_ < 0)
            return;
        tryAt = ms; // set the first baud now
        goodAt = 0;
    }
    if (!goodAt && (int32_t)(ms - tryAt) >= 0) { // no good sentence yet: next baud rate
        termios tio{};
        if (tcgetattr(fd_, &tio) == 0) {
            cfmakeraw(&tio);
            cfsetispeed(&tio, kBaud[baudI]);
            cfsetospeed(&tio, kBaud[baudI]);
            tio.c_cflag |= CLOCAL | CREAD;
            tcsetattr(fd_, TCSANOW, &tio);
        }
        baudI = (baudI + 1) % 3;
        tryAt = ms + 3000;
        buf.clear();
    }
    char b[512];
    for (int r = 0; r < 4; r++) {
        ssize_t n = read(fd_, b, sizeof(b));
        if (n <= 0) {
            if (n < 0 && errno != EAGAIN && errno != EINTR) {
                close(fd_);
                fd_ = -1;
            }
            break;
        }
        for (ssize_t i = 0; i < n; i++) {
            const char c = b[i];
            if (c == '\n' || c == '\r') {
                if (!buf.empty() && line(buf.data(), buf.size(), ms))
                    goodAt = ms | 1;
                buf.clear();
            } else if (buf.size() < 120) {
                buf += c;
            } else {
                buf.clear(); // a line that long isn't NMEA
            }
        }
    }
    if (goodAt && (int32_t)(ms - goodAt) > 15000) // quiet for 15 s: hunt for the baud again
        goodAt = 0;
    if (st.fix && (int32_t)(ms - st.fixAt) > 30000)
        st.fix = false; // a fix that is no longer being reported
}

} // namespace hz
