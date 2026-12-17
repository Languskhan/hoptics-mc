// Fuzzes the site check analysis with arbitrary readings: any counts, any RSSI values, any float bits for the
// frequencies and steps (NaN, inf, denormals), and any output buffer size. Must never crash, read out of bounds,
// hit undefined behaviour or leave the text unterminated. Also the noise sampler and the 24-hour watch.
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
    in.hasAmp = r.get<uint8_t>() & 1;
    in.ampOff = r.get<int16_t>();
    in.ampOn = r.get<int16_t>();
    in.ampGain = r.get<float>();
    in.ampNf = r.get<float>();
    in.sweeps = r.get<int16_t>();
    const uint16_t outLen = r.get<uint16_t>() % 2100;
    // the noise sampler and the watch, with whatever readings and grid positions come in
    static NoiseSampler ns;
    for (int i = 0, k = r.get<uint8_t>(); i < k; i++)
        ns.add(r.get<float>());
    (void)ns.take(r.get<uint8_t>());
    const int wf = r.get<int16_t>(), we = r.get<int8_t>(), wn = r.get<int8_t>();
    int16_t wv[128];
    for (int i = 0; i < 128; i++)
        wv[i] = r.get<int16_t>();
    watchStart(r.get<uint32_t>());
    watchStore(wf, we, wv, wn < 0 ? 0 : wn);
    int first = 0;
    const int nc = watchNextChunk(first);
    if (nc < 1 || nc > WATCH_CHUNK || first < 0 || first + nc > GRID_POINTS)
        __builtin_trap();
    static int16_t lv[GRID_POINTS];
    if (watchLevels(lv, GRID_POINTS) != GRID_POINTS)
        __builtin_trap();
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
