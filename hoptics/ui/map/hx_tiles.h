#pragma once
/**
 * Hoptics street map - OpenStreetMap raster tiles drawn into one RGB565 view buffer. The same engine as Hoptics MT
 * (same author), with the flash cache on MeshCore's SPIFFS.
 *
 * The map tab hands this engine a view (zoom level + a window in world pixels). A worker task
 * fills the buffer: tiles already saved on flash first, then - only while Wi-Fi is up - downloads
 * of the tiles that are actually in view (HTTPS, server checked against pinned root CAs), each one
 * saved so the same area still shows later without Wi-Fi.
 *
 * tile.openstreetmap.org usage policy, which this follows: no prefetching or "download an area for
 * offline", only tiles in view; a distinct User-Agent; keep tiles at least 7 days (or what the
 * server's Cache-Control says) and re-check expired ones with a conditional request; show
 * "(c) OpenStreetMap" on the map. https://operations.osmfoundation.org/policies/tiles/
 *
 * With a microSD card in (hx_sd.h), saved tiles go to the card instead of flash (up to 1 GB, always leaving 64 MB of
 * the card free), and ready-made map packs on the card are drawn first: Meshtastic's layout /maps/<style>/z/x/y.png
 * (the first style folder) or /map/z/x/y.png, and MeshCore's /tiles/z/x/y.png, tried in that order. A pack tile that
 * isn't a 256 px PNG gives way to a saved or downloaded one. Packs are only read, never written or re-checked.
 *
 * The engine never touches LVGL objects: the UI shows the buffer as an image and polls takeDirty().
 * Apart from a thin platform layer it is plain C++, so the PC harness runs the same code. MIT licence.
 */
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

#ifndef HOPTICS_MAP_URL
#define HOPTICS_MAP_URL "https://tile.openstreetmap.org/%u/%u/%u.png" // z, x, y
#endif
// the topographic map (contours, hill shading, trails), only while the user has picked it. OpenTopoMap asks for the same
// care with its server as above, and for its own credit on the map. https://opentopomap.org/about
#ifndef HOPTICS_TOPO_URL
#define HOPTICS_TOPO_URL "https://tile.opentopomap.org/%u/%u/%u.png" // z, x, y
#endif
#define HOPTICS_TOPO_MAX_ZOOM 17 // it has nothing closer
#ifndef HOPTICS_MAP_CACHE_KB
#define HOPTICS_MAP_CACHE_KB 2048 // flash used for saved tiles at most
#endif
#ifndef HOPTICS_MAP_FS_RESERVE_KB
#define HOPTICS_MAP_FS_RESERVE_KB 1024 // the node's own files always keep at least this much free space
#endif
#ifndef HOPTICS_MAP_MIN_ZOOM
#define HOPTICS_MAP_MIN_ZOOM 3
#endif
#ifndef HOPTICS_MAP_MAX_ZOOM
#define HOPTICS_MAP_MAX_ZOOM 18
#endif

class PNG;
struct png_draw_tag;

namespace hoptics
{

enum class MapStyle : uint8_t { Light, Dark, Red, Amber };

// One window onto the map. World size at zoom z is (256 << z) pixels square (Web Mercator).
struct MapView {
    uint8_t z = 0;
    int32_t ox = 0, oy = 0; // world pixel of the view's top-left corner
    int16_t w = 0, h = 0;
    MapStyle style = MapStyle::Dark;
    uint16_t bg = 0; // RGB565 colour where there is no tile
    bool topo = false; // OpenTopoMap instead of OpenStreetMap
    // the zoom as tiles are kept and fetched by: topo ones are 32 up, a set of their own next to the street map's
    uint8_t set() const { return (uint8_t)(z | (topo ? 32 : 0)); }
    bool same(const MapView &o) const
    {
        return z == o.z && ox == o.ox && oy == o.oy && w == o.w && h == o.h && style == o.style && bg == o.bg && topo == o.topo;
    }
};

// growable byte buffer for one tile (PSRAM when there is some)
struct Blob {
    uint8_t *data = nullptr;
    size_t len = 0, cap = 0;
    bool overflow = false;
    Blob() = default;
    Blob(const Blob &) = delete;
    Blob &operator=(const Blob &) = delete;
    ~Blob();
    bool reserve(size_t n);
    bool append(const uint8_t *p, size_t n, size_t max);
    void reset(void);
};

struct MapStatus {
    enum Problem : uint8_t { NONE, OFFLINE, BUSY, NO_LINK };
    bool enabled = true;
    bool online = false;
    uint8_t need = 0;    // tiles covering the view
    uint8_t shown = 0;   // ...of those drawn
    uint8_t pending = 0; // ...still to download
    Problem problem = NONE;
    bool storageFull = false; // the last tile could not be saved (still shown)
    bool onCard = false;      // saved tiles are on the microSD card
    uint32_t savedTiles = 0;
    uint32_t savedKB = 0;
    uint32_t capKB = 0; // the most saved tiles may take
};

class TileMap
{
  public:
    static TileMap &get(void);
    // a second view with its own worker, for a second screen (Hoptics Zero's TV). It shares the saved tiles; downloads
    // still go one at a time over both. Never made on a radio board
    static TileMap &second(void);

