// City locator: which city, town or census-designated place the GPS fix is inside, from an offline boundary file
// (cities.bin, built by tools/make_cities.py from US Census TIGER/Line place boundaries). Nothing is sent: the
// position never leaves the node. Plain C++ with no Arduino calls, so the PC harness tests it under ASan/UBSan and
// libFuzzer (harness/city, harness/fuzz/fuzz_city.cpp). MIT licence.
//
// The file comes off the SD card, so every byte of it is treated as hostile (SECURITY.md): load() walks the whole
// file once, checks every count and offset against its length and every coordinate against the globe's range, and
// refuses the file (fail closed) if anything is out of place. After that, lookups only read what load() checked.
//
// File format "WCTY" version 1, little-endian:
//   "WCTY"  u8 version = 1  u8 reserved  u16 count
//   count x record:
//     u8 kind (0 = incorporated city or town, 1 = census-designated place)
//     u8 name_len, name bytes (UTF-8, no terminator)
//     i32 min_lat_e6, i32 min_lon_e6, i32 max_lat_e6, i32 max_lon_e6   (bounding box)
//     u16 ring_count
//     ring_count x ( u16 point_count, point_count x (i32 lat_e6, i32 lon_e6) )
// A point is inside a place when a ray from it crosses the place's rings an odd number of times (even-odd rule):
// that handles holes (a county island inside a city) and places made of separate pieces.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace hxcity
{
constexpr size_t MAX_FILE = 4u * 1024u * 1024u; // the biggest state is about 2.1 MB
constexpr size_t MAX_NAME = 63;                 // bytes, as the file-building script cuts them

enum Kind : uint8_t { City = 0, Cdp = 1 }; // Cdp: census-designated place (Orangevale, Fair Oaks...), not legal limits

// Check and index the file. The caller keeps `data` alive (and unchanged) while it is loaded. False: a bad file,
// or no memory for the index; nothing stays loaded.
bool load(const uint8_t *data, size_t len);
void unload(void);
bool loaded(void);
int count(void);

// The place containing the point (micro-degrees), copied into out (n bytes, always terminated; control characters
// in the file's name become '?'), or false when the point is outside every place (out is then ""). `kind` optional.
bool lookup(int32_t lat_e6, int32_t lon_e6, char *out, size_t n, uint8_t *kind = nullptr);

// What the screens show, steadied: a new answer (a place, or "" for outside every place) has to come up on two checks
// in a row before it is shown, so GPS wobble on a boundary can't make the name flicker. The first answer after a
// start shows at once.
class Steady
{
  public:
    // feed one check's answer; true when what is shown changed (then shown() is the new one)
    bool feed(const char *name);
    const char *shown(void) const { return now; }
    void reset(void);

  private:
    char now[MAX_NAME + 1] = "";
    char pending[MAX_NAME + 1] = "";
    uint8_t hits = 0;
    bool first = true;
};
} // namespace hxcity
