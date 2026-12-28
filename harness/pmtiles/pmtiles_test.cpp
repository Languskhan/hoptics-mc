// Spike test: read every tile out of a real PMTiles archive written by the reference library, and check the
// reader refuses damaged ones. PC only; stands in for what would become harness/pmtiles/.
#include "../../hoptics/ui/map/hx_pmtiles.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "../../hoptics/ui/map/hx_gunzip.h"

using namespace hoptics::pmt;

namespace
{
struct FileSrc {
    FILE *f;
};

bool fileRead(void *ctx, uint64_t off, uint8_t *dst, size_t n)
{
    FileSrc *s = (FileSrc *)ctx;
    if (fseeko(s->f, (off_t)off, SEEK_SET) != 0)
        return false;
    return fread(dst, 1, n, s->f) == n;
}

long inflates = 0, inflatedBytes = 0;

// the firmware's own gunzip (puff), so the harness exercises exactly what the radios run
bool gunzip(void *, const uint8_t *in, size_t inLen, uint8_t *out, size_t *outLen)
{
    inflates++;
    inflatedBytes += (long)inLen;
    return hoptics::gunzip(in, inLen, out, outLen);
}

uint64_t fileSize(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fseeko(f, 0, SEEK_END);
    const uint64_t n = (uint64_t)ftello(f);
    fclose(f);
    return n;
}

int failures = 0;
void check(bool ok, const char *what)
{
    if (!ok) {
        printf("  FAIL: %s\n", what);
        failures++;
    }
}
} // namespace

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "test.pmtiles";
    FileSrc fs{fopen(path, "rb")};
    if (!fs.f) {
        printf("cannot open %s\n", path);
        return 2;
    }
    Source src{fileRead, &fs, fileSize(path)};
    Inflate inf{gunzip, nullptr};
    std::vector<uint8_t> dirBuf(64 * 1024);

    Archive a;
    Status st = a.open(src, inf, dirBuf.data(), dirBuf.size());
    printf("open: %s\n", statusText(st));
    if (st != Status::Ok)
        return 1;
    printf("  zooms %u..%u, tiles %llu, bounds %.4f,%.4f .. %.4f,%.4f\n", a.minZoom(), a.maxZoom(),
           (unsigned long long)a.tileCount(), a.west(), a.south(), a.east(), a.north());

    // every tile the archive claims, read back and matched against what the generator put in it
    int got = 0;
    for (uint8_t z = a.minZoom(); z <= a.maxZoom(); z++) {
        const uint32_t n = 1u << z;
        for (uint32_t x = 0; x < n; x++)
            for (uint32_t y = 0; y < n; y++) {
                uint64_t off = 0;
                uint32_t len = 0;
                const Status s = a.find(z, x, y, &off, &len);
                if (s != Status::Ok) {
                    printf("  FAIL: z%u/%u/%u -> %s\n", z, x, y, statusText(s));
                    failures++;
                    continue;
                }
                std::vector<uint8_t> tile(len);
                check(fileRead(&fs, off, tile.data(), len), "tile read");
                check(len > 8 && memcmp(tile.data(), "\x89PNG", 4) == 0, "tile is a PNG");
                // The generator marks each tile either as a shared "OCEAN" tile (which the writer dedups into a
                // run, so several z/x/y share one copy) or with its own z/x/y appended, so a mix-up shows up.
                const bool shared = len >= 5 && memcmp(tile.data() + len - 5, "OCEAN", 5) == 0;
                const bool tagged3 = len >= 3 && tile[len - 3] == z && tile[len - 2] == (uint8_t)x && tile[len - 1] == (uint8_t)y;
                const bool tagged5 = len >= 5 && tile[len - 5] == z && tile[len - 4] == (uint8_t)(x >> 8) &&
                                     tile[len - 3] == (uint8_t)x && tile[len - 2] == (uint8_t)(y >> 8) &&
                                     tile[len - 1] == (uint8_t)y;
                if (!shared && !tagged3 && !tagged5) {
                    printf("  FAIL: z%u/%u/%u gave the wrong tile\n", z, x, y);
                    failures++;
                }
                got++;
            }
    }
    printf("tiles checked: %d\n", got);
    printf("directory inflates: %ld (%.2f per tile), %ld compressed bytes unpacked\n", inflates,
           got ? (double)inflates / got : 0.0, inflatedBytes);

    // outside the archive
    uint64_t off = 0;
    uint32_t len = 0;
    check(a.find(a.maxZoom() + 1, 0, 0, &off, &len) == Status::NotFound, "zoom above the pack -> NotFound");
    check(a.find(2, 99, 99, &off, &len) == Status::NotFound, "x/y off the world -> NotFound");

    // a build with no inflate must say so rather than guess
    Archive bare;
    Inflate none{nullptr, nullptr};
    check(bare.open(src, none, dirBuf.data(), dirBuf.size()) == Status::NeedInflate, "no gunzip -> NeedInflate");

    // a buffer too small to unpack the root directory must be refused, not overrun
    Archive tight;
    std::vector<uint8_t> small(4096);
    const Status ts = tight.open(src, inf, small.data(), small.size());
    if (ts == Status::Ok) {
        const Status fs2 = tight.find(a.minZoom(), 0, 0, &off, &len);
        check(fs2 == Status::Ok || fs2 == Status::BadDirectory, "small buffer: works or refuses, never crashes");
    }

    printf(failures ? "FAILURES: %d\n" : "all good\n", failures);
    fclose(fs.f);
    return failures ? 1 : 0;
}