    // ---- UI task ----
    // allocator for the two long-lived blocks (view buffer, PNG decoder), e.g. lv_malloc; default malloc
    void setAllocator(void *(*alloc)(size_t), void (*release)(void *));
    // the view buffer: RGB565, row stride = w. Allocated on first use and again only if the size changes.
    uint16_t *buffer(int16_t w, int16_t h);
    // draw this view (cheap when nothing changed)
    void request(const MapView &v);
    // after a drag: move what is drawn by (dx, dy), fill the uncovered edges, then draw view v
    void shiftAndRequest(int32_t dx, int32_t dy, const MapView &v);
    // true once each time the worker changed the buffer
    bool takeDirty(void) { return dirty.exchange(false); }
    void setEnabled(bool on);
    bool isEnabled(void) const { return enabled.load(); }
    MapStatus status(void);
    void clearSaved(void);
    // start the worker (it reads the saved-tile index) without drawing anything yet
    void wake(void) { startWorker(); }

    // ---- any task (the web page) ----
    // a tile from the user's own tile pack (z/x/y.png), saved as if downloaded and kept a year. Waits for the
    // worker to write it (up to waitMs).
    enum ImportResult { IMPORTED, FULL, BAD, BUSY };
    ImportResult importTile(uint8_t z, uint32_t x, uint32_t y, const uint8_t *png, size_t len, uint32_t waitMs);

    // ---- PC harness ----
    // tiles are read from sourceDir/z/x/y.png instead of the internet; saved ones go to cacheDir
    static void hostSetup(const char *cacheDir, const char *sourceDir);
    static void hostSetOnline(bool on);
    // Linux handhelds (Hoptics Zero): tiles not in sourceDir are downloaded from HOPTICS_MAP_URL with the system's
    // curl (TLS checked against the system's certificates), politely, one at a time, and saved in cacheDir
    static void hostSetDownload(const char *userAgent);
    // the worker has finished everything it can do for the current view
    bool idle(void) const { return idleGen.load() == gen.load() && !working.load(); }
    // PNG decodes so far (the harness checks that panning over drawn tiles needs none)
    uint32_t decodes(void) const { return decodeCount.load(); }

  private:
    struct Tile {
        int32_t tx, ty;   // unwrapped tile coordinates (screen position = tx * 256 - ox)
        uint32_t x, y;    // wrapped server coordinates
        bool inWorld;     // ty is inside the map (no tile above the north / below the south edge)
        bool shown;       // drawn for this view
        bool gone;        // the server has no such tile (404) - nothing to wait for
        bool stale;       // drawn from flash but due for a re-check
        char etag[48];
    };
    struct Saved {
        uint8_t z; // MapView::set()
        uint32_t x, y;
        uint32_t bytes; // space on flash, rounded up to whole blocks
    };
    struct DrawCtx {
        TileMap *self;
        const MapView *v;
        int32_t dx, dy; // tile's top-left corner in the view
        uint32_t gen;
        bool aborted;
        bool complete;
        uint16_t *slot; // decoding into a kept tile (all 256 rows) instead of straight into the view
    };
    // Decoded tiles kept in PSRAM (worker-only). A drag moves the view a few pixels at a time and every step draws
    // all tiles in view again; with these, a tile already decoded is just copied, not read and decoded again.
    struct Decoded {
        uint64_t key; // tile and style; 0 = empty
        uint32_t used;
        uint16_t *px; // 256 x 256 RGB565, already recoloured
    };

