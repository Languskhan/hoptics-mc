// Fuzzes the site check analysis with arbitrary readings: any counts, any RSSI values, any float bits for the
// frequencies and steps (NaN, inf, denormals), and any output buffer size. Must never crash, read out of bounds,
// hit undefined behaviour or leave the text unterminated.
#include "hx_sitecheck.h"
#include <cstdint>
#include <cstring>

using namespace hxsite;

namespace {
struct Reader {
    const uint8_t *p;
    size_t n;
    template <typename T> T get()
    {
        T v;
        memset(&v, 0, sizeof v);
        const size_t k = n < sizeof v ? n : sizeof v;
        memcpy(&v, p, k);
        p += k, n -= k;
        return v;
    }
};
} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    Reader r{data, size};
    static Input in;
    in = Input();
    in.nNoise = r.get<int>();
    in.hasGain = r.get<uint8_t>() & 1;
    in.gainBoosted = r.get<int16_t>();
    in.gainSaving = r.get<int16_t>();
    in.nScan = r.get<int>();
    in.scanStart = r.get<float>();
    in.scanStep = r.get<float>();
    in.freq = r.get<float>();
    in.txPower = r.get<int8_t>();
    in.agcKnown = r.get<uint8_t>() & 1;
    in.agcSecs = r.get<uint16_t>();
    in.bw = r.get<float>();
    in.txOutTenths = r.get<int16_t>();
    in.lnaDb = r.get<float>();
    in.lnaNf = r.get<float>();
    const uint16_t outLen = r.get<uint16_t>() % 1600;
    for (int i = 0; i < MAX_NOISE; i++)
        in.noise[i] = r.get<int16_t>();
    for (int i = 0; i < MAX_SCAN; i++)
        in.scan[i] = r.get<int16_t>();

    const Result res = analyze(in);
    const Filter *f[8];
    (void)matchFilters(res, f, 8);
    (void)headline(res.verdict);
    (void)confidenceName(res.confidence);

    char a[22], b[22], rows[8][22];
    brief(res, a, b);
    report().r = res;
    oledRows(rows);
    for (int i = 0; i < 8; i++)
        if (!memchr(rows[i], 0, 22))
            __builtin_trap();
    char *out = outLen ? new char[outLen] : nullptr;
    describe(res, out, outLen);
    if (out) {
        if (!memchr(out, 0, outLen))
            __builtin_trap(); // must always be terminated inside the buffer
        delete[] out;
    }
    return 0;
}
