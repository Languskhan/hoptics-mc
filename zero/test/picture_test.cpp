// Hoptics Zero: your own wallpaper picture: good files come out right, anything else is refused without a fault
// (ASan/UBSan). MIT licence, see LICENSE.
#include "zero_picture.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
using Bytes = std::vector<uint8_t>;

static void be(Bytes &o, uint32_t v) { for (int s = 24; s >= 0; s -= 8) o.push_back((uint8_t)(v >> s)); }
static void chunk(Bytes &o, const char *type, const Bytes &d)
{
    be(o, (uint32_t)d.size());
    const size_t at = o.size();
    o.insert(o.end(), type, type + 4), o.insert(o.end(), d.begin(), d.end());
    uint32_t c = ~0u;
    for (size_t i = at; i < o.size(); i++) { c ^= o[i]; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); }
    be(o, ~c);
}
// left half red, right half blue; stored, not packed
static Bytes png(uint32_t w, uint32_t h, int channels = 3, uint8_t interlace = 0, uint32_t sayH = 0)
{
    Bytes o = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'}, hd, raw, z = {0x78, 0x01};
    be(hd, w), be(hd, sayH ? sayH : h);
    for (uint8_t v : {(uint8_t)8, (uint8_t)(channels == 4 ? 6 : 2), (uint8_t)0, (uint8_t)0, interlace}) hd.push_back(v);
    for (uint32_t y = 0; y < h; y++) {
        raw.push_back(0);
        for (uint32_t x = 0; x < w; x++) {
            raw.push_back(x < w / 2 ? 255 : 0), raw.push_back(0), raw.push_back(x < w / 2 ? 0 : 255);
            if (channels == 4) raw.push_back(255);
        }
    }
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) a = (a + v) % 65521, b = (b + a) % 65521;
    for (size_t i = 0; i < raw.size(); i += 65535) {
        const uint16_t n = (uint16_t)std::min<size_t>(65535, raw.size() - i), c = (uint16_t)~n;
        for (int v : {(int)(i + n == raw.size()), n & 255, n >> 8, c & 255, c >> 8}) z.push_back((uint8_t)v);
        z.insert(z.end(), raw.begin() + (long)i, raw.begin() + (long)(i + n));
    }
    be(z, b << 16 | a);
    chunk(o, "IHDR", hd), chunk(o, "IDAT", z), chunk(o, "IEND", {});
    return o;
}
static void put(const char *f, const Bytes &d) { FILE *o = fopen(f, "wb"); fwrite(d.data(), 1, d.size(), o), fclose(o); }

int main(int argc, char **argv)
{
    if (argc == 3) { // a file in, its pixels out: picture_test.py compares them with Pillow's
        Bytes px;
        int32_t pw = 0, ph = 0;
        if (!hz::pictureFrom({argv[1]}, px, pw, ph)) return 1;
        put(argv[2], px);
        return 0;
    }
    Bytes out;
    int32_t w = 0, h = 0;
    for (int ch : {3, 4})
        for (auto s : {std::pair<uint32_t, uint32_t>{320, 170}, {1920, 1080}, {2560, 20}, {17, 16}}) {
            CHECK(hz::pngPixels(png(s.first, s.second, ch), out, w, h) && w == (int)s.first && h == (int)s.second && out.size() == (size_t)w * h * 2);
            if (out.size() != (size_t)w * h * 2) continue;
            const size_t last = out.size() - 2;
            CHECK((out[0] | out[1] << 8) == 0xF800 && (out[last] | out[last + 1] << 8) == 0x001F);
        }
    for (const Bytes &bad : {Bytes(), Bytes(100, 0), png(8, 8), png(2561, 20), png(20, 1601), png(64, 64, 3, 1), png(64, 64, 3, 0, 100), png(64, 64, 3, 0, 0x7fffffff)})
        CHECK(!hz::pngPixels(bad, out, w, h) && out.empty());
    srand(3);
    const Bytes good = png(64, 40, 4);
    for (int i = 0; i < 30000; i++) { // broken in any way at all
        Bytes d = good;
        for (int k = rand() % 8; k >= 0; k--) d[(size_t)rand() % (rand() % 2 ? 60 : d.size())] = (uint8_t)rand();
        if (rand() % 3 == 0) d.resize((size_t)rand() % d.size());
        if (hz::pngPixels(d, out, w, h)) CHECK(out.size() == (size_t)w * h * 2);
    }
    (void)!system("rm -rf /tmp/hz-pic; mkdir -p /tmp/hz-pic/dir");
    put("/tmp/hz-pic/a", good), put("/tmp/hz-pic/bad", Bytes(500, 7));
    (void)!symlink("/tmp/hz-pic/a", "/tmp/hz-pic/link");
    (void)!mkfifo("/tmp/hz-pic/pipe", 0600);
    CHECK(!hz::pictureFrom({"/tmp/hz-pic/none", "/tmp/hz-pic/dir", "/tmp/hz-pic/link", "/tmp/hz-pic/pipe", "/tmp/hz-pic/bad", "/dev/zero"}, out, w, h));
    CHECK(hz::pictureFrom({"/tmp/hz-pic/none", "/tmp/hz-pic/bad", "/tmp/hz-pic/a"}, out, w, h) && w == 64 && h == 40);
    printf(fails ? "pictures: %d FAILED\n" : "pictures: ok\n", fails);
    return fails != 0;
}
