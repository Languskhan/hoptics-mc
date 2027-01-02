// Browser demo only: the street map's tile engine (hoptics/ui/map/hx_tiles.h) for one thread. Instead of a worker
// that reads flash and downloads tiles, each view is drawn at once from tiles the page has already loaded from the
// demo's own folder (demo.js decodes them to RGB565); a tile not loaded yet is asked for and the view redrawn when it
// arrives. No network access from here. MIT licence, see LICENSE.
#include "map/hx_tiles.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

// the page: copies tile z/x/y into hx_demo_tile_buf() as 256x256 RGB565 and returns 1, or returns 0 and loads it
extern "C" __attribute__((import_module("hx"), import_name("tile"))) int hx_page_tile(int z, int x, int y);
static uint16_t tileBuf[256 * 256];
extern "C" __attribute__((export_name("hx_demo_tile_buf"))) uint16_t *hx_demo_tile_buf(void) { return tileBuf; }

namespace hoptics
{
static inline int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static inline int darkLum(int y) { return y >= 239 ? 22 + (y - 239) * 52 / 16 : 22 + (239 - y) * 190 / 239; }
// the same recolouring as the firmware's engine (hx_tiles.cpp recolor)
static void recolor(uint16_t *px, int n, MapStyle st)
{
    if (st == MapStyle::Light)
        return;
    for (int i = 0; i < n; i++) {
        uint16_t c = px[i];
        int r = (c >> 8) & 0xF8, g = (c >> 3) & 0xFC, b = (c << 3) & 0xF8;
        r |= r >> 5;
        g |= g >> 6;
        b |= b >> 5;
        const int y = (77 * r + 150 * g + 29 * b) >> 8, l = darkLum(y);
        int R, G, B;
        switch (st) {
        case MapStyle::Dark:
            R = clamp255(l + (r - y) * 7 / 10 - 2), G = clamp255(l + (g - y) * 7 / 10 + 1), B = clamp255(l + (b - y) * 7 / 10 + 7);
            break;
        case MapStyle::Red:
            R = clamp255(l * 21 / 20), G = l / 14, B = l / 16;
            break;
        default:
            R = clamp255(l * 21 / 20), G = clamp255(l * 3 / 4), B = l / 12;
            break;
        }
        px[i] = (uint16_t)(((R & 0xF8) << 8) | ((G & 0xFC) << 3) | (B >> 3));
    }
}

Blob::~Blob() { free(data); }
bool Blob::reserve(size_t n)
{
    if (n <= cap)
        return true;
    uint8_t *p = (uint8_t *)realloc(data, n);
    if (!p)
        return false;
    data = p, cap = n;
    return true;
}
bool Blob::append(const uint8_t *p, size_t n, size_t max)
{
    if (n > max || len > max - n || !reserve(len + n)) {
        overflow = true;
        return false;
    }
    memcpy(data + len, p, n);
    len += n;
    return true;
}
void Blob::reset(void) { len = 0, overflow = false; }

TileMap &TileMap::get(void)
{
    static TileMap t;
    return t;
}
void TileMap::setAllocator(void *(*a)(size_t), void (*r)(void *)) { longAlloc = a, longFree = r; }
uint16_t *TileMap::buffer(int16_t w, int16_t h)
{
    if (buf && bufW == w && bufH == h)
        return buf;
    free(buf);
    buf = nullptr, bufW = bufH = 0;
    if (w <= 0 || h <= 0 || w > 2048 || h > 2048)
        return nullptr;
    buf = (uint16_t *)malloc((size_t)w * h * 2);
    if (buf)
        bufW = w, bufH = h;
    return buf;
}
// draws req into the buffer now; tiles the page doesn't have yet are left as background (and asked for)
void TileMap::renderView(uint32_t)
{
    const MapView &v = req;
    if (!buf || v.w != bufW || v.h != bufH || !enabled)
        return;
    std::fill_n(buf, (size_t)v.w * v.h, v.bg);
    const int32_t n = 1 << v.z;
    uint8_t need = 0, shown = 0;
    for (int32_t ty = v.oy >> 8; ty * 256 < v.oy + v.h; ty++)
        for (int32_t tx = v.ox >> 8; tx * 256 < v.ox + v.w; tx++) {
            if (ty < 0 || ty >= n)
                continue;
            need++;
            const uint32_t x = (uint32_t)(((tx % n) + n) % n);
            if (v.topo || !hx_page_tile(v.z, (int)x, ty)) // the demo has no topo pictures: the plain map, as without Wi-Fi
                continue;
            shown++;
            const int32_t dx = tx * 256 - v.ox, dy = ty * 256 - v.oy;
            const int32_t x0 = std::max<int32_t>(0, -dx), x1 = std::min<int32_t>(256, v.w - dx);
            for (int32_t r = std::max<int32_t>(0, -dy); r < 256 && dy + r < v.h; r++) {
                uint16_t *row = tileBuf + r * 256;
                recolor(row + x0, x1 - x0, v.style);
                memcpy(buf + (dy + r) * v.w + dx + x0, row + x0, (size_t)(x1 - x0) * 2);
            }
        }
    stat.need = need, stat.shown = shown, stat.pending = (uint8_t)(need - shown);
    dirty = true;
}
void TileMap::request(const MapView &v)
{
    if (v.same(req))
        return;
    req = v;
    renderView(0);
}
void TileMap::shiftAndRequest(int32_t, int32_t, const MapView &v)
{
    req = v;
    renderView(0);
}
void TileMap::setEnabled(bool on) { enabled = on; }
MapStatus TileMap::status(void)
{
    MapStatus s = stat;
    s.enabled = enabled;
    s.online = !req.topo;
    s.problem = MapStatus::NONE;
    return s;
}
void TileMap::clearSaved(void) { renderView(0); } // demo: nothing is saved; draws the view again (new tiles loaded)
void TileMap::startWorker(void) {}
TileMap::ImportResult TileMap::importTile(uint8_t, uint32_t, uint32_t, const uint8_t *, size_t, uint32_t) { return BAD; }
void TileMap::hostSetup(const char *, const char *) {}
void TileMap::hostSetOnline(bool) {}
void TileMap::hostSetDownload(const char *) {}
} // namespace hoptics

// a tile the page was asked for has arrived: the same view drawn again with what is loaded now
extern "C" __attribute__((export_name("hx_demo_tiles_changed"))) void hx_demo_tiles_changed(void) { hoptics::TileMap::get().clearSaved(); }
