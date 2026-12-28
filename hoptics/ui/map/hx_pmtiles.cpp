// PMTiles v3 reader. See hx_pmtiles.h. Plain C++: no filesystem, no network, no LVGL. MIT licence.
#include "hx_pmtiles.h"

#include <string.h>

namespace hoptics
{
namespace pmt
{
namespace
{
constexpr size_t kHeaderBytes = 127;
constexpr size_t kMinDirBuf = 4096;

uint64_t le64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--)
        v = (v << 8) | p[i];
    return v;
}

int32_t le32s(const uint8_t *p)
{
    uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return (int32_t)v;
}

// One varint. Returns false on a truncated or over-long encoding (never reads past end).
bool varint(const uint8_t *buf, size_t len, size_t *pos, uint64_t *out)
{
    uint64_t v = 0;
    uint8_t shift = 0;
    while (*pos < len) {
        const uint8_t b = buf[(*pos)++];
        if (shift > 63)
            return false;
        v |= (uint64_t)(b & 0x7f) << shift;
        if (!(b & 0x80)) {
            *out = v;
            return true;
        }
        shift += 7;
    }
    return false; // ran off the end
}

// Hilbert d2xy, the inverse of the curve PMTiles orders tiles along.
void rotate(uint32_t n, uint32_t *x, uint32_t *y, uint32_t rx, uint32_t ry)
{
    if (ry == 0) {
        if (rx == 1) {
            *x = n - 1 - *x;
            *y = n - 1 - *y;
        }
        const uint32_t t = *x;
        *x = *y;
        *y = t;
    }
}
} // namespace

const char *statusText(Status s)
{
    switch (s) {
    case Status::Ok:
        return "ok";
    case Status::NotPmTiles:
        return "not a PMTiles map file";
    case Status::BadVersion:
        return "a PMTiles version this firmware doesn't read";
    case Status::BadHeader:
        return "the map file's header is damaged";
    case Status::NeedInflate:
        return "this build can't unpack the map file's index";
    case Status::Unsupported:
        return "the map file holds tiles in a format this firmware doesn't draw";
    case Status::BadDirectory:
        return "the map file's index is damaged";
    case Status::NotFound:
        return "no tile there";
    case Status::ReadFailed:
        return "the map file couldn't be read";
    }
    return "unknown";
}

// The map has one short line to say this in, on a screen as narrow as 320 px, so these stay to a few words and
// the log keeps the fuller wording above.
const char *statusShort(Status s)
{
    switch (s) {
    case Status::Ok:
        return "ok";
    case Status::NotPmTiles:
        return "not a map pack";
    case Status::BadVersion:
        return "unsupported version";
    case Status::BadHeader:
        return "damaged header";
    case Status::NeedInflate:
        return "index can't be unpacked";
    case Status::Unsupported:
        return "unsupported tile format";
    case Status::BadDirectory:
        return "damaged index";
    case Status::NotFound:
        return "no tile there";
    case Status::ReadFailed:
        return "can't be read";
    }
    return "unknown";
}

bool Archive::tileId(uint8_t z, uint32_t x, uint32_t y, uint64_t *id)
{
    if (z > 31)
        return false;
    const uint64_t n = 1ull << z;
    if (x >= n || y >= n)
        return false;
    // tiles of every zoom below z come first: (4^z - 1) / 3
    uint64_t acc = 0;
    for (uint8_t i = 0; i < z; i++)
        acc += 1ull << (2 * i);
    uint64_t d = 0;
    uint32_t rx, ry, tx = x, ty = y;
    for (uint64_t s = n / 2; s > 0; s /= 2) {
        rx = (tx & s) ? 1 : 0;
        ry = (ty & s) ? 1 : 0;
        d += s * s * ((3 * rx) ^ ry);
        rotate((uint32_t)n, &tx, &ty, rx, ry);
    }
    *id = acc + d;
    return true;
}

