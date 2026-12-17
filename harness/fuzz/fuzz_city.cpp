// Fuzzes the city locator with arbitrary cities.bin contents (it comes off the SD card: hostile). The first 8 bytes
// pick the point to look up; the rest is the file. Must never crash, read out of bounds or hit undefined behaviour,
// and a name, when found, is terminated and free of control characters.
#include "hx_city.h"
#include <cstdint>
#include <cstring>
#include <cstdlib>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 8)
        return 0;
    int32_t lat, lon;
    memcpy(&lat, data, 4);
    memcpy(&lon, data + 4, 4);
    // half the time make the file start right, so the fuzzer gets past the header
    const bool fix = size > 8 && (data[8] & 1);
    const size_t n = size - 8;
    uint8_t *f = (uint8_t *)malloc(n ? n : 1);
    memcpy(f, data + 8, n);
    if (fix && n >= 6)
        memcpy(f, "WCTY\x01\x00", 6);
    if (hxcity::load(f, n)) {
        char out[64];
        if (hxcity::lookup(lat % 90000001, lon % 180000001, out, sizeof out)) {
            const size_t k = strlen(out);
            if (k >= sizeof out)
                abort();
            for (size_t i = 0; i < k; i++)
                if ((uint8_t)out[i] < 0x20)
                    abort();
        }
        hxcity::lookup(lat, lon, out, sizeof out);
    }
    hxcity::unload();
    free(f);
    return 0;
}
