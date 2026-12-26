// Hoptics Zero: your own picture for the wallpaper (zero_picture.h). A file on the card is outside input.
// MIT licence, see LICENSE.
#include "zero_picture.h"
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace hz
{
namespace
{
constexpr size_t kFileMax = 8u << 20;
constexpr uint32_t kW = 2560, kH = 1600;
using Bytes = std::vector<uint8_t>;

uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// ---- inflate (RFC 1951), into a buffer whose size is known: a stream that would make more is refused ----
struct Bits {
    const Bytes &d;
    size_t at = 0;
    uint32_t hold = 0;
    int n = 0;
    bool ok = true;
    explicit Bits(const Bytes &v, size_t from) : d(v), at(from) {}
    uint32_t take(int want) // want: 0 to 16
    {
        while (n < want) {
            if (at >= d.size())
                return ok = false, 0;
            hold |= (uint32_t)d[at++] << n;
            n += 8;
        }
        const uint32_t v = hold & ((1u << want) - 1);
        hold >>= want, n -= want;
        return v;
    }
};
struct Codes { // canonical Huffman codes: how many of each length, and their symbols in order
    uint16_t count[16] = {}, symbol[288] = {};
    bool make(const uint8_t *len, int n) // n: at most 288
    {
        memset(count, 0, sizeof(count));
        for (int i = 0; i < n; i++)
            count[len[i] & 15]++;
        count[0] = 0;
        int left = 1;
        for (int l = 1; l < 16; l++)
            if ((left = left * 2 - count[l]) < 0)
                return false; // more codes than fit
        uint16_t next[16] = {};
        for (int l = 1; l < 15; l++)
            next[l + 1] = (uint16_t)(next[l] + count[l]);
        for (int i = 0; i < n; i++)
            if (len[i])
                symbol[next[len[i] & 15]++] = (uint16_t)i;
        return true;
    }
    int read(Bits &b) const // -1: no such code
    {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; l++) {
            code |= (int)b.take(1);
            if (!b.ok)
                return -1;
            if (code - count[l] < first)
                return symbol[index + (code - first)];
            index += count[l], first = (first + count[l]) << 1, code <<= 1;
        }
        return -1;
    }
};
bool inflate(const Bytes &z, Bytes &out, size_t size)
{
    static const uint16_t LB[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258},
                          DB[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t LX[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0},
                         DX[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13},
                         ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    if (z.size() < 6 || (z[0] & 15) != 8 || (z[1] & 32) || (z[0] * 256 + z[1]) % 31) // zlib's two bytes
        return false;
    out.clear();
    out.reserve(size);
    Bits b(z, 2);
    for (bool last = false; !last;) {
        last = b.take(1);
        const uint32_t type = b.take(2);
        if (!b.ok || type == 3)
            return false;
        if (type == 0) { // stored
            b.hold = 0, b.n = 0; // on to a whole byte (bits held are always of the last one read)
            if (z.size() - b.at < 4)
                return false;
            const size_t n = z[b.at] | z[b.at + 1] << 8, c = z[b.at + 2] | z[b.at + 3] << 8;
            b.at += 4;
            if (n != (~c & 0xFFFF) || n > z.size() - b.at || n > size - out.size())
                return false;
            out.insert(out.end(), z.begin() + (long)b.at, z.begin() + (long)(b.at + n));
            b.at += n;
            continue;
        }
        uint8_t len[320] = {};
        int nl = 288, nd = 30;
        if (type == 1) {
            for (int i = 0; i < 288; i++)
                len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            memset(len + 288, 5, 30);
        } else {
            nl = (int)b.take(5) + 257, nd = (int)b.take(5) + 1;
            const int nc = (int)b.take(4) + 4;
            uint8_t cl[19] = {};
            for (int i = 0; i < nc; i++)
                cl[ORDER[i]] = (uint8_t)b.take(3);
            Codes c;
            if (!b.ok || nl > 286 || nd > 30 || !c.make(cl, 19))
                return false;
            for (int i = 0; i < nl + nd;) {
                const int s = c.read(b);
                if (s < 0)
                    return false;
                if (s < 16) {
                    len[i++] = (uint8_t)s;
                    continue;
                }
                if (s == 16 && !i)
                    return false;
                const uint8_t v = s == 16 ? len[i - 1] : 0;
                int n = s == 16 ? 3 + (int)b.take(2) : s == 17 ? 3 + (int)b.take(3) : 11 + (int)b.take(7);
                if (!b.ok || n > nl + nd - i)
                    return false;
                while (n--)
                    len[i++] = v;
            }
        }
        Codes lit, dist;
        if (!lit.make(len, nl) || !dist.make(len + nl, nd))
            return false;
        for (;;) {
            const int s = lit.read(b);
            if (s < 0 || s > 285)
                return false;
            if (s == 256)
                break;
            if (s < 256) {
                if (out.size() >= size)
                    return false;
                out.push_back((uint8_t)s);
                continue;
            }
            const size_t n = LB[s - 257] + b.take(LX[s - 257]);
            const int d = dist.read(b);
            if (d < 0 || d > 29)
                return false;
            const size_t back = DB[d] + b.take(DX[d]);
            if (!b.ok || back > out.size() || n > size - out.size())
                return false;
            for (size_t i = 0; i < n; i++)
                out.push_back(out[out.size() - back]);
        }
    }
    return out.size() == size;
}

// rgb: three bytes a pixel, red first; else RGB565, little-endian
bool decode(const Bytes &png, Bytes &out, int32_t &w, int32_t &h, bool rgb)
{
    static const uint8_t SIG[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    out.clear();
    if (png.size() < 64 || png.size() > kFileMax || memcmp(png.data(), SIG, 8) || be32(&png[8]) != 13 || memcmp(&png[12], "IHDR", 4))
        return false;
    const uint32_t W = be32(&png[16]), H = be32(&png[20]);
    const uint8_t depth = png[24], type = png[25];
    if (W < 16 || H < 16 || W > kW || H > kH || depth != 8 || png[26] || png[27] || png[28]) // 8 bits a channel, not interlaced
        return false;
    const size_t bpp = type == 0 || type == 3 ? 1 : type == 4 ? 2 : type == 2 ? 3 : type == 6 ? 4 : 0; // grey, palette, grey + alpha, RGB, RGBA
    if (!bpp)
        return false;
    Bytes z, raw;
    uint8_t pal[256][3] = {}, clear[256];
    memset(clear, 255, sizeof(clear));
    bool end = false;
    for (size_t at = 33; !end;) { // chunks: length, type, data, check
        if (png.size() - at < 12)
            return false;
        const size_t n = be32(&png[at]);
        const uint8_t *t = &png[at + 4], *d = t + 4;
        if (n > png.size() - at - 12)
            return false;
        if (!memcmp(t, "IDAT", 4))
            z.insert(z.end(), d, d + n);
        else if (!memcmp(t, "PLTE", 4) && n <= 768)
            memcpy(pal, d, n / 3 * 3);
        else if (!memcmp(t, "tRNS", 4) && type == 3 && n <= 256)
            memcpy(clear, d, n);
        end = !memcmp(t, "IEND", 4);
        at += n + 12;
    }
    const size_t line = (size_t)W * bpp;
    if (!inflate(z, raw, (line + 1) * H))
        return false;
    out.assign((size_t)W * H * (rgb ? 3 : 2), 0);
    for (size_t y = 0; y < H; y++) {
        uint8_t *r = &raw[y * (line + 1) + 1];
        const uint8_t *up = y ? r - (line + 1) : nullptr, f = r[-1];
        if (f > 4)
            return out.clear(), false;
        for (size_t i = 0; f && i < line; i++) { // each byte is kept as the difference from its neighbours
            const int a = i >= bpp ? r[i - bpp] : 0, b = up ? up[i] : 0, c = up && i >= bpp ? up[i - bpp] : 0;
            int p = f == 1 ? a : f == 2 ? b : (a + b) / 2;
            if (f == 4) {
                const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
                p = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
            }
            r[i] = (uint8_t)(r[i] + p);
        }
        for (size_t x = 0; x < W; x++) {
            const uint8_t *q = r + x * bpp, *k = type == 3 ? pal[q[0]] : q;
            const int al = type == 6 ? q[3] : type == 4 ? q[1] : type == 3 ? clear[q[0]] : 255, g = bpp < 3 && type != 3 ? 0 : 1;
            const int R = k[0] * al / 255, G = k[g] * al / 255, B = k[2 * g] * al / 255; // see-through parts: on black
            if (rgb) {
                uint8_t *o = &out[(y * W + x) * 3];
                o[0] = (uint8_t)R, o[1] = (uint8_t)G, o[2] = (uint8_t)B;
                continue;
            }
            const uint16_t v = (uint16_t)(R >> 3 << 11 | G >> 2 << 5 | B >> 3);
            out[(y * W + x) * 2] = (uint8_t)v, out[(y * W + x) * 2 + 1] = (uint8_t)(v >> 8);
        }
    }
    w = (int32_t)W, h = (int32_t)H;
    return true;
}
} // namespace

bool pngPixels(const Bytes &png, Bytes &out, int32_t &w, int32_t &h) { return decode(png, out, w, h, false); }
bool pngRgb(const Bytes &png, Bytes &out, int32_t &w, int32_t &h) { return decode(png, out, w, h, true); }

bool pictureFrom(const std::vector<std::string> &files, std::vector<uint8_t> &out, int32_t &w, int32_t &h)
{
    for (const std::string &f : files) {
        const int fd = ::open(f.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK); // (a pipe there never holds the screen up)
        if (fd < 0)
            continue;
        struct stat st;
        std::vector<uint8_t> d;
        if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 64 && (unsigned long long)st.st_size <= kFileMax) {
            d.resize((size_t)st.st_size);
            size_t at = 0;
            while (at < d.size()) {
                const ssize_t n = ::read(fd, d.data() + at, d.size() - at);
                if (n < 0 && errno == EINTR)
                    continue;
                if (n <= 0)
                    break;
                at += (size_t)n;
            }
            d.resize(at);
        }
        ::close(fd);
        if (pngPixels(d, out, w, h))
            return true;
    }
    return false;
}
} // namespace hz
