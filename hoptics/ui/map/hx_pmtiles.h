#pragma once
/**
 * PMTiles v3 archive reader: finds the bytes of one z/x/y tile inside a single .pmtiles file.
 *
 * Hoptics already draws 256 px PNG tiles; a PMTiles archive just holds those same PNGs with an index in front, so
 * this only answers "where is z/x/y" and the existing decoder does the rest. One file replaces the millions of
 * little files a z/x/y folder pack needs on a FAT card.
 *
 * Nothing here touches the filesystem, the network or LVGL: reads come through a Source callback (an SD file,
 * LittleFS, or a FILE* in the PC harness) and the directory's gzip through an Inflate callback, so the harness runs
 * exactly this code. MIT licence.
 *
 * SECURITY: every byte read from the archive is hostile. Offsets and lengths out of the file, directories that
 * claim more entries or more decompressed bytes than the caps below, cyclic or over-deep leaf chains, and
 * truncated varints are all rejected rather than trusted; nothing is sized from a number the file supplies.
 */
#include <stddef.h>
#include <stdint.h>

namespace hoptics
{
namespace pmt
{

// Caps. A directory is read into a fixed buffer the caller owns, never one sized from the file.
constexpr size_t kMaxDirBytes = 64u * 1024;  // one directory, decompressed (a real root is ~3 KB, a leaf ~4 KB)
// Entries in one directory. Nothing is allocated per entry, so this only bounds how long a lookup may spend in a
// damaged file; it is set well above what a real pack holds (around 6 bytes an entry, so a 64 KB directory tops
// out near 11,000) rather than close to it, where a valid pack would be turned away.
constexpr uint32_t kMaxEntries = 65536;
constexpr uint8_t kMaxDepth = 4;             // root + leaf levels followed before giving up
constexpr uint32_t kMaxTileBytes = 256u * 1024; // one tile's bytes (a 256 px PNG is far under this)

enum class Compression : uint8_t { Unknown = 0, None = 1, Gzip = 2, Brotli = 3, Zstd = 4 };
enum class TileType : uint8_t { Unknown = 0, Mvt = 1, Png = 2, Jpeg = 3, Webp = 4, Avif = 5 };

// Reads n bytes at off from the archive. False on any short or failed read.
typedef bool (*ReadFn)(void *ctx, uint64_t off, uint8_t *dst, size_t n);
// Decompresses a gzip member. *outLen is the buffer size in, the byte count out. False if it does not fit or is bad.
typedef bool (*GunzipFn)(void *ctx, const uint8_t *in, size_t inLen, uint8_t *out, size_t *outLen);

// Constructors spelled out rather than left to aggregate initialisation: the radios build at gnu++11, where a
// member with a default value makes a struct a non-aggregate and Source{a, b, c} stops compiling.
struct Source {
    ReadFn read;
    void *ctx;
    uint64_t size; // the archive's own size: every offset is checked against it
    Source() : read(nullptr), ctx(nullptr), size(0) {}
    Source(ReadFn r, void *c, uint64_t n) : read(r), ctx(c), size(n) {}
};

struct Inflate {
    GunzipFn gunzip; // may be null when the archive's directories are uncompressed
    void *ctx;
    Inflate() : gunzip(nullptr), ctx(nullptr) {}
    Inflate(GunzipFn g, void *c) : gunzip(g), ctx(c) {}
};

enum class Status : uint8_t {
    Ok = 0,
    NotPmTiles,    // wrong magic
    BadVersion,    // not spec version 3
    BadHeader,     // a header offset or length falls outside the file
    NeedInflate,   // directories are compressed and no gunzip was given
    Unsupported,   // a compression or tile type this build does not read
    BadDirectory,  // a directory is truncated, over-long, or claims too many entries
    NotFound,      // no such tile in the archive
    ReadFailed,    // the Source could not deliver the bytes
};

const char *statusText(Status s);  // user-facing, naming no path: for the log, where there is room
const char *statusShort(Status s); // the same in a few words, for a line on the map

class Archive
{
  public:
    // Reads and checks the 127-byte header. dirBuf is scratch the caller owns, used for one directory at a time;
    // dirBufLen must be at least 4 KB and is capped at kMaxDirBytes. Nothing is allocated here.
    Status open(const Source &src, const Inflate &inf, uint8_t *dirBuf, size_t dirBufLen);

    bool isOpen(void) const { return open_; }

    // Where tile z/x/y lives, for the caller to read with its own Source. Status::NotFound when the archive
    // simply has no such tile, which is normal outside its area.
    Status find(uint8_t z, uint32_t x, uint32_t y, uint64_t *tileOff, uint32_t *tileLen);

    // What the archive says about itself (only read once open() returned Ok).
    uint8_t minZoom(void) const { return minZoom_; }
    uint8_t maxZoom(void) const { return maxZoom_; }
    TileType tileType(void) const { return tileType_; }
    Compression tileCompression(void) const { return tileComp_; }
    // Bounds in degrees; the UI uses them to say where a pack covers and to keep the view inside it.
    double west(void) const { return minLonE7_ / 1e7; }
    double south(void) const { return minLatE7_ / 1e7; }
    double east(void) const { return maxLonE7_ / 1e7; }
    double north(void) const { return maxLatE7_ / 1e7; }
    uint64_t tileCount(void) const { return addressed_; }

    // z/x/y to the PMTiles tile id (Hilbert order within a zoom). Public for the tests.
    static bool tileId(uint8_t z, uint32_t x, uint32_t y, uint64_t *id);

  private:
    struct Entry {
        uint64_t id;
        uint64_t offset;
        uint32_t length;
        uint32_t runLength; // 0 marks a pointer to a leaf directory
    };

    // Puts the directory at off/len in dirBuf_ (unpacking it if needed), reusing the kept root or the remembered
    // last leaf when it is the same one.
    Status loadDir(uint64_t off, uint32_t len, bool isRoot, const uint8_t **dir, size_t *dirLen);
    // Finds the entry covering id in that directory. found=false with Status::Ok means it holds no entry for it.
    Status lookup(uint64_t off, uint32_t len, uint64_t id, Entry *out, bool *found, bool isRoot);
    bool inFile(uint64_t off, uint64_t len) const { return len <= src_.size && off <= src_.size - len; }

    Source src_;
    Inflate inf_;
    uint8_t *dirBuf_ = nullptr;
    size_t dirCap_ = 0;
    bool open_ = false;

    // The root directory, unpacked once at the front of dirBuf_, and the last leaf unpacked after it.
    size_t rootBytes_ = 0;
    bool rootReady_ = false;
    uint64_t leafAt_ = 0;
    uint32_t leafPacked_ = 0;
    size_t leafBytes_ = 0;

    uint64_t rootOff_ = 0, leafOff_ = 0, dataOff_ = 0, addressed_ = 0;
    uint32_t rootLen_ = 0;
    uint64_t leafLen_ = 0, dataLen_ = 0;
    Compression intComp_ = Compression::Unknown, tileComp_ = Compression::Unknown;
    TileType tileType_ = TileType::Unknown;
    uint8_t minZoom_ = 0, maxZoom_ = 0;
    int32_t minLonE7_ = 0, minLatE7_ = 0, maxLonE7_ = 0, maxLatE7_ = 0;
};

} // namespace pmt
} // namespace hoptics
