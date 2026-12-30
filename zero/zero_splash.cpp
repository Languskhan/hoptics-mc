// Hoptics Zero: the start-up splash's pictures. MIT licence, see LICENSE.
#include "zero_splash.h"
#include "zero_splash_text.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace hz
{
namespace
{
constexpr int W = kSplashW, H = kSplashH;
constexpr float PI = 3.14159265f;
struct Rgb {
    float r, g, b;
};
constexpr Rgb hex(uint32_t c) { return {(float)(c >> 16 & 255), (float)(c >> 8 & 255), (float)(c & 255)}; }
constexpr Rgb BG = hex(0x0A0F14), CYAN = hex(0x22D3EE), GREEN = hex(0x34D399), VIOLET = hex(0xA78BFA), BLUE = hex(0x5B8DEF),
              TEXT = hex(0xE6EDF3), MUTED = hex(0x8695A5), LINE = hex(0x243141), WHITE = hex(0xFFFFFF), GREY = hex(0x6D7F8F);

float clamp1(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
float seg(float t, float a, float b) { return clamp1((t - a) / (b - a)); }
float ease(float x) { return 1 - (1 - x) * (1 - x) * (1 - x); }
float smooth(float x) { return x * x * (3 - 2 * x); }
float frac(float x) { return x - std::floor(x); }
Rgb mix(Rgb a, Rgb b, float f) { return {a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f}; }

Rgb px[W * H];
void put(int x, int y, Rgb c, float a)
{
    if ((unsigned)x < (unsigned)W && (unsigned)y < (unsigned)H && a > 0)
        px[y * W + x] = mix(px[y * W + x], c, a > 1 ? 1 : a);
}
// f(distance from the point) covers each pixel within r of it
template <class F> void around(float cx, float cy, float r, Rgb c, F f)
{
    const int x0 = std::max(0, (int)(cx - r - 1)), x1 = std::min(W - 1, (int)(cx + r + 1));
    const int y0 = std::max(0, (int)(cy - r - 1)), y1 = std::min(H - 1, (int)(cy + r + 1));
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            const float dx = x + .5f - cx, dy = y + .5f - cy;
            put(x, y, c, f(std::sqrt(dx * dx + dy * dy)));
        }
}
void dot(float x, float y, float r, Rgb c, float glow = 0, float a = 1)
{
    if (r <= 0)
        return;
    if (glow > 0)
        around(x, y, r * 4, c, [=](float d) { return .55f * glow * a * (1 - d / (r * 4)); });
    around(x, y, r, c, [=](float d) { return a * clamp1(r + .5f - d); });
}
void ring(float x, float y, float r, float w, Rgb c, float a)
{
    if (a > .004f)
        around(x, y, r + w, c, [=](float d) { return a * clamp1(w / 2 + .5f - std::fabs(d - r)); });
}
void line(float x0, float y0, float x1, float y1, float w, Rgb c, float a)
{
    if (a <= 0)
        return;
    const float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    const int ax = std::max(0, (int)(std::min(x0, x1) - w - 1)), bx = std::min(W - 1, (int)(std::max(x0, x1) + w + 1));
    const int ay = std::max(0, (int)(std::min(y0, y1) - w - 1)), by = std::min(H - 1, (int)(std::max(y0, y1) + w + 1));
    for (int y = ay; y <= by; y++)
        for (int x = ax; x <= bx; x++) {
            const float ux = x + .5f - x0, uy = y + .5f - y0, k = len2 > 0 ? clamp1((ux * dx + uy * dy) / len2) : 0;
            const float ex = ux - k * dx, ey = uy - k * dy;
            put(x, y, c, a * clamp1(w / 2 + .5f - std::sqrt(ex * ex + ey * ey)));
        }
}
// part of a circle, round at the ends, its colour from a to b along the way
void arc(float x, float y, float r, float from, float to, float w, Rgb a, Rgb b, float op)
{
    const int n = std::max(1, (int)((to - from) * r / 3));
    static float cover[W * H];
    std::fill(cover, cover + W * H, 0.f);
    for (int i = 0; i < n; i++) { // the pieces overlap: the most any covers counts once
        const float p = from + (to - from) * i / n, q = from + (to - from) * (i + 1) / n;
        const float x0 = x + r * std::cos(p), y0 = y + r * std::sin(p), dx = x + r * std::cos(q) - x0, dy = y + r * std::sin(q) - y0;
        const float len2 = std::max(1e-6f, dx * dx + dy * dy);
        const int ax = std::max(0, (int)(std::min(x0, x0 + dx) - w)), bx = std::min(W - 1, (int)(std::max(x0, x0 + dx) + w + 1));
        const int ay = std::max(0, (int)(std::min(y0, y0 + dy) - w)), by = std::min(H - 1, (int)(std::max(y0, y0 + dy) + w + 1));
        for (int yy = ay; yy <= by; yy++)
            for (int xx = ax; xx <= bx; xx++) {
                const float ux = xx + .5f - x0, uy = yy + .5f - y0, k = clamp1((ux * dx + uy * dy) / len2);
                const float ex = ux - k * dx, ey = uy - k * dy;
                float &c = cover[yy * W + xx];
                c = std::max(c, clamp1(w / 2 + .5f - std::sqrt(ex * ex + ey * ey)));
            }
    }
    for (int i = 0; i < W * H; i++)
        if (cover[i] > 0)
            put(i % W, i / W, mix(a, b, clamp1(((i % W) - x - (i / W) + y) / (4 * r) + .5f)), cover[i] * op);
}
void text(const SplashText &s, float penX, int base, Rgb c, float a)
{
    const int x0 = (int)std::lround(penX) + s.dx, y0 = base + s.dy;
    if (a > 0)
        for (int y = 0; y < s.h; y++)
            for (int x = 0; x < s.w; x++)
                put(x0 + x, y0 + y, c, a * s.px[y * s.w + x] / 255.f);
}
void middle(const SplashText &s, int base, Rgb c, float a) { text(s, (W - s.adv) / 2, base, c, a); }

// HOPTICS ZERO, a letter at a time from t0
void word(int base, float t, float t0)
{
    constexpr int n = (int)(sizeof(kWord) / sizeof(kWord[0]));
    float width = 8;
    for (const SplashText &g : kWord)
        width += g.adv + 1.5f;
    float x = (W - width + 1.5f) / 2;
    for (int i = 0; i < n; i++) {
        const float p = ease(seg(t, t0 + i * .07f, t0 + i * .07f + .5f));
        if (i == 7) // the space
            x += 8;
        text(kWord[i], x, base + (int)std::lround((1 - p) * 9), i >= 7 ? CYAN : TEXT, p);
        x += kWord[i].adv + 1.5f;
    }
}
void foot(float t, float bar, int tagBase, float tagAt)
{
    if (tagBase)
        middle(kTag, tagBase, MUTED, seg(t, tagAt, tagAt + .7f));
    const float a = seg(t, .4f, .9f);
    middle(kStarting, 149, MUTED, a);
    for (int x = 90; x < 230; x++)
        for (int y = 157; y < 161; y++)
            put(x, y, mix(LINE, CYAN, clamp1(bar * 140 - (x - 90))), a);
}
void ground(Rgb top, Rgb bottom)
{
    for (int y = 0; y < H; y++)
        std::fill(px + y * W, px + (y + 1) * W, mix(top, bottom, (float)y / H));
}
uint32_t mixBits(uint32_t x)
{
    x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu;
    return x ^ x >> 16;
}
float noise(int x, int n) { return (mixBits((uint32_t)x * 131u + (uint32_t)n * 7919u) & 0xFFFF) / 65536.f; }

// 0: the logo the other Hoptics boards start with, sending
void signal(float t, float bar)
{
    ground(BG, hex(0x121B25));
    const float x = 160, y = 58;
    for (int i = 0; i < 4; i++) {
        const float q = frac(t * .45f + i / 4.f);
        ring(x, y, 10 + q * 190, 1.5f, CYAN, .16f * (1 - q) * seg(t, .4f, 1.2f));
    }
    const Rgb col[3] = {CYAN, GREEN, VIOLET};
    for (int i = 0; i < 3; i++) {
        const float p = ease(seg(t, .8f + i * .45f, 1.5f + i * .45f)), beat = .6f + .4f * std::max(0.f, std::sin(t * 4 - i * 1.1f));
        if (p > 0)
            arc(x, y, 19.f + i * 13, -PI / 2 - .87f * p, -PI / 2 + .87f * p, 4, col[i], col[i], p * beat);
    }
    dot(x, y, 8 * ease(seg(t, 0, .6f)), CYAN, .7f + .3f * std::sin(t * 4));
    word(104, t, 2.2f);
    foot(t, bar, 124, 3.6f);
}

// 1: a message hops across the mesh, lands, and draws the Hoptics badge
struct Pt {
    float x, y;
};
const Pt NODES[] = {{14, 132}, {52, 104}, {88, 132}, {104, 76}, {60, 42},  {22, 66},  {132, 24}, {160, 48}, {204, 22}, {222, 74},
                    {262, 46}, {300, 20}, {304, 72}, {270, 108}, {232, 130}, {296, 140}, {24, 18},  {186, 118}, {132, 118}};
constexpr int kNodes = sizeof(NODES) / sizeof(NODES[0]);
const int HOPS[] = {0, 1, 5, 4, 3, 7};
constexpr int kHops = sizeof(HOPS) / sizeof(HOPS[0]);

void badge(float x, float y, float r, float p)
{
    const float round = ease(seg(p, 0, .5f)), k = seg(p, .4f, 1) * 3;
    if (round > 0)
        arc(x, y, r, -PI / 2, -PI / 2 + 2 * PI * round, 3, CYAN, VIOLET, 1);
    if (k <= 0)
        return;
    const Pt q[4] = {{x - .58f * r, y + .3f * r}, {x - .2f * r, y - .22f * r}, {x + .12f * r, y + .12f * r}, {x + .52f * r, y - .42f * r}};
    const Rgb col[4] = {CYAN, GREEN, BLUE, VIOLET};
    for (int i = 0; i < 3; i++) {
        const float f = clamp1(k - i);
        if (f > 0)
            line(q[i].x, q[i].y, q[i].x + (q[i + 1].x - q[i].x) * f, q[i].y + (q[i + 1].y - q[i].y) * f, 3, mix(CYAN, VIOLET, (i + .5f) / 3), 1);
    }
    for (int i = 0; i < 4; i++)
        if (k >= i)
            dot(q[i].x, q[i].y, r * .13f, col[i]);
}
void firstHop(float t, float bar)
{
    ground(hex(0x081018), hex(0x0D1A22));
    const float done = seg(t, 4, 4.7f), dim = 1 - .72f * done;
    for (int i = 0; i < kNodes; i++)
        for (int j = i + 1; j < kNodes; j++) {
            const Pt &a = NODES[i], &b = NODES[j];
            if (std::hypot(a.x - b.x, a.y - b.y) < 63)
                line(a.x, a.y, b.x, b.y, 1, hex(0x4F7F93), .5f * dim * seg(t, .3f + a.x / 420, .9f + a.x / 420));
        }
    const float k = seg(t, 1, 4) * (kHops - 1);
    for (int i = 0; i + 1 < kHops; i++) {
        const float f = clamp1(k - i);
        if (f <= 0)
            continue;
        const Pt &a = NODES[HOPS[i]], &b = NODES[HOPS[i + 1]];
        const float x = a.x + (b.x - a.x) * smooth(f), y = a.y + (b.y - a.y) * smooth(f);
        line(a.x, a.y, x, y, 2, CYAN, .9f * (1 - .75f * done));
        if (f < 1)
            dot(x, y, 3, WHITE, 1);
    }
    const Rgb col[4] = {CYAN, GREEN, VIOLET, BLUE};
    for (int i = 0; i < kNodes; i++) {
        if (i == HOPS[kHops - 1] && done > 0)
            continue; // the badge takes its place
        int hop = -1;
        for (int j = 0; j < kHops; j++)
            if (HOPS[j] == i)
                hop = j;
        const bool on = hop >= 0 && t > 1 && k >= hop;
        const float p = ease(seg(t, NODES[i].x / 420, .5f + NODES[i].x / 420));
        dot(NODES[i].x, NODES[i].y, (on ? 4 : 2.6f) * p, on ? CYAN : col[i % 4], on ? 1 : .5f, dim);
        const float q = on ? seg(k, hop, hop + .9f) : 1;
        if (q < 1)
            ring(NODES[i].x, NODES[i].y, 4 + q * 18, 1.5f, CYAN, .7f * (1 - q));
    }
    if (t > 4)
        badge(160, 45, 27, seg(t, 4, 5.4f));
    word(105, t, 4.9f);
    foot(t, bar, 125, 6);
}

// 2: the name comes in on a radio waterfall
constexpr int kTop = 30, kFall = 107, kNameAt = 60; // where the waterfall starts, how tall it is, the line the name starts on
float heard(int x, int n, float calm)
{
    float v = .1f + .17f * noise(x, n) + .05f * std::sin(x * .04f);
    if (std::abs(x - 52) < 2)
        v += .3f; // two carriers, one of them keyed
    if (std::abs(x - 268) < 2 && ((unsigned)n >> 3) % 3)
        v += .36f;
    if (n > 18 && n < 44 && std::abs(x - 95 - ((n - 18) * 6) % 130) < 2) // a chirp
        v += .55f;
    v *= 1 - .6f * calm;
    const int row = kBig.h - 1 - (n - kNameAt), col = x - (W - kBig.w) / 2;
    if (row >= 0 && row < kBig.h && col >= 0 && col < kBig.w)
        v += kBig.px[row * kBig.w + col] / 255.f * (.72f + .2f * noise(x, n + 5000) * (1 - calm));
    return clamp1(v);
}
Rgb heat(float v)
{
    static const Rgb p[6] = {hex(0x040818), hex(0x0E225C), hex(0x146E96), CYAN, hex(0xC8FAF0), WHITE};
    const float f = v * 4.999f;
    return mix(p[(int)f], p[(int)f + 1], f - (int)f);
}
void waterfall(float t, float bar)
{
    std::fill(px, px + W * H, hex(0x080D14));
    const float s = seg(t, 0, 5), calm = seg(t, 4.6f, 6);
    const int now = (int)(-20 + s * (2 - s) * 152); // the newest line: fast at first, then it settles
    for (int y = 0; y < kFall; y++)
        for (int x = 0; x < W; x++)
            px[(kTop + y) * W + x] = heat(heard(x, now - y, calm));
    float px0 = 0, py0 = 0;
    for (int x = 0; x < W; x += 2) { // the newest line again, as a spectrum
        const float y = kTop - 3 - std::min(24.f, (heard(x, now, calm) + .12f * noise(x, 9000 + (int)(t * 20))) * 22);
        if (x)
            line(px0, py0, (float)x, y, 1, GREEN, 1);
        px0 = (float)x, py0 = y;
    }
    foot(t, bar, 0, 0);
}

// 3: repeaters answer each other along a ridge as the aurora fades into dawn
const Pt PEAKS[] = {{36, 92}, {112, 70}, {206, 82}, {286, 62}};
void hill(const std::vector<float> &top, Rgb c)
{
    for (int x = 0; x < W; x++) {
        const int y0 = (int)top[x];
        put(x, y0, c, 1 - (top[x] - y0));
        for (int y = std::max(0, y0 + 1); y < H; y++)
            px[y * W + x] = c;
    }
}
void ridgeline(float t, float bar)
{
    static const std::vector<float> far = [] {
        std::vector<float> v(W);
        for (int x = 0; x < W; x++)
            v[x] = 78 + 9 * std::sin(x * .03f + 1) + 5 * std::sin(x * .071f);
        return v;
    }(), near = [] {
        std::vector<float> v(W);
        for (int x = 0; x < W; x++) {
            v[x] = 122;
            for (const Pt &p : PEAKS)
                v[x] = std::min(v[x], p.y + 8 + std::fabs(x - p.x) * .62f + 2.5f * std::sin(x * .4f));
        }
        return v;
    }(), front = [] {
        std::vector<float> v(W);
        for (int x = 0; x < W; x++)
            v[x] = 134 + 5 * std::sin(x * .035f) + 3 * std::sin(x * .09f);
        return v;
    }();
    const float dawn = smooth(seg(t, 1, 7.5f));
    const Rgb a = mix(hex(0x060A18), hex(0x182654), dawn), b = mix(hex(0x0A1828), hex(0x7A5496), dawn), c = mix(hex(0x0C2834), hex(0xFFA070), dawn);
    for (int y = 0; y < H; y++)
        std::fill(px + y * W, px + (y + 1) * W, y < 72 ? mix(a, b, y / 72.f) : mix(b, c, seg((float)y, 72, 120)));
    for (int i = 0; i < 46; i++) // stars
        put((int)(noise(i, 1) * W), (int)(noise(i, 2) * 66), WHITE, (1 - dawn) * (.3f + .6f * std::fabs(std::sin(t * 1.5f + i))));
    const struct { Rgb c; float y, f; } veil[3] = {{GREEN, 20, .021f}, {CYAN, 30, .017f}, {VIOLET, 12, .025f}};
    for (int i = 0; i < 3; i++)
        for (int x = 0; x < W; x++) {
            const float y0 = veil[i].y + 9 * std::sin(x * veil[i].f + t * .7f + i * 2);
            for (int y = 0; y < 34; y++)
                put(x, (int)y0 + y, veil[i].c, .3f * (1 - dawn * .85f) * (1 - y / 34.f));
        }
    hill(far, mix(hex(0x0C1E2C), hex(0x7E5482), dawn));
    hill(near, mix(hex(0x09141E), hex(0x30284E), dawn));
    hill(front, BG);
    for (int i = 0; i < 4; i++) {
        const Pt &p = PEAKS[i];
        const bool on = t > 1 + i * .7f;
        line(p.x, p.y + 10, p.x, p.y - 6, 1.5f, on ? TEXT : GREY, 1);
        dot(p.x, p.y - 7, 2.4f, on ? CYAN : GREY, on ? 1 : 0);
        const float f = i < 3 ? smooth(seg(t, 1.1f + i * .7f, 1.7f + i * .7f)) : 0;
        if (f > 0) { // the message in the air, dashed
            const Pt &q = PEAKS[i + 1];
            float lx = p.x, ly = p.y - 7;
            for (int k = 1; k <= 32 && k / 32.f <= f; k++) {
                const float s = k / 32.f, x = p.x + (q.x - p.x) * s, y = p.y - 7 + (q.y - p.y) * s - 22 * std::sin(s * PI);
                if (k % 2)
                    line(lx, ly, x, y, 1, CYAN, .85f);
                lx = x, ly = y;
            }
        }
        const float w = frac(t * .8f + i * .3f);
        if (on)
            ring(p.x, p.y - 7, 3 + w * 14, 1, CYAN, .5f * (1 - w));
    }
    word(34, t, 3.6f);
    foot(t, bar, 0, 0);
}

void toRgb565(uint16_t *out)
{
    static const float order[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5}; // dithered: no bands in the skies
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const Rgb &c = px[y * W + x];
            const float d = order[(y & 3) * 4 + (x & 3)] / 16.f;
            const int r = std::min(31, (int)(c.r * 31 / 255 + d)), g = std::min(63, (int)(c.g * 63 / 255 + d)), b = std::min(31, (int)(c.b * 31 / 255 + d));
            out[y * W + x] = (uint16_t)(std::max(0, r) << 11 | std::max(0, g) << 5 | std::max(0, b));
        }
}
} // namespace

