// Hoptics Zero: the themes (zero_theme.h): every TV picture opens, words read on every card, help text takes the
// theme's colours. MIT licence, see LICENSE.
#include "zero_theme.h"
#include "zero_picture.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d %s  ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); puts(""); fails++; } } while (0)

static double lum(lv_color_t c)
{
    auto f = [](int v) { const double x = v / 255.0; return x <= .03928 ? x / 12.92 : pow((x + .055) / 1.055, 2.4); };
    return .2126 * f(c.red) + .7152 * f(c.green) + .0722 * f(c.blue);
}
static double contrast(lv_color_t a, lv_color_t b)
{
    const double x = lum(a), y = lum(b);
    return (std::max(x, y) + .05) / (std::min(x, y) + .05);
}

int main()
{
    using namespace hz;
    size_t len = 0;
    CHECK(!tvArt(-1, len) && !tvArt(kThemePackN, len), "out of range");
    CHECK(setPalette(0) && !setPalette(0), "a change is said once");
    const lv_color_t std_ = pal.card;
    std::vector<uint8_t> aurora, px;
    tvBackground(0, 320, 180, aurora);
    CHECK(aurora.size() == 320 * 180 * 2, "size");
    for (int t : {-5, (int)hx::TH_PLAIN, (int)hx::TH_COUNT, 999, 2147483647}) // no such theme, or one with the standard colours
    {
        setPalette(t);
        CHECK(lv_color_eq(pal.card, std_), "theme %d", t);
    }
    for (int t = kThemePack; t < kThemePack + kThemePackN; t++) {
        int32_t w = 0, h = 0;
        const uint8_t *p = tvArt(t - kThemePack, len);
        std::vector<uint8_t> rgb;
        const bool plain = t == hx::TH_NIGHTRED || t == hx::TH_EPAPER; // no picture, on purpose
        CHECK(plain ? !p && !len : p && pngRgb(std::vector<uint8_t>(p, p + len), rgb, w, h) && w == 960 && h == 540 && rgb.size() == 960 * 540 * 3, "theme %d picture", t);
        CHECK(setPalette(t) && paletteTheme() == t, "theme %d", t);
        for (int H : {540, 720, 1080}) {
            tvBackground(t, H * 16 / 9, H, px);
            CHECK(px.size() == (size_t)(H * 16 / 9) * H * 2, "theme %d at %d", t, H);
            const TvFonts f = tvFonts(t, H);
            CHECK(f.small && f.body && f.head && f.value && f.valueS, "theme %d fonts", t);
        }
        tvBackground(t, 320, 180, px);
        CHECK(px != aurora, "theme %d shows its own picture", t);
        const struct { const char *n; lv_color_t c; double least; } words[] = {
            {"text", pal.text, 7}, {"muted", pal.muted, 4.5}, {"dim", pal.dim, 4.5}, {"cyan", pal.cyan, 4.5}, {"green", pal.green, 3.5}, {"amber", pal.amber, 4.5},
            {"red", pal.red, 4.5}, {"blue", pal.blue, 3.5}, {"violet", pal.violet, 3.5}, {"lilac", pal.lilac, 3.5}, {"mint", pal.mint, 3.5}, {"pink", pal.pink, 3.5}};
        for (const auto &c : words)
            for (const lv_color_t &on : {pal.card, pal.card2, pal.panel}) {
                const bool big = c.least < 4;
                CHECK(contrast(c.c, on) >= (lv_color_eq(on, pal.card2) ? c.least * .8 : c.least), "theme %d %s %.2f%s", t, c.n, contrast(c.c, on), big ? " (accent)" : "");
            }
        CHECK(contrast(pal.cyan, pal.press) >= 3, "theme %d chosen %.2f", t, contrast(pal.cyan, pal.press));
        CHECK(contrast(pal.text, pal.helpRow) >= 4.5, "theme %d help row %.2f", t, contrast(pal.text, pal.helpRow));
        for (uint32_t c : {0x34D399u, 0x22D3EEu, 0xFBBF24u, 0xF87171u, 0x60A5FAu, 0x94A3B8u, 0xF472B6u}) // the maps' colours as words
            CHECK(contrast(ink(lv_color_hex(c)), pal.card) >= 3, "theme %d ink %06X %.2f", t, c, contrast(ink(lv_color_hex(c)), pal.card));
        char want[32];
        snprintf(want, sizeof(want), "#%02X%02X%02X A#ll", pal.cyan.red, pal.cyan.green, pal.cyan.blue);
        CHECK(hintText("#22D3EE A#ll") == want, "theme %d hint %s", t, hintText("#22D3EE A#ll").c_str());
    }
    setPalette(hx::TH_PLAIN);
    tvBackground(hx::TH_PLAIN, 320, 180, px);
    CHECK(px.size() == aurora.size() && std::equal(px.begin() + 2, px.end(), px.begin()), "Plain is one flat colour");
    setPalette(0);
    CHECK(hintText("#22D3EE Tab# #FBBF24 O#ps") == "#22D3EE Tab# #FBBF24 O#ps", "standard hint");
    tvBackground(hx::TH_TERMINAL, 0, 10, px), tvBackground(hx::TH_TERMINAL, -4, 10, px), tvBackground(hx::TH_TERMINAL, 100000, 100000, px); // refused, not a fault
    printf(fails ? "theme_test: %d failed\n" : "theme_test ok\n", fails);
    return fails != 0;
}
