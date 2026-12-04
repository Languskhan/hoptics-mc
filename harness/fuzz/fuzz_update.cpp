// libFuzzer: Check for updates' update-list reader and address check (hoptics/net/hx_update) on random input, under
// ASan/UBSan: what a broken or hostile web server could send. Run: bash harness/fuzz/run.sh [seconds]
#include "hx_update.h"
#include <stdint.h>
#include <string.h>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    hxupd::Manifest m;
    const char *err = nullptr;
    hxupd::parseManifest((const char *)data, size, m, err); // not NUL-terminated: must stay inside size
    std::string s((const char *)data, size);
    char h[64], p[200];
    hxupd::urlAllowed(s.c_str(), h, sizeof(h), p, sizeof(p));
    hxupd::channelOk(s.c_str());
    return 0;
}