    TileMap() = default;
    static TileMap *make(void);
    void startWorker(void);
    void workerLoop(void);
    bool retire(uint32_t g);
    void renderView(uint32_t g);
    void downloadMissing(uint32_t g);
    void revalidate(uint32_t g);
    bool drawPng(const uint8_t *data, size_t len, const Tile &t, const MapView &v, uint32_t g);
    static int drawRow(png_draw_tag *d);
    static int decodeRow(png_draw_tag *d);
    Decoded *findDecoded(uint64_t key);
    Decoded *slotFor(uint64_t key);
    bool blitDecoded(const Decoded &d, const Tile &t, const MapView &v, uint32_t g);
    void dropDecoded(void);
    void fillTile(const Tile &t, const MapView &v, uint32_t g);
    void setProblem(MapStatus::Problem p);
    void publishStatus(void);

    // flash cache
    void loadIndex(void);
    void flushIndex(bool now = false); // the saved-tile list to its file, when it changed (the card's: once a minute)
    bool readSaved(uint8_t z, uint32_t x, uint32_t y, Blob &png, uint32_t &fetched, uint32_t &maxAge, char *etag);
    bool save(uint8_t z, uint32_t x, uint32_t y, const uint8_t *png, size_t len, uint32_t maxAge, const char *etag);
    struct Import {
        uint8_t z;
        uint32_t x, y;
        const uint8_t *png;
        size_t len;
        ImportResult result;
    };
    std::mutex impLock; // guards imp; the worker writes it while holding the lock
    Import *imp = nullptr;
    std::atomic<bool> impWaiting{false};
    void takeImport(void);
    void touchSaved(uint8_t z, uint32_t x, uint32_t y, uint32_t maxAge, const char *etag);
    void forget(uint8_t z, uint32_t x, uint32_t y);
    bool makeRoom(uint32_t bytes);
    void wipeSaved(void);

    // network
    bool online(void) const;
    int fetch(uint8_t z, uint32_t x, uint32_t y, const char *etag, Blob &out, char *newEtag, uint32_t &maxAge);

    // state shared with the UI task
    std::mutex bufLock; // guards buf/bufW/bufH and every write into the buffer
    uint16_t *buf = nullptr;
    int16_t bufW = 0, bufH = 0;
    std::mutex reqLock; // guards req
    MapView req;
    std::atomic<uint32_t> gen{0};     // bumped by every new view
    std::atomic<uint32_t> idleGen{0}; // last generation the worker finished
    std::atomic<bool> working{false};
    std::atomic<bool> dirty{false};
    std::atomic<bool> enabled{true};
    std::atomic<bool> wipeRequested{false};
    std::atomic<bool> started{false}; // a worker is running (it ends itself when idle, to give its memory back)
    std::atomic<bool> incomplete{false}; // it ended with tiles still to fetch (waiting for Wi-Fi)
    std::mutex statLock;
    MapStatus stat;
    void *(*longAlloc)(size_t) = nullptr;
    void (*longFree)(void *) = nullptr;

    // worker-only state
    PNG *png = nullptr;
    std::vector<Decoded> decoded;
    uint32_t decodedTick = 0;
    std::atomic<uint32_t> decodeCount{0};
    uint16_t row[256] = {}; // one decoded tile line (scratch)
    MapView cur;             // view being drawn
    std::vector<Tile> tiles; // tiles of cur
    std::vector<Saved> saved;
    bool indexLoaded = false, indexDirty = false;
    uint32_t indexAt = 0; // when the list was last written
    uint64_t savedBytes = 0; // summed in 64 bits: a long list of big tiles could pass 4 GB
    uint64_t dirMade = 0; // bit per MapView::set() whose directory exists
    struct Backoff {
        uint32_t until = 0, ms = 0;
        MapStatus::Problem why = MapStatus::NONE;
        void wait(bool answered);
        bool waiting(void) const;
    } backoff[2]; // the street map's server, and the topo map's
    std::vector<uint64_t> notFound; // z/x/y the server answered 404 for (not asked again this boot)
};

} // namespace hoptics
