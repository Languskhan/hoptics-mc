// Fuzzes the PMTiles reader with damaged archives: the file on the card is hostile input, so no mutation of it
// may read out of bounds, loop forever, or crash — it must come back as a Status. Build with ASan + UBSan.
// Also runs as a libFuzzer target when built with clang -fsanitize=fuzzer.
#include "../../hoptics/ui/map/hx_pmtiles.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "../../hoptics/ui/map/hx_gunzip.h"

using namespace hoptics::pmt;

namespace
{
struct MemSrc {
    const uint8_t *p;
    size_t n;
};

bool memRead(void *ctx, uint64_t off, uint8_t *dst, size_t n)
{
    MemSrc *s = (MemSrc *)ctx;
    if (n > s->n || off > s->n - n)
        return false;
    memcpy(dst, s->p + off, n);
    return true;
}

bool gunzip(void *, const uint8_t *in, size_t inLen, uint8_t *out, size_t *outLen)
{
    return hoptics::gunzip(in, inLen, out, outLen);
}

// One pass: open the bytes as an archive and ask it for a spread of tiles. Only Status values may come back.
void run(const uint8_t *data, size_t len)
{
    MemSrc ms{data, len};
    Source src{memRead, &ms, len};
    Inflate inf{gunzip, nullptr};
    static uint8_t dirBuf[64 * 1024];
    Archive a;
    if (a.open(src, inf, dirBuf, sizeof dirBuf) != Status::Ok)
        return;
    for (uint8_t z = 0; z <= 9; z++) {
        const uint32_t n = z < 4 ? (1u << z) : 4;
        for (uint32_t x = 0; x < n; x++)
            for (uint32_t y = 0; y < n; y++) {
                uint64_t off = 0;
                uint32_t tl = 0;
                const Status s = a.find(z, x, y, &off, &tl);
                if (s == Status::Ok) {
                    // the reader promised these bytes are inside the file: hold it to that
                    if (tl == 0 || tl > kMaxTileBytes || off > len || off + tl > len) {
                        fprintf(stderr, "BUG: find() returned bytes outside the file: off=%llu len=%u file=%zu\n",
                                (unsigned long long)off, tl, len);
                        abort();
                    }
                }
            }
    }
}
} // namespace

#ifdef FUZZ_LIBFUZZER
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    run(data, size);
    return 0;
}
#else
namespace
{
uint32_t rnd(uint32_t *s)
{
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    return *s;
}
} // namespace

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "big.pmtiles";
    const long iters = argc > 2 ? atol(argv[2]) : 20000;
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("cannot open %s\n", path);
        return 2;
    }
    fseek(f, 0, SEEK_END);
    std::vector<uint8_t> seed(ftell(f));
    fseek(f, 0, SEEK_SET);
    if (fread(seed.data(), 1, seed.size(), f) != seed.size())
        return 2;
    fclose(f);
    // the header and both directory sections are where damage matters; keep mutations near them and cap the copy
    // so each pass is quick
    const size_t keep = seed.size() < 400000 ? seed.size() : 400000;

    uint32_t s = 0x9e3779b9;
    std::vector<uint8_t> buf;
    for (long i = 0; i < iters; i++) {
        buf.assign(seed.begin(), seed.begin() + keep);
        const int kind = rnd(&s) % 4;
        if (kind == 0) { // flip a few bytes anywhere in the header or directories
            const int flips = 1 + rnd(&s) % 6;
            for (int k = 0; k < flips; k++)
                buf[rnd(&s) % (buf.size() < 200000 ? buf.size() : 200000)] ^= (uint8_t)(1u << (rnd(&s) % 8));
        } else if (kind == 1) { // cut it short
            buf.resize(1 + rnd(&s) % buf.size());
        } else if (kind == 2) { // tamper with a header length or offset field
            const size_t at = 8 + 8 * (rnd(&s) % 12);
            for (int k = 0; k < 8; k++)
                buf[at + k] = (uint8_t)rnd(&s);
        } else { // scribble over a stretch of the directory section
            const size_t at = 127 + rnd(&s) % 4096;
            const size_t n = 1 + rnd(&s) % 512;
            for (size_t k = 0; k < n && at + k < buf.size(); k++)
                buf[at + k] = (uint8_t)rnd(&s);
        }
        run(buf.data(), buf.size());
        if ((i + 1) % 5000 == 0)
            printf("  %ld passes\n", i + 1);
    }
    printf("fuzz: %ld passes, no crash and nothing out of bounds\n", iters);
    return 0;
}
#endif