Status Archive::open(const Source &src, const Inflate &inf, uint8_t *dirBuf, size_t dirBufLen)
{
    open_ = false;
    rootReady_ = false;
    rootBytes_ = 0;
    leafBytes_ = 0;
    leafAt_ = 0;
    leafPacked_ = 0;
    if (!src.read || !dirBuf || dirBufLen < kMinDirBuf || src.size < kHeaderBytes)
        return Status::BadHeader;
    src_ = src;
    inf_ = inf;
    dirBuf_ = dirBuf;
    dirCap_ = dirBufLen > kMaxDirBytes ? kMaxDirBytes : dirBufLen;

    uint8_t h[kHeaderBytes];
    if (!src_.read(src_.ctx, 0, h, sizeof h))
        return Status::ReadFailed;
    if (memcmp(h, "PMTiles", 7) != 0)
        return Status::NotPmTiles;
    if (h[7] != 3)
        return Status::BadVersion;

    rootOff_ = le64(h + 8);
    const uint64_t rootLen = le64(h + 16);
    leafOff_ = le64(h + 40);
    leafLen_ = le64(h + 48);
    dataOff_ = le64(h + 56);
    dataLen_ = le64(h + 64);
    addressed_ = le64(h + 72);
    intComp_ = (Compression)h[97];
    tileComp_ = (Compression)h[98];
    tileType_ = (TileType)h[99];
    minZoom_ = h[100];
    maxZoom_ = h[101];
    minLonE7_ = le32s(h + 102);
    minLatE7_ = le32s(h + 106);
    maxLonE7_ = le32s(h + 110);
    maxLatE7_ = le32s(h + 114);

    // Every section must sit inside the file, and the root directory must fit the scratch buffer.
    if (rootLen == 0 || rootLen > 0xffffffffull || !inFile(rootOff_, rootLen))
        return Status::BadHeader;
    if (!inFile(leafOff_, leafLen_) || !inFile(dataOff_, dataLen_))
        return Status::BadHeader;
    rootLen_ = (uint32_t)rootLen;
    if (maxZoom_ < minZoom_ || maxZoom_ > 31)
        return Status::BadHeader;

    if (intComp_ == Compression::Gzip && !inf_.gunzip)
        return Status::NeedInflate;
    if (intComp_ != Compression::Gzip && intComp_ != Compression::None)
        return Status::Unsupported;
    // Hoptics draws PNG and JPEG; vector tiles need a renderer this firmware does not have.
    if (tileType_ != TileType::Png && tileType_ != TileType::Jpeg)
        return Status::Unsupported;
    if (tileComp_ != Compression::None && tileComp_ != Compression::Unknown)
        return Status::Unsupported; // a gzipped PNG payload would need inflating per tile

    open_ = true;
    return Status::Ok;
}

// Puts the directory at off/len in memory and hands back where it is. The root stays unpacked for as long as the
// archive is open, and the last leaf is remembered: a map view's tiles are neighbours, so they nearly always want
// the same leaf, and re-reading and re-inflating it for every one of them is the whole cost of a lookup.
Status Archive::loadDir(uint64_t off, uint32_t len, bool isRoot, const uint8_t **dir, size_t *dirLen)
{
    if (len == 0 || !inFile(off, len))
        return Status::BadDirectory;

    if (isRoot && rootReady_) {
        *dir = dirBuf_;
        *dirLen = rootBytes_;
        return Status::Ok;
    }
    if (!isRoot && leafBytes_ && leafAt_ == off && leafPacked_ == len) {
        *dir = dirBuf_ + rootBytes_;
        *dirLen = leafBytes_;
        return Status::Ok; // same leaf as last time
    }

    // The root sits at the front of the buffer and keeps its space; leaves use whatever is left.
    uint8_t *dst = isRoot ? dirBuf_ : dirBuf_ + rootBytes_;
    const size_t room = dirCap_ - (isRoot ? 0 : rootBytes_);

    size_t have = 0;
    if (intComp_ == Compression::Gzip) {
        if ((size_t)len > room / 2)
            return Status::BadDirectory; // no space to hold it packed and unpacked at once
        uint8_t *packed = dst + room - len;
        if (!src_.read(src_.ctx, off, packed, len))
            return Status::ReadFailed;
        size_t outLen = room - len;
        if (!inf_.gunzip(inf_.ctx, packed, len, dst, &outLen))
            return Status::BadDirectory;
        have = outLen;
    } else {
        if ((size_t)len > room)
            return Status::BadDirectory;
        if (!src_.read(src_.ctx, off, dst, len))
            return Status::ReadFailed;
        have = len;
    }

    if (isRoot) {
        rootBytes_ = have;
        rootReady_ = true;
        leafBytes_ = 0; // the leaf region just moved
    } else {
        leafAt_ = off;
        leafPacked_ = len;
        leafBytes_ = have;
    }
    *dir = dst;
    *dirLen = have;
    return Status::Ok;
}

