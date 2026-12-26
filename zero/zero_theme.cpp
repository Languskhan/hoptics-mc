// Hoptics Zero: the theme's colours, fonts and picture (zero_theme.h). MIT licence, see LICENSE.
#include "zero_theme.h"
#include "hx_ui.h"
#include "zero_picture.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

LV_FONT_DECLARE(hx_emoji_12)
LV_FONT_DECLARE(hx_emoji_14)
LV_FONT_DECLARE(hx_emoji_18)
LV_FONT_DECLARE(hx_emoji_24)
LV_FONT_DECLARE(hx_tvpix_16)
LV_FONT_DECLARE(hx_tvpix_24)
LV_FONT_DECLARE(hx_tvpix_32)
LV_FONT_DECLARE(hx_tvpix_48)
LV_FONT_DECLARE(hx_tvmono_11)
LV_FONT_DECLARE(hx_tvmono_13)
LV_FONT_DECLARE(hx_tvmono_16)
LV_FONT_DECLARE(hx_tvmono_18)
LV_FONT_DECLARE(hx_tvmono_22)
LV_FONT_DECLARE(hx_tvmono_28)
LV_FONT_DECLARE(hx_tvmono_36)
LV_FONT_DECLARE(hx_tvmono_44)

namespace hz
{
namespace
{
// the standard look, then the eight of hx_ui's theme pack in their order (the same colours as the Zero's screens).
// bg bar card card2 line text muted | cyan green amber red blue violet lilac mint pink | panel hover press note dim
// | helpRow
constexpr int kCols = 22;
const uint32_t kCol[1 + kThemePackN][kCols] = {
    {0x0A0F14, 0x0E151C, 0x131B24, 0x18222D, 0x243141, 0xE6EDF3, 0x8695A5,
     0x22D3EE, 0x34D399, 0xFBBF24, 0xF87171, 0x60A5FA, 0xA78BFA, 0xC4B5FD, 0x6EE7B7, 0xF472B6,
     0x0A1219, 0x1E2A36, 0x10303A, 0x16222E, 0x9AA8B6, 0x4A171A},
    // 8-Bit: one ink on pea green, darker for what matters more
    {0xAEBE62, 0x9DAE54, 0xBCCB74, 0xA3B45A, 0x4E6632, 0x1B2D16, 0x36502A,
     0x223A1B, 0x3E5A2C, 0x1B2D16, 0x14240F, 0x36502A, 0x4A6632, 0x223A1B, 0x36502A, 0x36502A,
     0xBCCB74, 0xA3B45A, 0x97A850, 0xA9BA60, 0x36502A, 0x97A850},
    // Containment: black steel, white print, red light
    {0x0B0C0E, 0x151417, 0x1D1B20, 0x2A272D, 0x4A1218, 0xF2F3F5, 0xA9ADB5,
     0xFF3A47, 0xE6E8EB, 0xFFB3B8, 0xFF2433, 0xDADDE2, 0xC9CDD4, 0xFFFFFF, 0xF2F3F5, 0xFF7A83,
     0x111215, 0x2E1418, 0x4A1218, 0x23262C, 0xA9ADB5, 0x4A1218},
    // Terminal
    {0x010503, 0x020A05, 0x04110A, 0x0A2013, 0x0E5A2C, 0x7DFFA8, 0x3FC873,
     0x00FF66, 0x9CFF57, 0xE8FF5A, 0xFF4D6A, 0x36E6FF, 0xFF5CF0, 0xFF9AF6, 0x9CFF57, 0xFF5CF0,
     0x020A05, 0x0A2013, 0x0B4A25, 0x0A2013, 0x3FC873, 0x4A1420},
    // Rainbow: white cards on a bright sky, every accent its own colour
    {0xEAF7FF, 0xFFFFFF, 0xFFFFFF, 0xF1ECFF, 0xE3D3FF, 0x2B1B4D, 0x5A4A80,
     0xC2188F, 0x0B8A3E, 0xB85A00, 0xD81E3A, 0x0B6FD0, 0x6D3BE0, 0x6D3BE0, 0x00808A, 0xE0257F,
     0xFFFFFF, 0xF6EEFF, 0xE9DCFF, 0xF1ECFF, 0x5A4A80, 0xFFD9DF},
    // Waifu: rose, plum and cherry petals
    {0xF7E3F4, 0xFFF2FA, 0xFFF8FD, 0xF9E9F6, 0xE9A9D2, 0x47295A, 0x7A5690,
     0xC4307F, 0x24806B, 0xA8590F, 0xD12B52, 0x3B70BE, 0x7A4FD6, 0x7A4FD6, 0x24806B, 0xD0468E,
     0xFFF8FD, 0xFCE4F2, 0xFAD3E8, 0xF9E9F6, 0x7A5690, 0xFFD6E0},
    // Field Ops: olive drab, canvas and brass
    {0x1A1E13, 0x14180E, 0x272D1C, 0x363E27, 0x59603C, 0xE9E3C6, 0xB3AE8A,
     0xE3C75A, 0x9CC46A, 0xF0A03C, 0xF26A3D, 0x8FB3A0, 0xC2B07A, 0xE0D09A, 0x9CC46A, 0xD99A6C,
     0x1E2316, 0x363E27, 0x4A522F, 0x363E27, 0xB3AE8A, 0x5A2A18},
    // Bunker: one green tube
    {0x04170A, 0x031107, 0x06210F, 0x0B3319, 0x1C7A3E, 0x52F58C, 0x38C06A,
     0x6BFFA0, 0x44D97A, 0xB4FFD0, 0xD6FFE4, 0x35C474, 0x2BA65C, 0x7DFFAE, 0x7DFFAE, 0x7DFFAE,
     0x04170A, 0x0B3319, 0x14582D, 0x0B3319, 0x38C06A, 0x176435},
    // Bluffman: a comic-book night, navy and yellow
    {0x050A1C, 0x081028, 0x0D1736, 0x16244D, 0x3A4F8E, 0xF2F4FF, 0xA3B1D6,
     0xFFD21F, 0x3DDC84, 0xFF9F2E, 0xFF5A5A, 0x4DA3FF, 0xA78BFA, 0xC4B5FD, 0x6EE7B7, 0xFF7AA8,
     0x081028, 0x1D2E5E, 0x2A3F78, 0x16244D, 0xA3B1D6, 0x5A1620}};
struct Shape {
    int radius;
    uint8_t cardOpa;
    bool light;
};
const Shape kShape[1 + kThemePackN] = {{12, LV_OPA_80, false}, {0, 235, true},  {3, 224, false}, {2, 217, false},
                                       {16, 235, true},        {16, 230, true}, {4, 224, false}, {6, 217, false},
                                       {10, 236, false}};
int now = -1;

bool inPack(int t) { return t >= kThemePack && t < kThemePack + kThemePackN; }

Palette make(int i) // i: a row of kCol
{
    const uint32_t *c = kCol[i];
    Palette p;
    lv_color_t *const to[kCols] = {&p.bg, &p.bar, &p.card, &p.card2, &p.line, &p.text, &p.muted, &p.cyan, &p.green, &p.amber, &p.red, &p.blue,
                                   &p.violet, &p.lilac, &p.mint, &p.pink, &p.panel, &p.hover, &p.press, &p.note, &p.dim, &p.helpRow};
    for (int k = 0; k < kCols; k++)
        *to[k] = lv_color_hex(c[k]);
    p.radius = kShape[i].radius, p.cardOpa = kShape[i].cardOpa, p.light = kShape[i].light;
    return p;
}

int luma(lv_color_t c) { return (c.red * 54 + c.green * 183 + c.blue * 19) >> 8; }
} // namespace

Palette pal = make(0);

int paletteTheme() { return now; }

bool setPalette(int t)
{
    if (t == now)
        return false;
    now = t;
    pal = make(inPack(t) ? 1 + t - kThemePack : 0);
    return true;
}

lv_color_t ink(lv_color_t c)
{
    if (pal.light)
        for (int k = 0; k < 8 && luma(c) > 105; k++)
            c = lv_color_mix(pal.text, c, 60);
    return c;
}

void onPicture(lv_obj_t *l)
{
    if (!inPack(now))
        return;
    lv_obj_set_style_bg_color(l, pal.card, 0);
    lv_obj_set_style_bg_opa(l, pal.cardOpa, 0);
    lv_obj_set_style_radius(l, std::min(6, pal.radius), 0);
    lv_obj_set_style_pad_hor(l, 6, 0);
}

std::string hintText(const std::string &s)
{
    static const struct {
        const char *was;
        const lv_color_t &is;
    } kSwap[] = {{"#22D3EE ", pal.cyan}, {"#FBBF24 ", pal.amber}, {"#F87171 ", pal.red}};
    std::string o = s;
    for (const auto &w : kSwap) {
        char to[16];
        snprintf(to, sizeof(to), "#%02X%02X%02X ", w.is.red, w.is.green, w.is.blue);
        for (size_t at = 0; (at = o.find(w.was, at)) != std::string::npos; at += 8)
            o.replace(at, 8, to);
    }
    return o;
}

TvFonts tvFonts(int theme, int H)
{
    const int k = H >= 900 ? 2 : H >= 700 ? 1 : 0; // 1080p gets the big ones (crisp, nothing scaled up)
    // (small and body show names and packet text: they carry emoji, or fall back to a font that does)
    static const TvFonts kUsual[3] = {
        {&hx_emoji_12, &hx_emoji_14, &lv_font_montserrat_20, &lv_font_montserrat_28, &lv_font_montserrat_24},
        {&hx_emoji_14, &hx_emoji_18, &lv_font_montserrat_24, &lv_font_montserrat_40, &lv_font_montserrat_32},
        {&hx_emoji_18, &hx_emoji_24, &lv_font_montserrat_32, &lv_font_montserrat_48, &lv_font_montserrat_40}};
    static const TvFonts kMono[3] = {{&hx_tvmono_11, &hx_tvmono_13, &hx_tvmono_18, &hx_tvmono_28, &hx_tvmono_22},
                                     {&hx_tvmono_13, &hx_tvmono_16, &hx_tvmono_22, &hx_tvmono_36, &hx_tvmono_28},
                                     {&hx_tvmono_16, &hx_tvmono_22, &hx_tvmono_28, &hx_tvmono_44, &hx_tvmono_36}};
    // (a 540-line screen's small words stay as they are: 16-pixel letters would not fit its rows)
    static const TvFonts kPixel[3] = {{&hx_emoji_12, &hx_emoji_14, &hx_tvpix_16, &hx_tvpix_32, &hx_tvpix_24},
                                      {&hx_tvpix_16, &hx_tvpix_16, &hx_tvpix_24, &hx_tvpix_32, &hx_tvpix_32},
                                      {&hx_tvpix_16, &hx_tvpix_24, &hx_tvpix_32, &hx_tvpix_48, &hx_tvpix_32}};
    return theme == 10 ? kPixel[k] : theme == 12 || theme == 16 ? kMono[k] : kUsual[k];
}

void tvBackground(int theme, int w, int h, std::vector<uint8_t> &px)
{
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192)
        return;
    px.assign((size_t)w * (size_t)h * 2, 0);
    uint16_t *out = (uint16_t *)px.data();
    static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    std::vector<uint8_t> art;
    int32_t aw = 0, ah = 0;
    size_t len = 0;
    if (const uint8_t *png = inPack(theme) ? tvArt(theme - kThemePack, len) : nullptr)
        pngRgb(std::vector<uint8_t>(png, png + len), art, aw, ah);
    if (!art.empty()) { // smoothly to the screen's size (16:9 like the picture), a quarter of the way to the ground colour
        const int bR = pal.bg.red, bG = pal.bg.green, bB = pal.bg.blue;
        const bool sharp = theme == 10; // square pixels stay square
        for (int y = 0; y < h; y++) {
            const int64_t v = std::max<int64_t>(0, (((int64_t)2 * y + 1) * ah * 128) / h - 128); // the source row, in 256ths
            const int y0 = std::min<int>((int)(v >> 8), ah - 1), y1 = std::min(y0 + 1, ah - 1), fy = sharp ? 0 : (int)(v & 255);
            for (int x = 0; x < w; x++) {
                const int64_t u = std::max<int64_t>(0, (((int64_t)2 * x + 1) * aw * 128) / w - 128);
                const int x0 = std::min<int>((int)(u >> 8), aw - 1), x1 = std::min(x0 + 1, aw - 1), fx = sharp ? 0 : (int)(u & 255);
                const uint8_t *a = &art[((size_t)y0 * aw + x0) * 3], *b = &art[((size_t)y0 * aw + x1) * 3], *c = &art[((size_t)y1 * aw + x0) * 3],
                              *d = &art[((size_t)y1 * aw + x1) * 3];
                int m[3];
                for (int k = 0; k < 3; k++)
                    m[k] = ((a[k] * (256 - fx) + b[k] * fx) * (256 - fy) + (c[k] * (256 - fx) + d[k] * fx) * fy) >> 16;
                const int t = bayer[y & 3][x & 3];
                const int R = std::min(31, ((m[0] * 3 + bR) / 4 * 2 + t) >> 4), G = std::min(63, ((m[1] * 3 + bG) / 4 * 4 + t) >> 4),
                          B = std::min(31, ((m[2] * 3 + bB) / 4 * 2 + t) >> 4);
                out[(size_t)y * w + x] = (uint16_t)(R << 11 | G << 5 | B);
            }
        }
        return;
    }
    // the aurora: dark navy, a cyan glow low on the left and a violet one high on the right, dithered so the 16-bit
    // screen shows no bands
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const float u = (float)x / w, v = (float)y / h;
            const float c1 = std::max(0.f, 1.f - ((u - .18f) * (u - .18f) * 3.f + (v - .95f) * (v - .95f) * 4.f));
            const float c2 = std::max(0.f, 1.f - ((u - .85f) * (u - .85f) * 3.5f + (v - .05f) * (v - .05f) * 5.f));
            const float r = 10 + 34 * c2 * c2 + 6 * c1, g = 15 + 60 * c1 * c1 + 10 * c2, b = 20 + 70 * c1 * c1 + 80 * c2 * c2;
            const float t = bayer[y & 3][x & 3] / 16.f;
            const int R = std::min(31, (int)(r / 8.f + t)), G = std::min(63, (int)(g / 4.f + t)), B = std::min(31, (int)(b / 8.f + t));
            out[(size_t)y * w + x] = (uint16_t)(R << 11 | G << 5 | B);
        }
}
} // namespace hz
