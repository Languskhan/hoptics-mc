// City locator (see hx_city.h). MIT licence.
#include "hx_city.h"

#include <stdlib.h>
#include <string.h>
#if defined(ESP32)
#include <esp_heap_caps.h>
#endif

namespace hxcity
{
namespace
{
struct Place {
    int32_t minLat, minLon, maxLat, maxLon;
    uint32_t rings; // offset of the first ring's point count
    uint32_t name;  // offset of the name
    uint16_t ringCount;
    uint8_t kind;
    uint8_t nameLen;
};

constexpr int32_t LAT_MAX = 90000000, LON_MAX = 180000000;

const uint8_t *data = nullptr;
Place *places = nullptr;
int places_n = 0;

inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline int32_t rd32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}
inline bool latOk(int32_t v) { return v >= -LAT_MAX && v <= LAT_MAX; }
inline bool lonOk(int32_t v) { return v >= -LON_MAX && v <= LON_MAX; }

void *bigAlloc(size_t n)
{
#if defined(ESP32)
    return heap_caps_malloc_prefer(n, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_DEFAULT);
#else
    return malloc(n);
#endif
}
void bigFree(void *p)
{
#if defined(ESP32)
    heap_caps_free(p);
#else
    free(p);
#endif
}

// even-odd crossings of a ray from (lat, lon) towards +lon, over every ring of one place: odd = inside. The
// coordinates were range-checked by load(), and the differences are taken in 64 bits, so nothing can overflow.
bool inside(const Place &pl, int32_t lat, int32_t lon)
{
    const uint8_t *p = data + pl.rings;
    bool in = false;
    for (uint16_t r = 0; r < pl.ringCount; ++r) {
        const uint16_t n = rd16(p);
        p += 2;
        if (n >= 2) {
            int64_t alat = rd32(p + (size_t)(n - 1) * 8), alon = rd32(p + (size_t)(n - 1) * 8 + 4);
            for (uint16_t i = 0; i < n; ++i) {
                const int64_t blat = rd32(p + (size_t)i * 8), blon = rd32(p + (size_t)i * 8 + 4);
                if ((alat > lat) != (blat > lat)) { // the edge spans the ray's latitude, so blat != alat
                    const double x = (double)(blon - alon) * (double)(lat - alat) / (double)(blat - alat) + (double)alon;
                    if ((double)lon < x)
                        in = !in;
                }
                alat = blat, alon = blon;
            }
        }
        p += (size_t)n * 8;
    }
    return in;
}
} // namespace

void unload(void)
{
    bigFree(places);
    places = nullptr;
    places_n = 0;
    data = nullptr;
}

bool loaded(void) { return places != nullptr; }
int count(void) { return places_n; }

bool load(const uint8_t *d, size_t len)
{
    unload();
    if (!d || len < 8 || len > MAX_FILE || memcmp(d, "WCTY", 4) != 0 || d[4] != 1)
        return false;
    const int n = rd16(d + 6);
    if (n == 0)
        return false;
    // every record takes at least 20 bytes, so a count the file can't hold is refused before the index is made
    if ((size_t)n > (len - 8) / 20)
        return false;
    Place *pl = (Place *)bigAlloc(sizeof(Place) * (size_t)n);
    if (!pl)
        return false;
    size_t off = 8; // off <= len throughout; each step checks the bytes it needs against what is left (len - off)
    bool ok = true;
    for (int i = 0; ok && i < n; ++i) {
        Place &p = pl[i];
        if (len - off < 2) {
            ok = false;
            break;
        }
        p.kind = d[off];
        p.nameLen = d[off + 1];
        off += 2;
        if (p.kind > Cdp || p.nameLen == 0 || p.nameLen > MAX_NAME || len - off < (size_t)p.nameLen + 18) {
            ok = false;
            break;
        }
        p.name = (uint32_t)off;
        off += p.nameLen;
        p.minLat = rd32(d + off), p.minLon = rd32(d + off + 4);
        p.maxLat = rd32(d + off + 8), p.maxLon = rd32(d + off + 12);
        p.ringCount = rd16(d + off + 16);
        off += 18;
        if (!latOk(p.minLat) || !latOk(p.maxLat) || !lonOk(p.minLon) || !lonOk(p.maxLon) || p.minLat > p.maxLat ||
            p.minLon > p.maxLon) {
            ok = false;
            break;
        }
        p.rings = (uint32_t)off;
        for (uint16_t r = 0; ok && r < p.ringCount; ++r) { // walk every ring and check every point
            if (len - off < 2) {
                ok = false;
                break;
            }
            const size_t pts = rd16(d + off);
            off += 2;
            if ((len - off) / 8 < pts) {
                ok = false;
                break;
            }
            for (size_t k = 0; k < pts; ++k)
                if (!latOk(rd32(d + off + k * 8)) || !lonOk(rd32(d + off + k * 8 + 4))) {
                    ok = false;
                    break;
                }
            off += pts * 8;
        }
    }
    if (!ok || off != len) { // trailing bytes mean the file isn't what it says either
        bigFree(pl);
        return false;
    }
    data = d;
    places = pl;
    places_n = n;
    return true;
}

bool lookup(int32_t lat, int32_t lon, char *out, size_t n, uint8_t *kind)
{
    if (out && n)
        out[0] = '\0';
    if (!places || !latOk(lat) || !lonOk(lon))
        return false;
    for (int i = 0; i < places_n; ++i) {
        const Place &pl = places[i];
        if (lat < pl.minLat || lat > pl.maxLat || lon < pl.minLon || lon > pl.maxLon)
            continue;
        if (!inside(pl, lat, lon))
            continue;
        if (out && n) {
            const size_t k = pl.nameLen < n - 1 ? pl.nameLen : n - 1;
            for (size_t j = 0; j < k; ++j) {
                const uint8_t c = data[pl.name + j];
                out[j] = (c < 0x20 || c == 0x7f) ? '?' : (char)c;
            }
            out[k] = '\0';
        }
        if (kind)
            *kind = pl.kind;
        return true;
    }
    return false;
}

void Steady::reset(void)
{
    now[0] = pending[0] = '\0';
    hits = 0;
    first = true;
}

bool Steady::feed(const char *name)
{
    if (!name)
        name = "";
    if (!strncmp(name, now, MAX_NAME)) {
        hits = 0;
        first = false;
        return false;
    }
    if (!strncmp(name, pending, MAX_NAME)) {
        if (hits < 255)
            ++hits;
    } else {
        strncpy(pending, name, MAX_NAME);
        pending[MAX_NAME] = '\0';
        hits = 1;
    }
    if (hits < 2 && !first)
        return false;
    first = false;
    memcpy(now, pending, sizeof(now));
    hits = 0;
    return true;
}
} // namespace hxcity
