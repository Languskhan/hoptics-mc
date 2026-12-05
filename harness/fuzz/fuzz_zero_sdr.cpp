// libFuzzer: the RTL-SDR waterfall (zero/hx_sdr): whatever bytes come down rtl_sdr's pipe, in any sizes, under
// ASan/UBSan, give finite lines. Run: bash harness/fuzz/run.sh [seconds]
#include "hx_sdr.h"
#include <cmath>
#include <cstdlib>
#include <stdint.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static hz::Sdr *s = [] {
        auto *x = new hz::Sdr;
        x->prepare(250000); // the lowest rate: an FFT on every block, so every byte counts
        x->onLine = [](const float *db, int n, float floor) {
            for (int i = 0; i < n; i++)
                if (!std::isfinite(db[i]))
                    abort();
            if (!std::isfinite(floor))
                abort();
        };
        return x;
    }();
    if (!size)
        return 0;
    const size_t step = 1 + data[0] * 37; // pieces of all sizes, as a pipe gives them
    for (size_t i = 1; i < size; i += step)
        s->feed(data + i, size - i < step ? size - i : step);
    return 0;
}
