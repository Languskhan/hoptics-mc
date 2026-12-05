// libFuzzer: what the Zero's MeshCore radios send (zero/hx_link, zero/zero_model): the companion framer, the packet
// decoder and the model's handling of every frame, on random input under ASan/UBSan. The bytes come from a radio, so
// from anyone in range. One model lives across runs, so a long stream of frames builds up state the way a radio does.
// Run: bash harness/fuzz/run.sh [seconds]
#include "hx_link.h"
#include "zero_model.h"
#include <stdint.h>
#include <stdlib.h>

static hz::ZeroModel &model()
{
    static hz::ZeroModel *m = [] {
        auto *z = new hz::ZeroModel(getenv("HZ_FUZZ_DIR") ? getenv("HZ_FUZZ_DIR") : "/tmp/hz-fuzz");
        z->setPacketLog(false);
        z->addLink("cap", "tcp:127.0.0.1:9"); // never polled, so never dialled
        return z;
    }();
    return *m;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1)
        return 0;
    hz::ZeroModel &m = model();
    // the first byte picks how the stream is cut, the way TCP splits it
    const size_t step = 1 + data[0] % 64;
    hz::Framer f('>');
    for (size_t i = 1; i < size; i += step) {
        const size_t n = size - i < step ? size - i : step;
        f.feed(data + i, n, [&](const uint8_t *p, size_t len) {
            hx::Packet pk;
            hz::decodePacket(p, len, pk);
            m.injectFrame(0, p, len);
        });
    }
    // and the whole input as one frame body, framed or not
    hx::Packet pk;
    hz::decodePacket(data + 1, size - 1, pk);
    m.injectFrame(0, data + 1, size - 1);
    return 0;
}
