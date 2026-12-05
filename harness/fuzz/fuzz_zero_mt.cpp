// libFuzzer: what a Meshtastic radio sends the Zero over USB or TCP (zero/hx_mt, zero/zero_model): the 0x94 0xC3
// framing, the protobuf reader and the model's handling of packets and node info, under ASan/UBSan. Packets reach
// the radio from anyone in range (or over MQTT). Run: bash harness/fuzz/run.sh [seconds]
#include "hx_mt.h"
#include "zero_model.h"
#include <stdint.h>
#include <stdlib.h>

static hz::ZeroModel &model()
{
    static hz::ZeroModel *m = [] {
        auto *z = new hz::ZeroModel(getenv("HZ_FUZZ_DIR") ? getenv("HZ_FUZZ_DIR") : "/tmp/hz-fuzz");
        z->setPacketLog(false);
        z->addLink("mt0", "mt-serial:/dev/null"); // never polled, so never opened
        return z;
    }();
    return *m;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    // the decoders on their own, on the raw bytes
    hz::MtPacket p;
    hz::mtDecodePacket(data, size, p);
    hz::MtNodeInfo ni;
    hz::mtDecodeNodeInfo(data, size, ni);
    int32_t lat, lon;
    hz::mtDecodePosition(data, size, lat, lon);
    // the stream as the radio sends it, in its own framing (the fuzzer finds the 0x94 0xC3 header)
    model().injectMt(0, data, size);
    return 0;
}
