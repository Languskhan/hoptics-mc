// The splash picked in Settings: a picture of any size made to fit, kept and read back, and nothing but a plain file of
// just the right size taken as one. MIT licence.
#include "zero_splash_pick.h"
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
using Pic = std::vector<uint16_t>;
constexpr int W = hz::kSplashW, H = hz::kSplashH;
static Pic fit(int32_t w, int32_t h, uint16_t v)
{
    std::vector<uint8_t> px((size_t)w * (size_t)h * 2);
    for (size_t i = 0; i < px.size(); i += 2) px[i] = (uint8_t)v, px[i + 1] = (uint8_t)(v >> 8);
    Pic o(W * H, 0x1234);
    hz::splashFit(px.data(), w, h, o.data());
    return o;
}
static void put(const std::string &f, size_t n, char c = '5')
{
    unlink(f.c_str());
    FILE *o = fopen(f.c_str(), "wb");
    CHECK(o);
    for (size_t i = 0; i < n; i++) fputc(c, o);
    fclose(o);
}
int main()
{
    // the same size: untouched
    std::vector<uint8_t> px(W * H * 2);
    for (size_t i = 0; i < px.size(); i++) px[i] = (uint8_t)(i * 7 + i / 640);
    Pic same(W * H);
    hz::splashFit(px.data(), W, H, same.data());
    for (int i = 0; i < W * H; i++) CHECK(same[i] == (px[i * 2] | px[i * 2 + 1] << 8));
    // any size: whole and centred, black beside it
    for (auto s : {std::pair<int, int>{640, 340}, {2560, 1600}, {1, 1}, {1, 1600}, {2560, 1}, {100, 100}, {33, 999}, {321, 171}}) {
        const Pic p = fit(s.first, s.second, 0xABCD);
        for (uint16_t v : p) CHECK(v == 0 || v == 0xABCD);
        CHECK(p[H / 2 * W + W / 2] || p[(H / 2 - 1) * W + W / 2] || p[H / 2 * W + W / 2 - 1]); // (one pixel wide: either side of the middle)
    }
    CHECK(fit(640, 340, 0xFFFF) == Pic(W * H, 0xFFFF));
    const Pic sq = fit(100, 100, 0xFFFF);
    CHECK(!sq[0] && !sq[W - 1] && sq[75] && !sq[74] && sq[244] && !sq[245]);
    Pic none(W * H, 7);
    hz::splashFit(px.data(), 0, 5, none.data());
    CHECK(none == Pic(W * H, 0));
    hz::splashFit(px.data(), 1 << 30, 1 << 30, none.data());
    hz::splashFit(nullptr, 5, 5, none.data());

    char d[] = "/tmp/hz_pick_XXXXXX";
    CHECK(mkdtemp(d));
    const std::string dir = d, pick = dir + hz::kPickFile, pic = dir + hz::kPictureFile;
    Pic got(W * H);
    CHECK(hz::splashPick(dir) == 0 && !hz::splashPicture(pic, got.data())); // nothing kept yet
    CHECK(hz::splashSave(dir, 3, nullptr) && hz::splashPick(dir) == 3 && access(pic.c_str(), F_OK));
    CHECK(hz::splashSave(dir, hz::kPickMine, same.data()) && hz::splashPick(dir) == 5 && hz::splashPicture(pic, got.data()) && got == same);
    CHECK(!hz::splashSave(dir, 7, nullptr) && !hz::splashSave(dir, -1, nullptr) && hz::splashPick(dir) == 5);
    CHECK(!hz::splashSave(dir + "/none", 1, nullptr));
    for (char c : {'7', '/', '\0', 'x', (char)0xFF}) { put(pick, 1, c); CHECK(hz::splashPick(dir) == 0); }
    for (size_t n : {0, 2, 5000}) { put(pick, n); CHECK(hz::splashPick(dir) == 0); }
    for (size_t n : {(size_t)0, (size_t)1, px.size() - 1, px.size() + 1, px.size() * 3}) { put(pic, n); CHECK(!hz::splashPicture(pic, got.data())); }
    // a link, a pipe or a folder in its place is no picture, and saving never writes through a link
    put(dir + "/other", px.size());
    unlink(pic.c_str());
    CHECK(!symlink((dir + "/other").c_str(), pic.c_str()) && !hz::splashPicture(pic, got.data()));
    CHECK(!symlink((dir + "/other").c_str(), (pic + ".part").c_str()) && hz::splashSave(dir, 5, same.data()));
    CHECK(hz::splashPicture(pic, got.data()) && got == same && hz::splashPicture(dir + "/other", got.data()) && got != same);
    unlink(pic.c_str());
    CHECK(!mkfifo(pic.c_str(), 0600) && !hz::splashPicture(pic, got.data()));
    CHECK(!hz::splashPicture(dir, got.data()));
    for (const std::string &f : {pick, pic, dir + "/other"}) unlink(f.c_str());
    CHECK(!rmdir(d)); // and nothing left behind
    puts("splash pick: ok");
}