void splashFrame(int which, float t, float bar, uint16_t *out)
{
    t = t > 0 ? std::min(t, 3600.f) : 0; // (not a number: 0)
    bar = bar > 0 ? std::min(bar, 1.f) : 0;
    switch (which) {
    case 1: firstHop(t, bar); break;
    case 2: waterfall(t, bar); break;
    case 3: ridgeline(t, bar); break;
    default: signal(t, bar); break;
    }
    toRgb565(out);
}

void splashStill(uint16_t *out)
{
    ground(BG, hex(0x121B25));
    badge(160, 52, 27, 1);
    word(112, 60, 0);
    middle(kTag, 133, MUTED, 1);
    toRgb565(out);
}

// The file: "SPLASH ASM", then the LCD's bus and its set-up commands, each 0x10 0 0, a 16-bit length and the bytes to
// send. The picture is 320 of those in a row, 170 pixels each (big-endian RGB565, the LCD upright): the first starts
// with 0x2C, the LCD's "here come the pixels", and the rest have a 1 as their third byte (they carry on from it).
bool splashPowerOn(uint8_t *file, size_t len, const uint16_t *pic)
{
    constexpr size_t kRow = 340, kRows = 320, kFirst = 6, kNext = 5, kAll = kFirst + kRow + (kRows - 1) * (kNext + kRow);
    static const uint8_t first[kFirst] = {0x10, 0, 0, 0x55, 1, 0x2C}, next[kNext] = {0x10, 0, 1, 0x54, 1};
    if (!file || len < 10 + kAll || memcmp(file, "SPLASH ASM", 10))
        return false;
    uint8_t *const at = std::search(file + 10, file + len, first, first + kFirst);
    if ((size_t)(file + len - at) < kAll)
        return false;
    for (size_t r = 1; r < kRows; r++)
        if (memcmp(at + kFirst + kRow + (r - 1) * (kNext + kRow), next, kNext))
            return false;
    static uint16_t still[W * H];
    if (!pic)
        splashStill(still), pic = still;
    for (int r = 0; r < W; r++) { // the LCD's top row is the picture's right-hand column
        uint8_t *d = at + kFirst + (size_t)r * (kNext + kRow);
        for (int c = 0; c < H; c++, d += 2) {
            const uint16_t v = pic[c * W + (W - 1 - r)];
            d[0] = (uint8_t)(v >> 8), d[1] = (uint8_t)v;
        }
    }
    return true;
}
} // namespace hz
