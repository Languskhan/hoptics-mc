// Hoptics Zero: what the start-up splash shows (zero_splash_pick.h). MIT licence, see LICENSE.
#include "zero_splash_pick.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace hz
{
namespace
{
constexpr size_t kBytes = (size_t)kSplashW * kSplashH * 2;

// all n bytes of a plain file that holds just those
bool readWhole(const std::string &file, void *to, size_t n)
{
    const int fd = ::open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
        return false;
    struct stat st;
    size_t at = 0;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == (off_t)n)
        while (at < n) {
            const ssize_t r = ::read(fd, (char *)to + at, n - at);
            if (r < 0 && errno == EINTR)
                continue;
            if (r <= 0)
                break;
            at += (size_t)r;
        }
    ::close(fd);
    return at == n;
}
bool replace(const std::string &file, const void *from, size_t n)
{
    const std::string part = file + ".part";
    ::unlink(part.c_str());
    const int fd = ::open(part.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    size_t at = 0;
    while (at < n) {
        const ssize_t w = ::write(fd, (const char *)from + at, n - at);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            break;
        at += (size_t)w;
    }
    bool ok = at == n && fsync(fd) == 0;
    ok = ::close(fd) == 0 && ok;
    if (ok && ::rename(part.c_str(), file.c_str()) == 0)
        return true;
    ::unlink(part.c_str());
    return false;
}
} // namespace

void splashFit(const uint8_t *px, int32_t w, int32_t h, uint16_t *out)
{
    std::fill(out, out + kSplashW * kSplashH, (uint16_t)0);
    if (!px || w < 1 || h < 1 || w > 8192 || h > 8192)
        return;
    const bool wide = w * kSplashH >= h * kSplashW; // which way it touches the edges
    const int ow = wide ? kSplashW : std::max(1, w * kSplashH / h), oh = wide ? std::max(1, h * kSplashW / w) : kSplashH;
    const int left = (kSplashW - ow) / 2, top = (kSplashH - oh) / 2;
    for (int y = 0; y < oh; y++)
        for (int x = 0; x < ow; x++) { // the average of the pixels that land on this one
            const int x0 = x * w / ow, x1 = std::max(x0 + 1, (x + 1) * w / ow), y0 = y * h / oh, y1 = std::max(y0 + 1, (y + 1) * h / oh);
            uint64_t r = 0, g = 0, b = 0, n = 0;
            for (int sy = y0; sy < y1; sy++)
                for (int sx = x0; sx < x1; sx++, n++) {
                    const uint8_t *p = px + ((size_t)sy * (size_t)w + (size_t)sx) * 2;
                    const unsigned v = p[0] | (unsigned)p[1] << 8;
                    r += v >> 11, g += v >> 5 & 63, b += v & 31;
                }
            out[(top + y) * kSplashW + left + x] = (uint16_t)((r + n / 2) / n << 11 | (g + n / 2) / n << 5 | (b + n / 2) / n);
        }
}

bool splashSave(const std::string &dir, int pick, const uint16_t *picture)
{
    if (pick < kPickAny || pick > kPickMixed || (picture && !replace(dir + kPictureFile, picture, kBytes)))
        return false;
    const char c = (char)('0' + pick);
    return replace(dir + kPickFile, &c, 1);
}

int splashPick(const std::string &dir)
{
    char c = 0;
    return readWhole(dir + kPickFile, &c, 1) && c >= '0' + kPickAny && c <= '0' + kPickMixed ? c - '0' : kPickAny;
}

bool splashPicture(const std::string &file, uint16_t *out) { return readWhole(file, out, kBytes); }
} // namespace hz
