// Hoptics street map engine (see hx_tiles.h). MIT licence. Written for Hoptics MT by the same author and
// relicensed here under MIT for Hoptics-MC.
#include "hx_tiles.h"
#include <PNGdec.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <new>
#include <string>

#if defined(ARDUINO_ARCH_ESP32)
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hx_map_roots.h"
#include "hx_sd.h"
#include <HTTPClient.h>
#include <SD.h>
#include <SPIFFS.h>
#include <ff.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#else
#include <chrono>
#include <dirent.h>
#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <strings.h>
#include <vector>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#endif

#include "hx_gunzip.h"
#include "hx_pmtiles.h"

#if defined(ARDUINO_ARCH_ESP32)
#include "hx_log.h"
#define ILOG_INFO(fmt, ...) hxlog::line(fmt, ##__VA_ARGS__)
#else
#define ILOG_INFO(fmt, ...) printf("hoptics: " fmt "\n", ##__VA_ARGS__)
#endif
#define ILOG_WARN ILOG_INFO
#define ILOG_ERROR ILOG_INFO
#ifndef HOPTICS_VERSION
#define HOPTICS_VERSION "0"
#endif

namespace hoptics
{
namespace
{
// A distinct, stable User-Agent naming the app, as the OSM tile policy asks
constexpr const char *kUserAgent = "HopticsMC/" HOPTICS_VERSION " (MeshCore touch-screen firmware; ESP32)";
constexpr size_t kMaxTileBytes = 192 * 1024; // OSM tiles are 5-60 KB; anything bigger is refused
constexpr size_t kMaxSaved = 65536; // saved tiles listed at most (1 MB of list); more are dropped as if the store were full
constexpr uint32_t kMinKeepSecs = 7 * 24 * 3600; // policy minimum before an expired tile is re-checked
constexpr uint32_t kBlock = 4096;                // flash file system block
constexpr char kMagic[4] = {'H', 'M', 'T', '1'};

// The name to show for a pack: the file's own name without its folders or the ".pmtiles" on the end, which is the
// same for every pack and only eats the width the map has for it.
void packDisplayName(char *dst, size_t cap, const char *path)
{
    if (!cap)
        return;
    const char *slash = strrchr(path, '/');
    const char *base = slash ? slash + 1 : path;
    size_t n = strlen(base);
    if (n > 8)
        n -= 8; // ".pmtiles", already matched by isPmtilesName
    if (n >= cap)
        n = cap - 1;
    memcpy(dst, base, n);
    dst[n] = 0;
}

// ".pmtiles" at the end, either case; written out rather than using strcasecmp, which is not declared the same
// way on every build this file goes into
bool isPmtilesName(const char *name)
{
    const size_t n = strlen(name);
    const char *ext = ".pmtiles";
    const size_t e = 8;
    if (n <= e)
        return false;
    const char *s = name + n - e;
    for (size_t i = 0; i < e; i++) {
        char c = s[i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (c != ext[i])
            return false;
    }
    return true;
}


// header in front of every saved tile
struct SavedHeader {
    char magic[4];
    uint32_t fetched; // unix time it was downloaded or re-checked (0 = clock was not set)
    uint32_t maxAge;  // seconds, from the server's Cache-Control
    uint32_t pngLen;
    char etag[48];
};
static_assert(sizeof(SavedHeader) == 64, "saved tile header must stay 64 bytes");

#if defined(ARDUINO_ARCH_ESP32)
const char *kRoot = "/hmap";
uint32_t nowMs(void)
{
    return millis();
}
void sleepMs(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}
void *bigAlloc(size_t n)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(n);
}
void *bigRealloc(void *p, size_t n)
{
    void *q = heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return q ? q : realloc(p, n);
}
#else
std::string hostRoot = "/tmp/hoptics-map/hmap";
std::string hostSource;
std::atomic<bool> hostOnline{true};
std::string hostAgent; // set: download tiles missing from hostSource (Linux handhelds)
uint32_t nowMs(void)
{
    using namespace std::chrono;
    return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
void sleepMs(uint32_t ms)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}
void *bigAlloc(size_t n)
{
    return malloc(n);
}
void *bigRealloc(void *p, size_t n)
{
    return realloc(p, n);
}
#endif

// unix time, or 0 while the clock is not set
uint32_t wallClock(void)
{
    time_t t = time(nullptr);
    return t > 1704067200 ? (uint32_t)t : 0;
}

int32_t floorDiv(int32_t a, int32_t b)
{
    int32_t q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

// where saved tiles are kept, and the card's map packs (defined with the storage code below, per platform)
bool onCard(void);
uint64_t capBytes(void);
void findPacks(void);
bool packTile(uint8_t z, uint32_t x, uint32_t y, Blob &out);

uint64_t tileKey(uint8_t z, uint32_t x, uint32_t y)
{
    return ((uint64_t)z << 56) | ((uint64_t)x << 28) | y;
}

// a kept decoded tile: the tile plus its colour style (x < 2^18 leaves bits 46-55 free); never 0
uint64_t decodedKey(uint8_t z, uint32_t x, uint32_t y, MapStyle st)
{
    return tileKey(z, x, y) | ((uint64_t)st << 48) | (1ull << 55);
}

constexpr size_t kTilePx = 256 * 256;
constexpr size_t kKeepTiles = 16;                    // 2 MB at most: covers panning around a 4 x 4 tile area

uint16_t *allocDecoded(void)
{
#if defined(ARDUINO_ARCH_ESP32)
    // PSRAM only: internal RAM is the scarce kind, and a board without PSRAM just decodes as before
    // and only while a quarter of it stays free: 2 MB of 8, or 512 KB on the V4 kit, which has 2 MB in all
    static const size_t keepFree = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 4;
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < kTilePx * 2 + keepFree)
        return nullptr;
    return (uint16_t *)heap_caps_malloc(kTilePx * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return (uint16_t *)malloc(kTilePx * 2);
#endif
}

void freeDecoded(uint16_t *p)
{
#if defined(ARDUINO_ARCH_ESP32)
    heap_caps_free(p);
#else
    free(p);
#endif
}

void tilePath(char *out, size_t n, uint8_t z, uint32_t x, uint32_t y)
{
#if defined(ARDUINO_ARCH_ESP32)
    if (hxsd::mounted()) // the card has folders: one per column, so no folder gets long (FAT looks names up in order)
        snprintf(out, n, "/hoptics/tiles/%u/%u/%u.hmt", (unsigned)z, (unsigned)x, (unsigned)y);
    else // SPIFFS has no folders: every file is listed from the root by its whole path
        snprintf(out, n, "%s/%u/%u_%u.hmt", kRoot, (unsigned)z, (unsigned)x, (unsigned)y);
#else
    snprintf(out, n, "%s/%u/%u_%u.hmt", hostRoot.c_str(), (unsigned)z, (unsigned)x, (unsigned)y);
#endif
}

// ------------------------------------------------------------------ colours
// The tiles are made for a white page. Dark themes flip lightness but keep hue, so land goes dark,
// roads and labels go light, water stays blue and parks green; the night themes go monochrome.
inline int clamp255(int v)
{
    return v < 0 ? 0 : (v > 255 ? 255 : v);
}

// map a tile luminance to the dark-map one: OSM's land (~239) becomes the darkest tone, white roads
// lift a little above it, everything darker than land (labels, outlines) comes up towards white
inline int darkLum(int y)
{
    return y >= 239 ? 22 + (y - 239) * 52 / 16 : 22 + (239 - y) * 190 / 239;
}

void recolor(uint16_t *px, int n, MapStyle st)
{
    if (st == MapStyle::Light)
        return;
    for (int i = 0; i < n; i++) {
        uint16_t c = px[i];
        int r = (c >> 8) & 0xF8, g = (c >> 3) & 0xFC, b = (c << 3) & 0xF8;
        r |= r >> 5;
        g |= g >> 6;
        b |= b >> 5;
        int y = (77 * r + 150 * g + 29 * b) >> 8;
        int l = darkLum(y);
        int R, G, B;
        switch (st) {
        case MapStyle::Dark: // keep 70% of the colour around the new lightness, slight blue cast like the theme
            R = clamp255(l + (r - y) * 7 / 10 - 2);
            G = clamp255(l + (g - y) * 7 / 10 + 1);
            B = clamp255(l + (b - y) * 7 / 10 + 7);
            break;
        case MapStyle::Red: // red on black only
            R = clamp255(l * 21 / 20);
            G = l / 14;
            B = l / 16;
            break;
        default: // Amber phosphor
            R = clamp255(l * 21 / 20);
            G = clamp255(l * 3 / 4);
            B = l / 12;
            break;
        }
        px[i] = (uint16_t)(((R & 0xF8) << 8) | ((G & 0xFC) << 3) | (B >> 3));
    }
}

#if defined(ARDUINO_ARCH_ESP32)
// HTTPClient::writeToStream() target that grows a Blob
class BlobStream : public Stream
{
  public:
    explicit BlobStream(Blob &b) : blob(b) {}
    size_t write(uint8_t c) override { return write(&c, 1); }
    size_t write(const uint8_t *p, size_t n) override { return blob.append(p, n, kMaxTileBytes) ? n : 0; }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }

  private:
    Blob &blob;
};
#endif
} // namespace

// ------------------------------------------------------------------ Blob
Blob::~Blob()
{
    free(data);
}

bool Blob::reserve(size_t n)
{
    if (n <= cap)
        return true;
    uint8_t *p = (uint8_t *)(data ? bigRealloc(data, n) : bigAlloc(n));
    if (!p)
        return false;
    data = p;
    cap = n;
    return true;
}

bool Blob::append(const uint8_t *p, size_t n, size_t max)
{
    if (len + n > max) {
        overflow = true;
        return false;
    }
    if (len + n > cap && !reserve(std::min(max, std::max(len + n, cap * 2 + 4096))))
        return false;
    memcpy(data + len, p, n);
    len += n;
    return true;
}

void Blob::reset(void)
{
    len = 0;
    overflow = false;
}

// ------------------------------------------------------------------ UI-task API
// In internal RAM on the radios, where `new` means PSRAM (hx_psram_new.cpp): the object holds the flags the screen and the
// worker share (std::atomic), and the ESP32-S3's compare-and-swap can't be relied on in PSRAM: ESP-IDF works around it,
// but only in versions newer than this Arduino core's. Its big buffers are separate and stay in PSRAM.
TileMap *TileMap::make(void)
{
#if defined(ARDUINO_ARCH_ESP32)
    void *p = heap_caps_malloc(sizeof(TileMap), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (p)
        return new (p) TileMap();
#endif
    return new TileMap();
}

TileMap &TileMap::get(void)
{
    static TileMap *inst = make();
    return *inst;
}

TileMap &TileMap::second(void)
{
    static TileMap *inst = make();
    return *inst;
}

void TileMap::setAllocator(void *(*alloc)(size_t), void (*release)(void *))
{
    longAlloc = alloc;
    longFree = release;
}

uint16_t *TileMap::buffer(int16_t w, int16_t h)
{
    std::lock_guard<std::mutex> lk(bufLock);
    if (buf && bufW == w && bufH == h)
        return buf;
    if (buf) {
        if (longFree)
            longFree(buf);
        else
            free(buf);
        buf = nullptr;
        bufW = bufH = 0;
        gen++; // anything the worker was drawing belongs to the old buffer
    }
    if (w <= 0 || h <= 0)
        return nullptr;
    size_t n = (size_t)w * h * 2;
    buf = (uint16_t *)(longAlloc ? longAlloc(n) : malloc(n));
    if (!buf) {
        ILOG_ERROR("Hoptics map: no memory for a %dx%d view", w, h);
        return nullptr;
    }
    bufW = w;
    bufH = h;
    return buf;
}

void TileMap::request(const MapView &v)
{
    {
        std::lock_guard<std::mutex> lk(reqLock);
        if (v.same(req) && (started || (idleGen.load() == gen.load() && !(incomplete && online()))))
            return; // nothing new to draw (a worker that ended is only woken for a new view, or once Wi-Fi is back)
        req = v;
    }
    gen++;
    startWorker();
}

void TileMap::shiftAndRequest(int32_t dx, int32_t dy, const MapView &v)
{
    {
        // the buffer moves and the new view takes over in one step, so the worker can never
        // paint a row of the old view onto the moved picture
        std::lock_guard<std::mutex> lk(bufLock);
        if (buf && bufW == v.w && bufH == v.h && (dx || dy)) {
            const int32_t w = bufW, h = bufH;
            if (std::abs(dx) >= w || std::abs(dy) >= h) {
                std::fill_n(buf, (size_t)w * h, v.bg);
            } else {
                const int32_t cw = w - std::abs(dx); // columns that stay visible
                const int32_t sx = dx < 0 ? -dx : 0, tx = dx > 0 ? dx : 0;
                if (dy > 0) {
                    for (int32_t y = h - 1; y >= dy; y--)
                        memmove(buf + y * w + tx, buf + (y - dy) * w + sx, cw * 2);
                } else {
                    for (int32_t y = 0; y < h + dy; y++)
                        memmove(buf + y * w + tx, buf + (y - dy) * w + sx, cw * 2);
                }
                // uncovered rows and columns
                for (int32_t y = 0; y < h; y++) {
                    uint16_t *r = buf + y * w;
                    if ((dy > 0 && y < dy) || (dy < 0 && y >= h + dy)) {
                        std::fill_n(r, w, v.bg);
                        continue;
                    }
                    if (dx > 0)
                        std::fill_n(r, dx, v.bg);
                    else if (dx < 0)
                        std::fill_n(r + w + dx, -dx, v.bg);
                }
            }
            dirty = true;
        }
        std::lock_guard<std::mutex> rk(reqLock);
        req = v;
        gen++;
    }
    startWorker();
}

void TileMap::setEnabled(bool on)
{
    if (enabled.exchange(on) != on)
        gen++;
}

namespace
{
// Defined once per platform further down, beside that platform's pack. False when no pack is open.
bool packInfo(uint8_t *minz, uint8_t *maxz, const char **name, float *w, float *so, float *e, float *n);
const char *packProblem(void); // empty when there is nothing to report
bool cardSlot(void);
} // namespace

MapStatus TileMap::status(void)
{
    MapStatus s;
    {
        std::lock_guard<std::mutex> lk(statLock);
        s = stat;
    }
    s.enabled = enabled.load();
    s.online = online();
    s.onCard = onCard();
    s.capKB = (uint32_t)(capBytes() / 1024);
    s.cardSlot = cardSlot();
    snprintf(s.packProblem, sizeof(s.packProblem), "%s", packProblem());
    const char *pn = nullptr;
    s.packOpen = packInfo(&s.packMinZ, &s.packMaxZ, &pn, &s.packW, &s.packS, &s.packE, &s.packN);
    if (s.packOpen && pn)
        snprintf(s.packName, sizeof(s.packName), "%s", pn);
    if (s.online && s.problem == MapStatus::OFFLINE)
        s.problem = MapStatus::NONE; // Wi-Fi came up; the worker retries shortly
    return s;
}

void TileMap::clearSaved(void)
{
    wipeRequested = true;
    startWorker();
}

#if defined(ARDUINO_ARCH_ESP32)
namespace
{
WiFiClientSecure *tls = nullptr; // the worker's connection to the tile server
HTTPClient *http = nullptr;
} // namespace
#endif

// ------------------------------------------------------------------ worker
void TileMap::startWorker(void)
{
    bool was = false;
    if (!started.compare_exchange_strong(was, true))
        return; // one is running
#if defined(ARDUINO_ARCH_ESP32)
    // lowest priority: it only uses time the UI and the mesh loop leave over. The stack stays in
    // internal RAM because the worker writes flash.
    xTaskCreatePinnedToCore(
        [](void *p) {
            ((TileMap *)p)->workerLoop();
            vTaskDelete(nullptr);
        },
        "hoptics-map", 12 * 1024, this, 0, nullptr, tskNO_AFFINITY);
#else
    std::thread([this] { workerLoop(); }).detach();
#endif
}

void TileMap::workerLoop(void)
{
    findPacks();
    loadIndex();
    publishStatus();
    uint32_t done = gen.load() - 1;
    uint32_t lastTry = 0, idleSince = nowMs();
    for (;;) {
        if (wipeRequested.exchange(false)) {
            dropDecoded();
            wipeSaved();
            publishStatus();
        }
        takeImport();
        flushIndex(); // the saved-tile list, after any change
        const uint32_t g = gen.load();
        if (!enabled.load()) {
            idleGen = g;
            dropDecoded(); // the map is off: its PSRAM goes back
            sleepMs(100);
            if (nowMs() - idleSince > 15000 && retire(g))
                return;
            continue;
        }
        if (g != done) {
            working = true;
            renderView(g);
            if (gen.load() == g) {
                lastTry = nowMs();
                downloadMissing(g);
            }
            if (gen.load() == g)
                revalidate(g);
            publishStatus();
            if (gen.load() == g) {
                done = g;
                idleGen = g;
            }
            working = false;
            idleSince = nowMs();
            continue;
        }
        // same view: fetch what is still missing once Wi-Fi is back or a back-off has expired
        bool missing = std::any_of(tiles.begin(), tiles.end(), [](const Tile &t) { return t.inWorld && !t.shown && !t.gone; });
        bool stale = std::any_of(tiles.begin(), tiles.end(), [](const Tile &t) { return t.stale; });
        if ((missing || stale) && online() && (int32_t)(nowMs() - backoffUntil) >= 0 && nowMs() - lastTry >= 2000) {
            working = true;
            lastTry = nowMs();
            downloadMissing(g);
            if (gen.load() == g)
                revalidate(g);
            publishStatus();
            working = false;
            idleSince = nowMs();
            continue;
        }
        incomplete = missing;
        if (missing && online())
            idleSince = nowMs(); // still has tiles to fetch: stays
        else if (nowMs() - idleSince > 15000 && retire(g))
            return; // the next view starts a new one
        sleepMs(50);
    }
}

// a tile from the web page (see importTile): written here, the one task that touches the saved tiles
void TileMap::takeImport(void)
{
    if (!impWaiting.load())
        return;
    std::lock_guard<std::mutex> lk(impLock);
    if (!imp)
        return;
    imp->result = save(imp->z, imp->x, imp->y, imp->png, imp->len, 365u * 24 * 3600, "") ? IMPORTED : FULL;
    imp = nullptr;
    impWaiting = false;
    publishStatus();
}

TileMap::ImportResult TileMap::importTile(uint8_t z, uint32_t x, uint32_t y, const uint8_t *png, size_t len, uint32_t waitMs)
{
    static const uint8_t SIG[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (z > 19 || x >= (1u << z) || y >= (1u << z) || len < 64 || len > kMaxTileBytes || memcmp(png, SIG, 8))
        return BAD;
    Import job{z, x, y, png, len, BUSY};
    {
        std::lock_guard<std::mutex> lk(impLock);
        if (imp)
            return BUSY;
        imp = &job;
        impWaiting = true;
    }
    startWorker();
    for (uint32_t waited = 0;; waited += 5) {
        {
            std::lock_guard<std::mutex> lk(impLock);
            if (imp != &job)
                return job.result; // written (the worker holds the lock while it writes)
            if (waited >= waitMs) { // not started: withdrawn
                imp = nullptr;
                impWaiting = false;
                return BUSY;
            }
        }
        sleepMs(5);
    }
}

// End the worker after a quiet spell, giving back its stack and the tile server connection (internal RAM is
// scarce once Wi-Fi is on). False when a new view came in meanwhile: it carries on.
bool TileMap::retire(uint32_t g)
{
    flushIndex(true);
#if defined(ARDUINO_ARCH_ESP32)
    if (tls)
        tls->stop();
    ILOG_INFO("Hoptics map: worker resting, stack left %u", (unsigned)uxTaskGetStackHighWaterMark(nullptr));
#else
    ILOG_INFO("Hoptics map: worker resting");
#endif
    started = false;
    if (gen.load() == g && !wipeRequested.load() && !impWaiting.load())
        return true;
    bool was = false; // something arrived: carry on, unless a new worker has already started for it
    return !started.compare_exchange_strong(was, true);
}

void TileMap::renderView(uint32_t g)
{
    {
        std::lock_guard<std::mutex> lk(reqLock);
        cur = req;
    }
    tiles.clear();
    {
        std::lock_guard<std::mutex> lk(bufLock);
        if (!buf || bufW != cur.w || bufH != cur.h)
            return;
    }
    const int32_t n = 1 << cur.z;
    const int32_t tx0 = floorDiv(cur.ox, 256), tx1 = floorDiv(cur.ox + cur.w - 1, 256);
    const int32_t ty0 = floorDiv(cur.oy, 256), ty1 = floorDiv(cur.oy + cur.h - 1, 256);
    for (int32_t ty = ty0; ty <= ty1; ty++)
        for (int32_t tx = tx0; tx <= tx1; tx++) {
            Tile t{};
            t.tx = tx;
            t.ty = ty;
            t.x = (uint32_t)(((tx % n) + n) % n);
            t.y = (uint32_t)ty;
            t.inWorld = ty >= 0 && ty < n;
            tiles.push_back(t);
        }
    // middle of the screen first
    const int32_t cx = cur.ox + cur.w / 2, cy = cur.oy + cur.h / 2;
    std::sort(tiles.begin(), tiles.end(), [cx, cy](const Tile &a, const Tile &b) {
        int64_t ax = a.tx * 256 + 128 - cx, ay = a.ty * 256 + 128 - cy, bx = b.tx * 256 + 128 - cx, by = b.ty * 256 + 128 - cy;
        return ax * ax + ay * ay < bx * bx + by * by;
    });

    Blob png;
    for (Tile &t : tiles) {
        if (gen.load() != g)
            return;
        if (t.inWorld) {
            if (Decoded *d = findDecoded(decodedKey(cur.z, t.x, t.y, cur.style))) { // drawn before: just copy it
                if (blitDecoded(*d, t, cur, g)) {
                    t.shown = true;
                    dirty = true;
                    continue;
                }
                return; // a newer view
            }
            png.reset();
            if (packTile(cur.z, t.x, t.y, png)) {
                if (drawPng(png.data, png.len, t, cur, g)) {
                    t.shown = true;
                    dirty = true;
                    continue;
                }
                if (gen.load() != g)
                    return;
                png.reset(); // not a usable PNG: a saved or downloaded tile instead
            }
            uint32_t fetched = 0, maxAge = 0;
            if (readSaved(cur.z, t.x, t.y, png, fetched, maxAge, t.etag)) {
                if (drawPng(png.data, png.len, t, cur, g)) {
                    t.shown = true;
                    dirty = true;
                    uint32_t now = wallClock();
                    t.stale = now && (fetched == 0 || now > fetched + std::max(maxAge, kMinKeepSecs));
                    continue;
                }
                if (gen.load() != g)
                    return;
                ILOG_WARN("Hoptics map: a saved zoom %u tile was unreadable, dropped", cur.z); // no x/y: they say where you are
                forget(cur.z, t.x, t.y);
            }
            t.gone = std::find(notFound.begin(), notFound.end(), tileKey(cur.z, t.x, t.y)) != notFound.end();
        }
        fillTile(t, cur, g);
        dirty = true;
    }
    publishStatus();
}

void TileMap::downloadMissing(uint32_t g)
{
    Blob png;
    for (Tile &t : tiles) {
        if (!t.inWorld || t.shown || t.gone)
            continue;
        if (gen.load() != g)
            return;
        if (!online()) {
            setProblem(MapStatus::OFFLINE);
            return;
        }
        if ((int32_t)(nowMs() - backoffUntil) < 0)
            return;
        char etag[48];
        uint32_t maxAge = 0;
        png.reset();
        uint32_t t0 = nowMs();
        int code = fetch(cur.z, t.x, t.y, nullptr, png, etag, maxAge);
        if (code == 200) {
            ILOG_INFO("Hoptics map: zoom %u tile downloaded (%u B, %u ms)", cur.z, (unsigned)png.len, (unsigned)(nowMs() - t0));
            backoffMs = 0;
            setProblem(MapStatus::NONE);
            bool ok = drawPng(png.data, png.len, t, cur, g);
            if (ok || gen.load() != g)
                save(cur.z, t.x, t.y, png.data, png.len, maxAge, etag); // a newer view interrupted the drawing, keep it anyway
            if (ok) {
                t.shown = true;
                dirty = true;
            } else if (gen.load() == g) {
                ILOG_WARN("Hoptics map: a zoom %u tile is not a 256 px PNG", cur.z);
                t.gone = true;
            }
            publishStatus();
        } else if (code == 404 || (code >= 400 && code < 500 && code != 403 && code != 429)) {
            ILOG_WARN("Hoptics map: a zoom %u tile answered %d", cur.z, code);
            if (notFound.size() >= 64)
                notFound.erase(notFound.begin());
            notFound.push_back(tileKey(cur.z, t.x, t.y));
            t.gone = true;
        } else {
            // 403/429/5xx: the server wants us to slow down; < 0: no connection or TLS failure
            backoffMs = backoffMs ? std::min<uint32_t>(backoffMs * 2, 30 * 60 * 1000) : (code > 0 ? 60000 : 20000);
            backoffUntil = nowMs() + backoffMs;
            setProblem(code > 0 ? MapStatus::BUSY : MapStatus::NO_LINK);
            ILOG_WARN("Hoptics map: tile server %d, waiting %u s", code, (unsigned)(backoffMs / 1000));
            return;
        }
    }
}

void TileMap::revalidate(uint32_t g)
{
    Blob png;
    for (Tile &t : tiles) {
        if (!t.stale)
            continue;
        if (gen.load() != g || !online() || (int32_t)(nowMs() - backoffUntil) < 0)
            return;
        char etag[48];
        uint32_t maxAge = 0;
        png.reset();
        int code = fetch(cur.z, t.x, t.y, t.etag[0] ? t.etag : nullptr, png, etag, maxAge);
        if (code == 304) {
            touchSaved(cur.z, t.x, t.y, maxAge, etag[0] ? etag : t.etag);
            t.stale = false;
        } else if (code == 200) {
            ILOG_INFO("Hoptics map: a zoom %u tile changed, updated", cur.z);
            const bool ok = drawPng(png.data, png.len, t, cur, g);
            if (ok || gen.load() != g)
                save(cur.z, t.x, t.y, png.data, png.len, maxAge, etag); // a newer view interrupted the drawing, keep the update anyway
            if (ok)
                dirty = true;
            t.stale = false;
        } else if (code >= 400 && code < 500 && code != 403 && code != 429) {
            t.stale = false; // keep showing the saved one
        } else {
            backoffMs = backoffMs ? std::min<uint32_t>(backoffMs * 2, 30 * 60 * 1000) : (code > 0 ? 60000 : 20000);
            backoffUntil = nowMs() + backoffMs;
            return;
        }
    }
}

// ------------------------------------------------------------------ drawing
bool TileMap::drawPng(const uint8_t *data, size_t len, const Tile &t, const MapView &v, uint32_t g)
{
    if (!data || len < 64)
        return false;
    if (!png) {
        void *m = longAlloc ? longAlloc(sizeof(PNG)) : malloc(sizeof(PNG));
        if (!m) {
            ILOG_ERROR("Hoptics map: no memory for the PNG decoder");
            return false;
        }
        png = new (m) PNG();
    }
    // decode the whole tile into a kept slot when there is one, then copy it into the view
    const uint64_t key = decodedKey(v.z, t.x, t.y, v.style);
    Decoded *keep = slotFor(key);
    if (keep)
        keep->key = 0; // not valid until fully decoded
    if (png->openRAM((uint8_t *)data, (int)len, (PNG_DRAW_CALLBACK *)(keep ? decodeRow : drawRow)) != PNG_SUCCESS)
        return false;
    if (png->getWidth() != 256 || png->getHeight() != 256) {
        png->close();
        return false;
    }
    decodeCount++;
    DrawCtx ctx{this, &v, t.tx * 256 - v.ox, t.ty * 256 - v.oy, g, false, false, keep ? keep->px : nullptr};
    int rc = png->decode(&ctx, 0);
    png->close();
    if (keep) {
        if (rc != PNG_SUCCESS || !ctx.complete)
            return false;
        keep->key = key;
        keep->used = ++decodedTick;
        return blitDecoded(*keep, t, v, g);
    }
    if (ctx.aborted)
        return false;
    return rc == PNG_SUCCESS || (rc == PNG_QUIT_EARLY && ctx.complete);
}

int TileMap::decodeRow(png_draw_tag *d)
{
    DrawCtx *c = (DrawCtx *)d->pUser;
    if (d->y < 0 || d->y > 255 || d->iWidth != 256)
        return 0; // can't happen for a checked 256 px tile; never write outside the slot
    if (c->self->gen.load() != c->gen) { // the view moved on: stop now; the slot stays unused (key 0)
        c->aborted = true;
        return 0;
    }
    uint16_t *row = c->slot + (size_t)d->y * 256;
    c->self->png->getLineAsRGB565(d, row, PNG_RGB565_LITTLE_ENDIAN, 0xffffffff);
    recolor(row, 256, c->v->style);
    if (d->y == 255)
        c->complete = true;
    return 1;
}

TileMap::Decoded *TileMap::findDecoded(uint64_t key)
{
    for (Decoded &d : decoded)
        if (d.key == key) {
            d.used = ++decodedTick;
            return &d;
        }
    return nullptr;
}

TileMap::Decoded *TileMap::slotFor(uint64_t key)
{
    Decoded *old = nullptr;
    for (Decoded &d : decoded) {
        if (d.key == key || d.key == 0)
            return &d; // a newer copy of the same tile, or a free slot
        if (!old || d.used < old->used)
            old = &d;
    }
    if (decoded.size() < kKeepTiles) {
        if (uint16_t *px = allocDecoded()) {
            decoded.push_back(Decoded{0, 0, px});
            return &decoded.back();
        }
    }
    return old; // the least recently used one (nullptr when none could be had: decode straight into the view)
}

bool TileMap::blitDecoded(const Decoded &d, const Tile &t, const MapView &v, uint32_t g)
{
    const int32_t ox = t.tx * 256 - v.ox, oy = t.ty * 256 - v.oy;
    const int32_t x0 = std::max<int32_t>(0, ox), x1 = std::min<int32_t>(v.w, ox + 256);
    const int32_t y0 = std::max<int32_t>(0, oy), y1 = std::min<int32_t>(v.h, oy + 256);
    std::lock_guard<std::mutex> lk(bufLock);
    if (gen.load() != g || !buf || bufW != v.w || bufH != v.h)
        return false;
    if (x0 >= x1 || y0 >= y1)
        return true; // not on screen at all
    for (int32_t y = y0; y < y1; y++)
        memcpy(buf + (size_t)y * v.w + x0, d.px + (size_t)(y - oy) * 256 + (x0 - ox), (size_t)(x1 - x0) * 2);
    return true;
}

void TileMap::dropDecoded(void)
{
    for (Decoded &d : decoded)
        freeDecoded(d.px);
    decoded.clear();
}

int TileMap::drawRow(png_draw_tag *d)
{
    DrawCtx *c = (DrawCtx *)d->pUser;
    TileMap *self = c->self;
    const MapView &v = *c->v;
    const int32_t vy = c->dy + d->y;
    if (d->y == 255)
        c->complete = true;
    if (vy < 0)
        return 1; // still above the view
    if (vy >= v.h) {
        c->complete = true; // rest of the tile is below the view
        return 0;
    }
    const int32_t x0 = std::max<int32_t>(0, -c->dx), x1 = std::min<int32_t>(d->iWidth, v.w - c->dx);
    if (x0 >= x1)
        return 1;
    self->png->getLineAsRGB565(d, self->row, PNG_RGB565_LITTLE_ENDIAN, 0xffffffff);
    recolor(self->row + x0, x1 - x0, v.style);
    std::lock_guard<std::mutex> lk(self->bufLock);
    if (self->gen.load() != c->gen || !self->buf || self->bufW != v.w || self->bufH != v.h) {
        c->aborted = true;
        return 0;
    }
    memcpy(self->buf + vy * v.w + c->dx + x0, self->row + x0, (x1 - x0) * 2);
    return 1;
}

void TileMap::fillTile(const Tile &t, const MapView &v, uint32_t g)
{
    const int32_t x0 = std::max<int32_t>(0, t.tx * 256 - v.ox), x1 = std::min<int32_t>(v.w, t.tx * 256 + 256 - v.ox);
    const int32_t y0 = std::max<int32_t>(0, t.ty * 256 - v.oy), y1 = std::min<int32_t>(v.h, t.ty * 256 + 256 - v.oy);
    if (x0 >= x1 || y0 >= y1)
        return;
    std::lock_guard<std::mutex> lk(bufLock);
    if (gen.load() != g || !buf || bufW != v.w || bufH != v.h)
        return;
    for (int32_t y = y0; y < y1; y++)
        std::fill_n(buf + y * v.w + x0, x1 - x0, v.bg);
}

void TileMap::setProblem(MapStatus::Problem p)
{
    std::lock_guard<std::mutex> lk(statLock);
    stat.problem = p;
}

void TileMap::publishStatus(void)
{
    uint8_t need = 0, shown = 0, pending = 0;
    for (const Tile &t : tiles) {
        if (!t.inWorld)
            continue;
        need++;
        if (t.shown)
            shown++;
        else if (!t.gone)
            pending++;
    }
    std::lock_guard<std::mutex> lk(statLock);
    stat.need = need;
    stat.shown = shown;
    stat.pending = pending;
    if (!pending && stat.problem == MapStatus::OFFLINE)
        stat.problem = MapStatus::NONE;
    stat.savedTiles = (uint32_t)saved.size();
    stat.savedKB = (uint32_t)std::min<uint64_t>(savedBytes / 1024, UINT32_MAX);
}

// ------------------------------------------------------------------ saved tiles: flash, or the card
#if defined(ARDUINO_ARCH_ESP32)
// With a card in, saved tiles live on the card (/hoptics/tiles/<z>/<x>/<y>.hmt) and the ones on flash wait there,
// unused, until the card is out again. The card is on the main loop's SPI bus (hx_sd.h): each piece of card work below
// is handed to the main loop with io(), one file operation at a time, and the worker waits for it. Flash work is done
// here, as before.
namespace
{
constexpr uint64_t kCardCap = 1024ull << 20, kCardReserve = 64ull << 20;
constexpr size_t kPiece = 256; // index records per card job (3 KB)
std::vector<std::string> packRoots; // the map packs found on the card, in the order they are tried

// A PMTiles map pack: one file holding a whole area's tiles with an index in front, instead of the millions of
// little files a z/x/y folder pack needs on a FAT card. Found by findPacks() and left open while the card is in.
// Every read runs inside a card job (hxsd::run), like the rest of the card work in this file.
struct PmPack {
    pmt::Archive ar;
    FIL *fil = nullptr;
    uint8_t *dir = nullptr; // index scratch: the root stays unpacked in it, the last leaf after it
    bool open = false;
    char name[48] = {};
    char problem[48] = {}; // why the pack on the card could not be used, for the map to show
};
PmPack pm;
constexpr size_t kPmDirBytes = 64 * 1024;

// the Source the reader uses; only ever called from inside a card job, where the bus is ours
bool pmRead(void *ctx, uint64_t off, uint8_t *dst, size_t n)
{
    FIL *f = (FIL *)ctx;
    if (!f || f_lseek(f, (FSIZE_t)off) != FR_OK)
        return false;
    UINT got = 0;
    return f_read(f, dst, (UINT)n, &got) == FR_OK && got == n;
}

bool pmGunzip(void *, const uint8_t *in, size_t inLen, uint8_t *out, size_t *outLen)
{
    return hoptics::gunzip(in, inLen, out, outLen);
}

void pmClose(void)
{
    if (pm.open && pm.fil)
        hxsd::run([&] { f_close(pm.fil); });
    pm.open = false;
    pm.name[0] = 0;
}

// Opens the pack at `path`, replacing any open one. The index buffer is kept for as long as the firmware runs:
// it is allocated once and reused, never sized from anything the file says.
bool pmOpen(const char *path)
{
    pmClose();
    if (!pm.fil)
        pm.fil = (FIL *)bigAlloc(sizeof(FIL));
    if (!pm.dir)
        pm.dir = (uint8_t *)bigAlloc(kPmDirBytes);
    if (!pm.fil || !pm.dir) {
        ILOG_WARN("Hoptics map: not enough memory for a PMTiles pack's index");
        snprintf(pm.problem, sizeof(pm.problem), "Map pack: not enough memory");
        return false;
    }
    pmt::Status st = pmt::Status::ReadFailed;
    hxsd::run([&] {
        char p[128];
        hxsd::fatPath(p, sizeof(p), path);
        if (f_open(pm.fil, p, FA_READ) != FR_OK)
            return;
        pmt::Source src{pmRead, pm.fil, (uint64_t)f_size(pm.fil)};
        pmt::Inflate inf{pmGunzip, nullptr};
        st = pm.ar.open(src, inf, pm.dir, kPmDirBytes);
        if (st != pmt::Status::Ok)
            f_close(pm.fil);
    });
    if (st != pmt::Status::Ok) {
        // the name, not the path: a path can say where the user is
        const char *base = strrchr(path, '/');
        ILOG_WARN("Hoptics map: %s can't be used - %s", base ? base + 1 : path, pmt::statusText(st));
        snprintf(pm.problem, sizeof(pm.problem), "Map pack: %s", pmt::statusShort(st));
        return false;
    }
    packDisplayName(pm.name, sizeof(pm.name), path);
    pm.problem[0] = 0;
    pm.open = true;
    ILOG_INFO("Hoptics map: pack %s, zoom %u-%u, %lu tiles", pm.name, pm.ar.minZoom(), pm.ar.maxZoom(),
              (unsigned long)pm.ar.tileCount());
    return true;
}

const char *packProblem(void) { return pm.problem; }
bool cardSlot(void) { return hxsd::hasSlot(); }

bool packInfo(uint8_t *minz, uint8_t *maxz, const char **name, float *w, float *so, float *e, float *n)
{
    if (!pm.open)
        return false;
    *minz = pm.ar.minZoom();
    *maxz = pm.ar.maxZoom();
    *name = pm.name;
    *w = (float)pm.ar.west();
    *so = (float)pm.ar.south();
    *e = (float)pm.ar.east();
    *n = (float)pm.ar.north();
    return true;
}

// a tile out of the open pack, read in one card job (the index lookup and the tile's bytes together)
bool pmTile(uint8_t z, uint32_t x, uint32_t y, Blob &out)
{
    if (!pm.open)
        return false;
    bool got = false;
    hxsd::run([&] {
        uint64_t off = 0;
        uint32_t len = 0;
        if (pm.ar.find(z, x, y, &off, &len) != pmt::Status::Ok)
            return;
        if (len < 64 || len > kMaxTileBytes || !out.reserve(len))
            return;
        if (!pmRead(pm.fil, off, out.data, len))
            return;
        out.len = len;
        got = true;
    });
    return got;
}

bool onCard(void) { return hxsd::mounted(); }
fs::FS &store(void) { return onCard() ? (fs::FS &)SD : (fs::FS &)SPIFFS; }
template <class F> bool io(F &&f)
{
    if (!onCard()) {
        f();
        return true;
    }
    return hxsd::run(f);
}
uint32_t block(void) { return onCard() ? std::max<uint32_t>(hxsd::clusterBytes(), 512) : kBlock; }
uint64_t capBytes(void) { return onCard() ? kCardCap : HOPTICS_MAP_CACHE_KB * 1024ull; }
uint64_t reserveBytes(void) { return onCard() ? kCardReserve : HOPTICS_MAP_FS_RESERVE_KB * 1024ull; }
// free space, given `freed` bytes deleted during this call (the card's count is refreshed by the main loop later)
uint64_t storeFree(uint64_t freed)
{
    if (onCard())
        return hxsd::freeBytes() + freed;
    size_t total = SPIFFS.totalBytes(), used = SPIFFS.usedBytes();
    return total > used ? total - used : 0;
}
const char *indexPath(void) { return onCard() ? "/hoptics/tiles/index.bin" : "/hmap.idx"; }

// one folder on the card through FatFS: each entry's name, whether it is a folder, and its size, in one job
template <class F> bool listCard(const char *path, F &&each)
{
    return hxsd::run([&] {
        char p[64];
        hxsd::fatPath(p, sizeof(p), path);
        FF_DIR d;
        FILINFO fi;
        if (f_opendir(&d, p) != FR_OK)
            return;
        while (f_readdir(&d, &fi) == FR_OK && fi.fname[0])
            each((const char *)fi.fname, (fi.fattrib & AM_DIR) != 0, (uint32_t)fi.fsize);
        f_closedir(&d);
    });
}

// the map packs on the card: looked for each time the worker starts, so a pack copied in from the web page shows
void findPacks(void)
{
    packRoots.clear();
    if (!onCard()) {
        pmClose();
        return;
    }

    // A single-file PMTiles pack first: /<name>.pmtiles at the card's root, or the layout the Meshtastic and
    // MeshCore tile bundles use, /maps/<folder>/<name>.pmtiles. The first one found is the one used.
    if (!pm.open) {
        std::string found;
        auto takePmtiles = [&](const char *dir) {
            if (!found.empty())
                return;
            listCard(dir, [&](const char *name, bool isDir, uint32_t) {
                if (isDir || !found.empty() || name[0] == '.')
                    return;
                if (isPmtilesName(name))
                    found = std::string(dir) + (dir[1] == 0 ? "" : "/") + name;
            });
        };
        takePmtiles("/");
        if (found.empty()) {
            std::vector<std::string> dirs;
            listCard("/maps", [&](const char *name, bool isDir, uint32_t) {
                if (isDir && name[0] != '.' && dirs.size() < 8)
                    dirs.push_back(std::string("/maps/") + name);
            });
            takePmtiles("/maps");
            for (const std::string &d : dirs)
                takePmtiles(d.c_str());
        }
        if (!found.empty())
            pmOpen(found.c_str());
    }

    std::string style;
    listCard("/maps", [&](const char *name, bool dir, uint32_t) {
        if (dir && style.empty() && name[0] != '.')
            style = std::string("/maps/") + name;
    });
    if (!style.empty())
        packRoots.push_back(style);
    hxsd::run([&] {
        FILINFO fi;
        for (const char *r : {"/map", "/tiles"}) {
            char p[16];
            hxsd::fatPath(p, sizeof(p), r);
            if (f_stat(p, &fi) == FR_OK && (fi.fattrib & AM_DIR))
                packRoots.push_back(r);
        }
    });
}

// a tile from a map pack, as it is on the card (any size the engine takes)
bool packTile(uint8_t z, uint32_t x, uint32_t y, Blob &out)
{
    if (pmTile(z, x, y, out)) // a single-file pack, when there is one
        return true;
    if (packRoots.empty())
        return false;
    bool found = false;
    hxsd::run([&] {
        static FIL *f = (FIL *)bigAlloc(sizeof(FIL)); // ~4 KB (PSRAM); the main loop's, one job at a time
        if (!f)
            return;
        for (const std::string &r : packRoots) {
            char path[96];
            snprintf(path, sizeof(path), "%s/%u/%u/%u.png", r.c_str(), (unsigned)z, (unsigned)x, (unsigned)y);
            char p[100];
            hxsd::fatPath(p, sizeof(p), path);
            if (f_open(f, p, FA_READ) != FR_OK)
                continue;
            const FSIZE_t size = f_size(f);
            UINT got = 0;
            found = size >= 64 && size <= kMaxTileBytes && out.reserve(size) && f_read(f, out.data, (UINT)size, &got) == FR_OK &&
                    got == size;
            f_close(f);
            if (found) {
                out.len = size;
                return;
            }
        }
    });
    return found;
}

// the folders above a tile's file on the card
void makeTileDirs(const char *path)
{
    char p[48];
    snprintf(p, sizeof(p), "%s", path);
    for (char *s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) {
        *s = 0;
        SD.mkdir(p); // false when it is there already
        *s = '/';
    }
}
} // namespace

// The list of saved tiles is kept in one small file: listing SPIFFS's root walks the whole 3.4 MB partition, and while
// flash is read nothing else runs from it, so the screen froze for 6 s the first time the map opened. It is read and
// written in pieces, so the card's main loop is never held for long
struct IndexRec {
    uint8_t z;
    uint32_t x, y, bytes;
} __attribute__((packed));

void TileMap::loadIndex(void)
{
    if (indexLoaded)
        return;
    indexLoaded = true;
    std::vector<IndexRec> recs(kPiece);
    const char *ix = indexPath();
    // the list is read from flash or a card someone else may have written: every record is checked, and one bad
    // record means the whole list is rebuilt from the files themselves
    const uint32_t blk = block(), maxRec = ((uint32_t)(kMaxTileBytes + sizeof(SavedHeader)) + blk - 1) / blk * blk;
    bool have = false, bad = false;
    for (size_t at = 0;; at += kPiece) {
        size_t got = 0;
        if (!io([&] {
                File f = store().open(ix, "r");
                if (!f)
                    return;
                have = true;
                bad = f.size() % sizeof(IndexRec) != 0 || f.size() / sizeof(IndexRec) > kMaxSaved;
                if (!bad && f.seek(at * sizeof(IndexRec)))
                    got = f.read(reinterpret_cast<uint8_t *>(recs.data()), kPiece * sizeof(IndexRec)) / sizeof(IndexRec);
                f.close();
            }))
            bad = true;
        for (size_t i = 0; i < got && !bad; i++) {
            const IndexRec r = recs[i]; // packed: copied out before use
            if (r.z > 31 || r.x >= (1ull << r.z) || r.y >= (1ull << r.z) || r.bytes > maxRec || saved.size() >= kMaxSaved) {
                bad = true;
                break;
            }
            saved.push_back({r.z, r.x, r.y, r.bytes});
            savedBytes += r.bytes;
        }
        if (bad || got < kPiece)
            break;
    }
    if (have && !bad) {
        ILOG_INFO("Hoptics map: %u saved tiles, %u KB%s", (unsigned)saved.size(), (unsigned)(savedBytes / 1024), onCard() ? " on the card" : "");
        return;
    }
    saved.clear();
    savedBytes = 0;
    // no list yet (the first start of this version, or a new card): the slow walk, once, then the list is written
    if (onCard()) { // /hoptics/tiles/<z>/<x>/<y>.hmt: one job per folder
        std::vector<unsigned> zs, xs;
        listCard("/hoptics/tiles", [&](const char *n, bool dir, uint32_t) {
            if (dir && strtoul(n, nullptr, 10) <= 31)
                zs.push_back((unsigned)strtoul(n, nullptr, 10));
        });
        for (unsigned z : zs) {
            char zp[32];
            snprintf(zp, sizeof(zp), "/hoptics/tiles/%u", z);
            xs.clear();
            listCard(zp, [&](const char *n, bool dir, uint32_t) {
                if (dir)
                    xs.push_back((unsigned)strtoul(n, nullptr, 10));
            });
            for (unsigned x : xs) {
                char xp[48];
                snprintf(xp, sizeof(xp), "%s/%u", zp, x);
                listCard(xp, [&](const char *n, bool dir, uint32_t size) {
                    unsigned y;
                    char ext[8];
                    if (!dir && sscanf(n, "%u.%7s", &y, ext) == 2 && !strcmp(ext, "hmt") && saved.size() < kMaxSaved &&
                        x < (1ull << z) && y < (1ull << z) && size <= maxRec) { // the same checks as the list's
                        const uint32_t bytes = (size + blk - 1) / blk * blk;
                        saved.push_back({(uint8_t)z, x, y, bytes});
                        savedBytes += bytes;
                    }
                });
            }
        }
    } else { // SPIFFS has no folders: every file is listed from the root by its whole path, "/hmap/<z>/<x>_<y>.hmt"
        File root = SPIFFS.open("/");
        if (!root)
            return;
        for (File f = root.openNextFile(); f; f = root.openNextFile()) {
            const char *p = strstr(f.path(), "hmap/");
            unsigned z, x, y;
            if (!p || sscanf(p, "hmap/%u/%u_%u.hmt", &z, &x, &y) != 3 || z > 31 || x >= (1ull << z) || y >= (1ull << z) ||
                f.size() > maxRec || saved.size() >= kMaxSaved)
                continue;
            uint32_t bytes = ((uint32_t)f.size() + blk - 1) / blk * blk;
            saved.push_back({(uint8_t)z, x, y, bytes});
            savedBytes += bytes;
        }
    }
    indexDirty = true;
    flushIndex(true);
    ILOG_INFO("Hoptics map: %u saved tiles, %u KB%s (listed once)", (unsigned)saved.size(), (unsigned)(savedBytes / 1024),
              onCard() ? " on the card" : "");
}

void TileMap::flushIndex(bool now)
{
    if (!indexDirty || (onCard() && !now && nowMs() - indexAt < 60000)) // the card's: at most once a minute, and at rest
        return;
    indexDirty = false;
    indexAt = nowMs();
    const char *ix = indexPath();
    char tmp[40];
    snprintf(tmp, sizeof(tmp), "%s.new", ix);
    std::vector<IndexRec> recs(kPiece);
    bool ok = true;
    for (size_t at = 0; ok && (at == 0 || at < saved.size()); at += kPiece) { // a new file, swapped in at the end
        const size_t n = std::min(kPiece, saved.size() - at);
        for (size_t i = 0; i < n; i++)
            recs[i] = {saved[at + i].z, saved[at + i].x, saved[at + i].y, saved[at + i].bytes};
        ok = io([&] {
                 if (at == 0 && onCard())
                     makeTileDirs("/hoptics/tiles/x");
                 File f = store().open(tmp, at ? FILE_APPEND : FILE_WRITE);
                 ok = f && f.write(reinterpret_cast<const uint8_t *>(recs.data()), n * sizeof(IndexRec)) == n * sizeof(IndexRec);
                 if (f)
                     f.close();
             }) && ok;
    }
    io([&] {
        if (ok) {
            store().remove(ix);
            ok = store().rename(tmp, ix);
        }
        if (!ok)
            store().remove(tmp);
    });
    if (!ok)
        indexDirty = true; // again next time
}

bool TileMap::readSaved(uint8_t z, uint32_t x, uint32_t y, Blob &out, uint32_t &fetched, uint32_t &maxAge, char *etag)
{
    auto it = std::find_if(saved.begin(), saved.end(), [&](const Saved &s) { return s.z == z && s.x == x && s.y == y; });
    if (it == saved.end())
        return false;
    char path[48];
    tilePath(path, sizeof(path), z, x, y);
    bool found = false, ok = false;
    SavedHeader h;
    if (!io([&] {
            File f = store().open(path, "r");
            if (!f)
                return;
            found = true;
            ok = f.read(reinterpret_cast<uint8_t *>(&h), sizeof(h)) == sizeof(h) && memcmp(h.magic, kMagic, 4) == 0 &&
                 h.pngLen + sizeof(h) == f.size() && h.pngLen <= kMaxTileBytes && out.reserve(h.pngLen) &&
                 f.read(out.data, h.pngLen) == h.pngLen;
            f.close();
        }))
        return false; // the card was busy: still listed
    if (!found) {
        savedBytes -= it->bytes; // listed, but its file is gone
        saved.erase(it);
        indexDirty = true;
        return false;
    }
    if (!ok)
        return false;
    out.len = h.pngLen;
    fetched = h.fetched;
    maxAge = h.maxAge;
    h.etag[sizeof(h.etag) - 1] = 0;
    strcpy(etag, h.etag);
    return true;
}

bool TileMap::save(uint8_t z, uint32_t x, uint32_t y, const uint8_t *pngData, size_t pngLen, uint32_t maxAge, const char *etag)
{
    const uint32_t blk = block(), bytes = ((uint32_t)(pngLen + sizeof(SavedHeader)) + blk - 1) / blk * blk;
    forget(z, x, y); // replacing an old copy
    if (!makeRoom(bytes)) {
        std::lock_guard<std::mutex> lk(statLock);
        stat.storageFull = true;
        return false;
    }
    SavedHeader h{};
    memcpy(h.magic, kMagic, 4);
    h.fetched = wallClock();
    h.maxAge = maxAge;
    h.pngLen = (uint32_t)pngLen;
    if (etag && strlen(etag) < sizeof(h.etag))
        strcpy(h.etag, etag);
    char path[48];
    tilePath(path, sizeof(path), z, x, y);
    bool ok = false;
    io([&] {
        File f = store().open(path, "w");
        if (!f && onCard()) { // its folders, the first time
            makeTileDirs(path);
            f = store().open(path, "w");
        }
        ok = f && f.write(reinterpret_cast<const uint8_t *>(&h), sizeof(h)) == sizeof(h) && f.write(pngData, pngLen) == pngLen;
        if (f)
            f.close();
        if (!ok)
            store().remove(path);
    });
    if (!ok) {
        std::lock_guard<std::mutex> lk(statLock);
        stat.storageFull = true;
        return false;
    }
    saved.push_back({z, x, y, bytes});
    savedBytes += bytes;
    indexDirty = true;
    std::lock_guard<std::mutex> lk(statLock);
    stat.storageFull = false;
    return true;
}

void TileMap::touchSaved(uint8_t z, uint32_t x, uint32_t y, uint32_t maxAge, const char *etag)
{
    char path[48];
    tilePath(path, sizeof(path), z, x, y);
    io([&] {
        File f = store().open(path, "r+");
        if (!f)
            return;
        SavedHeader h;
        if (f.read(reinterpret_cast<uint8_t *>(&h), sizeof(h)) == sizeof(h) && memcmp(h.magic, kMagic, 4) == 0) {
            h.fetched = wallClock();
            if (maxAge)
                h.maxAge = maxAge;
            if (etag && strlen(etag) < sizeof(h.etag))
                strcpy(h.etag, etag);
            f.seek(0);
            f.write(reinterpret_cast<const uint8_t *>(&h), sizeof(h));
        }
        f.close();
    });
}

void TileMap::forget(uint8_t z, uint32_t x, uint32_t y)
{
    auto it = std::find_if(saved.begin(), saved.end(), [&](const Saved &s) { return s.z == z && s.x == x && s.y == y; });
    if (it == saved.end())
        return;
    char path[48];
    tilePath(path, sizeof(path), z, x, y);
    io([&] { store().remove(path); });
    savedBytes -= it->bytes;
    saved.erase(it);
    indexDirty = true;
}

void TileMap::wipeSaved(void)
{
    // sixteen files per card job; then the card's emptied folders, and the list
    std::vector<uint64_t> cols; // z/x of each folder on the card
    for (size_t at = 0; at < saved.size(); at += 16)
        io([&] {
            for (size_t i = at; i < std::min(at + 16, saved.size()); i++) {
                char path[48];
                tilePath(path, sizeof(path), saved[i].z, saved[i].x, saved[i].y);
                store().remove(path);
            }
        });
    if (onCard()) {
        for (const Saved &s : saved)
            cols.push_back(((uint64_t)s.z << 32) | s.x);
        std::sort(cols.begin(), cols.end());
        cols.erase(std::unique(cols.begin(), cols.end()), cols.end());
        for (size_t at = 0; at < cols.size(); at += 16)
            io([&] {
                for (size_t i = at; i < std::min(at + 16, cols.size()); i++) {
                    char p[40];
                    snprintf(p, sizeof(p), "/hoptics/tiles/%u/%u", (unsigned)(cols[i] >> 32), (unsigned)cols[i]);
                    SD.rmdir(p); // only when empty
                    if (i + 1 == cols.size() || (cols[i + 1] >> 32) != (cols[i] >> 32)) {
                        snprintf(p, sizeof(p), "/hoptics/tiles/%u", (unsigned)(cols[i] >> 32));
                        SD.rmdir(p);
                    }
                }
            });
    }
    ILOG_INFO("Hoptics map: cleared %u saved tiles", (unsigned)saved.size());
    saved.clear();
    savedBytes = 0;
    dirMade = 0;
    indexDirty = true;
    flushIndex(true);
}
#else
// ---- PC harness: plain files under hostRoot, a pretend 3.4 MB flash with 600 KB of node files on it
namespace
{
size_t fsFreeHost(uint64_t savedBytes)
{
    if (!hostAgent.empty()) { // a real disk (the Zero's SD card): its free space, less 256 MB kept for the system
        struct statvfs v;
        if (statvfs(hostRoot.c_str(), &v) == 0 || statvfs(".", &v) == 0) {
            const uint64_t freeB = (uint64_t)v.f_bavail * v.f_frsize, keep = 256ull << 20;
            return freeB > keep ? (size_t)std::min<uint64_t>(freeB - keep, SIZE_MAX / 2) : 0;
        }
        return 0;
    }
    const uint64_t total = 3456 * 1024, other = 600 * 1024;
    return total > other + savedBytes ? (size_t)(total - other - savedBytes) : 0;
}
bool onCard(void) { return false; }
uint64_t capBytes(void) { return HOPTICS_MAP_CACHE_KB * 1024ull; }
uint64_t reserveBytes(void) { return HOPTICS_MAP_FS_RESERVE_KB * 1024ull; }
// A PMTiles map pack where the host reads its tiles from (the Zero's card folder, or the harness's source
// folder): <source>/<name>.pmtiles, or <source>/maps/<folder>/<name>.pmtiles as the tile bundles ship it.
namespace
{
struct PmPackHost {
    pmt::Archive ar;
    FILE *f = nullptr;
    std::vector<uint8_t> dir;
    bool open = false;
    std::string name;
    std::string problem; // why a pack file here could not be used
};
PmPackHost pmh;
std::mutex pmhLock; // the two views share one open file

bool pmhRead(void *ctx, uint64_t off, uint8_t *dst, size_t n)
{
    FILE *f = (FILE *)ctx;
    return f && fseeko(f, (off_t)off, SEEK_SET) == 0 && fread(dst, 1, n, f) == n;
}

bool pmhGunzip(void *, const uint8_t *in, size_t inLen, uint8_t *out, size_t *outLen)
{
    return hoptics::gunzip(in, inLen, out, outLen);
}

// the first *.pmtiles in `dir` (not recursive), or an empty string
std::string pmtilesIn(const std::string &dir)
{
    DIR *d = opendir(dir.c_str());
    if (!d)
        return {};
    std::string hit;
    while (dirent *e = readdir(d)) {
        if (e->d_name[0] != '.' && isPmtilesName(e->d_name)) {
            hit = dir + "/" + e->d_name;
            break;
        }
    }
    closedir(d);
    return hit;
}
} // namespace

void findPacks(void)
{
    std::lock_guard<std::mutex> lk(pmhLock);
    if (pmh.open || hostSource.empty())
        return;
    std::string path = pmtilesIn(hostSource);
    if (path.empty())
        path = pmtilesIn(hostSource + "/maps");
    if (path.empty()) { // one level of /maps/<folder>
        DIR *d = opendir((hostSource + "/maps").c_str());
        if (d) {
            while (dirent *e = readdir(d)) {
                if (e->d_name[0] == '.')
                    continue;
                struct stat st;
                const std::string sub = hostSource + "/maps/" + e->d_name;
                if (::stat(sub.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
                    path = pmtilesIn(sub);
                    if (!path.empty())
                        break;
                }
            }
            closedir(d);
        }
    }
    if (path.empty())
        return;

    FILE *f = fopen(path.c_str(), "rb");
    if (!f)
        return;
    if (fseeko(f, 0, SEEK_END) != 0) {
        fclose(f);
        return;
    }
    const uint64_t size = (uint64_t)ftello(f);
    pmh.dir.assign(64 * 1024, 0);
    pmt::Source src{pmhRead, f, size};
    pmt::Inflate inf{pmhGunzip, nullptr};
    const pmt::Status st = pmh.ar.open(src, inf, pmh.dir.data(), pmh.dir.size());
    char shown[48];
    packDisplayName(shown, sizeof(shown), path.c_str());
    const std::string base(shown);
    if (st != pmt::Status::Ok) {
        ILOG_WARN("Hoptics map: %s can't be used - %s", base.c_str(), pmt::statusText(st));
        pmh.problem = std::string("Map pack: ") + pmt::statusShort(st);
        fclose(f);
        pmh.dir.clear();
        return;
    }
    pmh.f = f;
    pmh.name = base;
    pmh.problem.clear();
    pmh.open = true;
    ILOG_INFO("Hoptics map: pack %s, zoom %u-%u, %lu tiles", base.c_str(), pmh.ar.minZoom(), pmh.ar.maxZoom(),
              (unsigned long)pmh.ar.tileCount());
}

const char *packProblem(void)
{
    std::lock_guard<std::mutex> lk(pmhLock);
    return pmh.problem.c_str();
}
bool cardSlot(void) { return false; } // the Zero keeps its tiles in a folder, so there is no card to advise about

bool packInfo(uint8_t *minz, uint8_t *maxz, const char **name, float *w, float *so, float *e, float *n)
{
    std::lock_guard<std::mutex> lk(pmhLock);
    if (!pmh.open)
        return false;
    *minz = pmh.ar.minZoom();
    *maxz = pmh.ar.maxZoom();
    *name = pmh.name.c_str(); // owned by pmh, which stays open; status() copies it before anything can close it
    *w = (float)pmh.ar.west();
    *so = (float)pmh.ar.south();
    *e = (float)pmh.ar.east();
    *n = (float)pmh.ar.north();
    return true;
}

bool packTile(uint8_t z, uint32_t x, uint32_t y, Blob &out)
{
    std::lock_guard<std::mutex> lk(pmhLock);
    if (!pmh.open)
        return false;
    uint64_t off = 0;
    uint32_t len = 0;
    if (pmh.ar.find(z, x, y, &off, &len) != pmt::Status::Ok)
        return false;
    if (len < 64 || len > kMaxTileBytes || !out.reserve(len))
        return false;
    if (!pmhRead(pmh.f, off, out.data, len))
        return false;
    out.len = len;
    return true;
}
} // namespace

void TileMap::flushIndex(bool) { indexDirty = false; }

namespace
{
std::mutex hostFiles; // the saved tiles, shared by two views (TileMap::second()): one reads or writes at a time
std::mutex hostNet;   // and one download at a time, over both
} // namespace

void TileMap::loadIndex(void)
{
    if (indexLoaded)
        return;
    indexLoaded = true;
    DIR *root = opendir(hostRoot.c_str());
    if (!root)
        return;
    while (dirent *d = readdir(root)) {
        if (d->d_name[0] == '.')
            continue;
        char *end = nullptr;
        const unsigned long zl = strtoul(d->d_name, &end, 10);
        if (!end || *end || end == d->d_name || zl > 31) // a zoom folder is a number 0..31 (same checks as the card's)
            continue;
        const unsigned z = (unsigned)zl;
        std::string dir = hostRoot + "/" + d->d_name;
        DIR *zd = opendir(dir.c_str());
        if (!zd)
            continue;
        dirMade |= 1u << z;
        const uint64_t maxRec = ((uint64_t)kMaxTileBytes + sizeof(SavedHeader) + kBlock - 1) / kBlock * kBlock;
        while (dirent *f = readdir(zd)) {
            unsigned x, y;
            if (sscanf(f->d_name, "%u_%u.hmt", &x, &y) != 2 || x >= (1ull << z) || y >= (1ull << z) || saved.size() >= kMaxSaved)
                continue;
            struct stat st;
            if (::stat((dir + "/" + f->d_name).c_str(), &st) != 0 || st.st_size < 0 || (uint64_t)st.st_size > maxRec)
                continue;
            uint32_t bytes = ((uint32_t)st.st_size + kBlock - 1) / kBlock * kBlock;
            saved.push_back({(uint8_t)z, x, y, bytes});
            savedBytes += bytes;
        }
        closedir(zd);
    }
    closedir(root);
    ILOG_INFO("Hoptics map: %u saved tiles, %u KB", (unsigned)saved.size(), (unsigned)(savedBytes / 1024));
}

bool TileMap::readSaved(uint8_t z, uint32_t x, uint32_t y, Blob &out, uint32_t &fetched, uint32_t &maxAge, char *etag)
{
    std::lock_guard<std::mutex> lk(hostFiles);
    auto it = std::find_if(saved.begin(), saved.end(), [&](const Saved &s) { return s.z == z && s.x == x && s.y == y; });
    char path[256];
    tilePath(path, sizeof(path), z, x, y);
    FILE *f = fopen(path, "rb"); // not in this view's list: the other view may have saved it since
    if (!f)
        return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    SavedHeader h;
    bool ok = fread(&h, 1, sizeof(h), f) == sizeof(h) && memcmp(h.magic, kMagic, 4) == 0 &&
              (long)(h.pngLen + sizeof(h)) == size && h.pngLen <= kMaxTileBytes && out.reserve(h.pngLen) &&
              fread(out.data, 1, h.pngLen, f) == h.pngLen;
    fclose(f);
    if (!ok)
        return false;
    out.len = h.pngLen;
    fetched = h.fetched;
    maxAge = h.maxAge;
    h.etag[sizeof(h.etag) - 1] = 0;
    strcpy(etag, h.etag);
    if (it == saved.end() && saved.size() < kMaxSaved) {
        const uint32_t bytes = (h.pngLen + (uint32_t)sizeof(SavedHeader) + kBlock - 1) / kBlock * kBlock;
        saved.push_back({z, x, y, bytes});
        savedBytes += bytes;
    }
    return true;
}

bool TileMap::save(uint8_t z, uint32_t x, uint32_t y, const uint8_t *pngData, size_t pngLen, uint32_t maxAge, const char *etag)
{
    const uint32_t bytes = ((uint32_t)(pngLen + sizeof(SavedHeader)) + kBlock - 1) / kBlock * kBlock;
    forget(z, x, y);
    if (!makeRoom(bytes)) {
        std::lock_guard<std::mutex> lk(statLock);
        stat.storageFull = true;
        return false;
    }
    std::string dir = hostRoot + "/" + std::to_string(z);
    mkdir(hostRoot.c_str(), 0755);
    mkdir(dir.c_str(), 0755);
    dirMade |= 1u << z;
    SavedHeader h{};
    memcpy(h.magic, kMagic, 4);
    h.fetched = wallClock();
    h.maxAge = maxAge;
    h.pngLen = (uint32_t)pngLen;
    if (etag && strlen(etag) < sizeof(h.etag))
        strcpy(h.etag, etag);
    std::lock_guard<std::mutex> files(hostFiles);
    char path[256];
    tilePath(path, sizeof(path), z, x, y);
    FILE *f = fopen(path, "wb");
    bool ok = f && fwrite(&h, 1, sizeof(h), f) == sizeof(h) && fwrite(pngData, 1, pngLen, f) == pngLen;
    if (f)
        fclose(f);
    if (!ok) {
        remove(path);
        std::lock_guard<std::mutex> lk(statLock);
        stat.storageFull = true;
        return false;
    }
    saved.push_back({z, x, y, bytes});
    savedBytes += bytes;
    std::lock_guard<std::mutex> lk(statLock);
    stat.storageFull = false;
    return true;
}

void TileMap::touchSaved(uint8_t z, uint32_t x, uint32_t y, uint32_t maxAge, const char *etag)
{
    std::lock_guard<std::mutex> files(hostFiles);
    char path[256];
    tilePath(path, sizeof(path), z, x, y);
    FILE *f = fopen(path, "r+b");
    if (!f)
        return;
    SavedHeader h;
    if (fread(&h, 1, sizeof(h), f) == sizeof(h) && memcmp(h.magic, kMagic, 4) == 0) {
        h.fetched = wallClock();
        if (maxAge)
            h.maxAge = maxAge;
        if (etag && strlen(etag) < sizeof(h.etag))
            strcpy(h.etag, etag);
        fseek(f, 0, SEEK_SET);
        fwrite(&h, 1, sizeof(h), f);
    }
    fclose(f);
}

void TileMap::forget(uint8_t z, uint32_t x, uint32_t y)
{
    auto it = std::find_if(saved.begin(), saved.end(), [&](const Saved &s) { return s.z == z && s.x == x && s.y == y; });
    if (it == saved.end())
        return;
    char path[256];
    tilePath(path, sizeof(path), z, x, y);
    remove(path);
    savedBytes -= it->bytes;
    saved.erase(it);
}

void TileMap::wipeSaved(void)
{
    for (const Saved &s : saved) {
        char path[256];
        tilePath(path, sizeof(path), s.z, s.x, s.y);
        remove(path);
    }
    for (int z = 0; z < 32; z++)
        if (dirMade & (1u << z))
            rmdir((hostRoot + "/" + std::to_string(z)).c_str());
    rmdir(hostRoot.c_str());
    ILOG_INFO("Hoptics map: cleared %u saved tiles", (unsigned)saved.size());
    saved.clear();
    savedBytes = 0;
    dirMade = 0;
}
#endif

// keep the budget (flash or card): drop the saved tiles farthest from what is on screen until `bytes` fits
bool TileMap::makeRoom(uint32_t bytes)
{
    const uint64_t cap = capBytes(), reserve = reserveBytes();
    if (bytes > cap)
        return false;
    uint64_t freed = 0; // deleted during this call
    // centre of the current view as a fraction of the world
    const double wz = (double)(256u << cur.z);
    const double cx = (cur.ox + cur.w / 2) / wz, cy = (cur.oy + cur.h / 2) / wz;
    for (;;) {
#if defined(ARDUINO_ARCH_ESP32)
        const uint64_t free = storeFree(freed);
#else
        const uint64_t free = fsFreeHost(savedBytes);
#endif
        if (savedBytes + bytes <= cap && free >= bytes + reserve && saved.size() < kMaxSaved)
            return true;
        if (saved.empty())
            return false;
        size_t worst = 0;
        double worstD = -1;
        for (size_t i = 0; i < saved.size(); i++) {
            const Saved &s = saved[i];
            const double n = (double)(1u << s.z);
            const double dx = (s.x + 0.5) / n - cx, dy = (s.y + 0.5) / n - cy;
            // far away first; at the same spot, the most zoomed-in tiles go first (they cover least)
            const double d = dx * dx + dy * dy + s.z * 1e-12;
            if (d > worstD) {
                worstD = d;
                worst = i;
            }
        }
        const Saved s = saved[worst];
        forget(s.z, s.x, s.y);
        freed += s.bytes;
    }
}

// ------------------------------------------------------------------ network
bool TileMap::online(void) const
{
#if defined(ARDUINO_ARCH_ESP32)
    return WiFi.status() == WL_CONNECTED;
#else
    return hostOnline.load();
#endif
}

#if !defined(ARDUINO_ARCH_ESP32)
namespace
{
// One tile over HTTPS with the system's curl: no shell (argv only, the URL is built from numbers), TLS checked by
// curl against the system's certificates, a size cap and a time limit. The server's ETag and Cache-Control are read
// back from the saved headers; anything odd in them is ignored. Returns the HTTP code, or < 0 on failure.
int curlFetch(uint8_t z, uint32_t x, uint32_t y, const char *etag, Blob &out, char *newEtag, uint32_t &maxAge)
{
    static int seq = 0;
    char url[128], ifNone[80] = "", maxSize[16];
    snprintf(url, sizeof(url), HOPTICS_MAP_URL, (unsigned)z, (unsigned)x, (unsigned)y);
    // scratch files in the map's own folder (the service's private data), never a shared /tmp
    const std::string dir = hostRoot.substr(0, hostRoot.rfind('/'));
    if (dir.size() > 200)
        return -100;
    char body[256], hdr[256];
    snprintf(body, sizeof(body), "%s/.dl-%d.png", dir.c_str(), seq & 7);
    snprintf(hdr, sizeof(hdr), "%s/.dl-%d.hdr", dir.c_str(), seq++ & 7);
    unlink(body);
    unlink(hdr);
    snprintf(maxSize, sizeof(maxSize), "%u", (unsigned)kMaxTileBytes);
    bool sendEtag = false;
    if (etag && etag[0]) { // only a plain quoted token goes back to the server
        sendEtag = strlen(etag) < 48;
        for (const char *c = etag; *c && sendEtag; c++)
            sendEtag = *c > 0x20 && *c < 0x7f;
        if (sendEtag)
            snprintf(ifNone, sizeof(ifNone), "If-None-Match: %s", etag);
    }
    std::string agent = hostAgent;
    std::vector<char *> argv;
    const char *fixed[] = {"curl", "-sS", "--proto", "=https", "--tlsv1.2", "--max-time", "15", "--max-filesize", maxSize,
                           "-A", agent.c_str(), "-H", "Accept: image/png", "-D", hdr, "-o", body, "-w", "%{http_code}"};
    for (const char *a : fixed)
        argv.push_back(const_cast<char *>(a));
    if (sendEtag) {
        argv.push_back(const_cast<char *>("-H"));
        argv.push_back(ifNone);
    }
    argv.push_back(url);
    argv.push_back(nullptr);
    int pipeFd[2];
    if (pipe2(pipeFd, O_CLOEXEC) != 0)
        return -100;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, pipeFd[1], 1);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    pid_t pid;
    char *envp[] = {const_cast<char *>("PATH=/usr/bin:/bin"), nullptr};
    const int rc = posix_spawnp(&pid, "curl", &fa, nullptr, argv.data(), envp);
    posix_spawn_file_actions_destroy(&fa);
    close(pipeFd[1]);
    if (rc != 0) {
        close(pipeFd[0]);
        return -100;
    }
    char codeBuf[8] = {};
    size_t got = 0;
    for (ssize_t n; got < sizeof(codeBuf) - 1 && (n = read(pipeFd[0], codeBuf + got, sizeof(codeBuf) - 1 - got)) > 0;)
        got += (size_t)n;
    close(pipeFd[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    const int code = atoi(codeBuf);
    if (FILE *h = fopen(hdr, "rb")) { // ETag and Cache-Control max-age
        char line[256];
        while (fgets(line, sizeof(line), h)) {
            if (!strncasecmp(line, "etag:", 5)) {
                const char *v = line + 5;
                while (*v == ' ')
                    v++;
                size_t n = strcspn(v, "\r\n");
                if (n > 0 && n < 48) {
                    memcpy(newEtag, v, n);
                    newEtag[n] = 0;
                }
            } else if (!strncasecmp(line, "cache-control:", 14)) {
                if (const char *m = strstr(line, "max-age=")) {
                    const unsigned long a = strtoul(m + 8, nullptr, 10);
                    maxAge = a > 365ul * 24 * 3600 ? 365u * 24 * 3600 : (uint32_t)a;
                }
            }
        }
        fclose(h);
    }
    unlink(hdr);
    if (code == 200) {
        FILE *f = fopen(body, "rb");
        if (!f) {
            unlink(body);
            return -102;
        }
        uint8_t b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof(b), f)) > 0)
            if (!out.append(b, n, kMaxTileBytes))
                break;
        fclose(f);
    }
    unlink(body);
    if (!WIFEXITED(status) || (WEXITSTATUS(status) != 0 && code != 304)) {
        out.reset(); // curl's own failure (no network, bad certificate, too big, too slow): nothing usable
        return code && code != 200 ? code : -102;
    }
    return out.overflow ? -102 : code;
}
} // namespace
#endif

int TileMap::fetch(uint8_t z, uint32_t x, uint32_t y, const char *etag, Blob &out, char *newEtag, uint32_t &maxAge)
{
    newEtag[0] = 0;
    maxAge = 0;
#if defined(ARDUINO_ARCH_ESP32)
    // one TLS client, kept open between tiles; the server certificate must chain to HOPTICS_MAP_ROOTS
    if (!tls) {
        tls = new WiFiClientSecure();
        tls->setCACert(HOPTICS_MAP_ROOTS);
        tls->setHandshakeTimeout(15);
    }
    if (!http) {
        http = new HTTPClient();
        http->setReuse(true);
        http->setConnectTimeout(8000);
        http->setTimeout(10000);
        http->setUserAgent(kUserAgent);
    }
    char url[96];
    snprintf(url, sizeof(url), HOPTICS_MAP_URL, (unsigned)z, (unsigned)x, (unsigned)y);
    if (!http->begin(*tls, url))
        return -100;
    http->addHeader("Accept", "image/png");
    if (etag && etag[0])
        http->addHeader("If-None-Match", etag);
    const char *keys[] = {"ETag", "Cache-Control"};
    http->collectHeaders(keys, 2);
    int code = http->GET();
    if (code == 200 || code == 304) {
        String et = http->header("ETag");
        if (et.length() > 0 && et.length() < 48)
            strcpy(newEtag, et.c_str());
        String cc = http->header("Cache-Control");
        int p = cc.indexOf("max-age=");
        if (p >= 0)
            maxAge = (uint32_t)strtoul(cc.c_str() + p + 8, nullptr, 10);
    }
    if (code == 200) {
        int len = http->getSize();
        if (len > (int)kMaxTileBytes) {
            http->end();
            return -101;
        }
        if (!out.reserve(len > 0 ? (size_t)len : 32768)) {
            http->end();
            return -103;
        }
        BlobStream s(out);
        int n = http->writeToStream(&s);
        if (n <= 0 || out.overflow || (len > 0 && (int)out.len != len)) {
            http->end();
            return -102;
        }
    }
    http->end();
    if (code < 0) {
        char err[96] = "";
        tls->lastError(err, sizeof(err));
        ILOG_WARN("Hoptics map: tile server failed: %d %s", code, err); // not the address: it holds the tile's place
        tls->stop(); // start over with a fresh connection next time
    }
    return code;
#else
    if (!hostOnline.load())
        return -1;
    char path[512];
    snprintf(path, sizeof(path), "%s/%u/%u/%u.png", hostSource.c_str(), (unsigned)z, (unsigned)x, (unsigned)y);
    FILE *f = fopen(path, "rb");
    if (!f)
    {
        if (hostAgent.empty())
            return 404;
        std::lock_guard<std::mutex> one(hostNet);
        return curlFetch(z, x, y, etag, out, newEtag, maxAge);
    }
    char tag[48];
    snprintf(tag, sizeof(tag), "\"%u-%u-%u\"", (unsigned)z, (unsigned)x, (unsigned)y);
    maxAge = 7 * 24 * 3600;
    strcpy(newEtag, tag);
    if (etag && strcmp(etag, tag) == 0) {
        fclose(f);
        return 304;
    }
    uint8_t b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0)
        if (!out.append(b, n, kMaxTileBytes))
            break;
    fclose(f);
    sleepMs(5); // pretend network
    return out.overflow ? -102 : 200;
#endif
}

void TileMap::hostSetup(const char *cacheDir, const char *sourceDir)
{
#if !defined(ARDUINO_ARCH_ESP32)
    hostRoot = std::string(cacheDir) + "/hmap";
    hostSource = sourceDir;
    mkdir(cacheDir, 0755);
#else
    (void)cacheDir;
    (void)sourceDir;
#endif
}

void TileMap::hostSetDownload(const char *userAgent)
{
#if !defined(ARDUINO_ARCH_ESP32)
    hostAgent = userAgent ? userAgent : "";
#else
    (void)userAgent;
#endif
}

void TileMap::hostSetOnline(bool on)
{
#if !defined(ARDUINO_ARCH_ESP32)
    hostOnline = on;
#else
    (void)on;
#endif
}

} // namespace hoptics