Status Archive::lookup(uint64_t off, uint32_t len, uint64_t id, Entry *out, bool *found, bool isRoot)
{
    *found = false;
    const uint8_t *dir = nullptr;
    size_t dirLen = 0;
    const Status ls = loadDir(off, len, isRoot, &dir, &dirLen);
    if (ls != Status::Ok)
        return ls;

    size_t pos = 0;
    uint64_t count = 0;
    if (!varint(dir, dirLen, &pos, &count))
        return Status::BadDirectory;
    if (count == 0 || count > kMaxEntries)
        return Status::BadDirectory;
    const uint32_t n = (uint32_t)count;

    // The four arrays are stored one after another, so one pass finds the entry covering id without
    // keeping them: ids first (deltas), then run lengths, then lengths, then offsets.
    uint64_t lastId = 0;
    uint32_t hit = n; // index of the entry whose id is the largest <= our id
    uint64_t hitId = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t d = 0;
        if (!varint(dir, dirLen, &pos, &d))
            return Status::BadDirectory;
        if (d > UINT64_MAX - lastId)
            return Status::BadDirectory;
        lastId += d;
        if (lastId <= id) {
            hit = i;
            hitId = lastId;
        }
    }
    if (hit == n) {
        return Status::Ok; // every entry sits above this tile: not in this archive
    }

    // Run lengths, then lengths, then offsets, each n varints long. We need entry `hit`'s run length and length,
    // and its offset — and an offset of 0 means "straight after the entry before it", so resolving it walks the
    // lengths and offsets arrays together from the start, with one cursor in each.
    uint64_t runLength = 0, length = 0, offset = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t v = 0;
        if (!varint(dir, dirLen, &pos, &v))
            return Status::BadDirectory;
        if (i == hit)
            runLength = v;
    }

    size_t lenCur = pos; // start of the lengths array
    for (uint32_t i = 0; i < n; i++) {
        uint64_t v = 0;
        if (!varint(dir, dirLen, &pos, &v))
            return Status::BadDirectory;
    }
    size_t offCur = pos; // start of the offsets array

    uint64_t prevOff = 0, prevLen = 0;
    for (uint32_t i = 0; i <= hit; i++) {
        uint64_t len = 0, off = 0;
        if (!varint(dir, dirLen, &lenCur, &len) || !varint(dir, dirLen, &offCur, &off))
            return Status::BadDirectory;
        uint64_t abs;
        if (off == 0) {
            if (i == 0)
                return Status::BadDirectory; // nothing to follow
            if (prevOff > UINT64_MAX - prevLen)
                return Status::BadDirectory;
            abs = prevOff + prevLen;
        } else {
            abs = off - 1;
        }
        if (i == hit) {
            length = len;
            offset = abs;
        }
        prevOff = abs;
        prevLen = len;
    }

    if (length == 0 || length > 0xffffffffull)
        return Status::BadDirectory;

    out->id = hitId;
    out->offset = offset;
    out->length = (uint32_t)length;
    out->runLength = runLength > 0xffffffffull ? 0xffffffffu : (uint32_t)runLength;
    *found = true;
    return Status::Ok;
}

Status Archive::find(uint8_t z, uint32_t x, uint32_t y, uint64_t *tileOff, uint32_t *tileLen)
{
    if (!open_ || !tileOff || !tileLen)
        return Status::BadHeader;
    if (z < minZoom_ || z > maxZoom_)
        return Status::NotFound;
    uint64_t id = 0;
    if (!tileId(z, x, y, &id))
        return Status::NotFound;

    uint64_t dirOff = rootOff_;
    uint32_t dirLen = rootLen_;
    for (uint8_t depth = 0; depth < kMaxDepth; depth++) {
        Entry e{};
        bool found = false;
        const Status st = lookup(dirOff, dirLen, id, &e, &found, depth == 0);
        if (st != Status::Ok)
            return st;
        if (!found)
            return Status::NotFound;

        if (e.runLength == 0) {
            // a pointer into the leaf section: offset is relative to leafOff_
            if (e.length > leafLen_ || e.offset > leafLen_ - e.length)
                return Status::BadDirectory;
            const uint64_t next = leafOff_ + e.offset;
            if (next == dirOff && e.length == dirLen)
                return Status::BadDirectory; // points at itself
            dirOff = next;
            dirLen = e.length;
            continue;
        }

        // a run of identical tiles starting at e.id covers ours, or it does not
        if (id >= e.id + e.runLength)
            return Status::NotFound;
        if (e.length > kMaxTileBytes)
            return Status::BadDirectory;
        if (e.length > dataLen_ || e.offset > dataLen_ - e.length)
            return Status::BadDirectory;
        *tileOff = dataOff_ + e.offset;
        *tileLen = e.length;
        return Status::Ok;
    }
    return Status::BadDirectory; // leaf chain deeper than any real archive
}

} // namespace pmt
} // namespace hoptics
