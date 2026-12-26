// libFuzzer: the live feed's message parser and server-address splitter (hoptics/net/hx_feed), on random input under
// ASan/UBSan. A feed message comes from a server on the internet. Run: bash harness/fuzz/run.sh [seconds]
#include "hx_feed.h"
#include "hx_region.h"
#include <stdint.h>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    hxfeed::Item it;
    hxfeed::parse((const char *)data, size, it); // not NUL-terminated: the parser must keep to the length
    std::string s((const char *)data, size);
    bool tls;
    char host[64], path[64];
    uint16_t port;
    hxfeed::splitUrl(s.c_str(), tls, host, sizeof(host), port, path, sizeof(path));
    uint8_t keys[2][hxregion::KEY_LEN]; // the observer list, and a typed region
    hxregion::Scan scan("SMF,RNO", keys, 2);
    for (size_t i = 0; i < size && scan.feed((char)data[i]); i++) {
    }
    char r[hxregion::TEXT_MAX], again[hxregion::TEXT_MAX];
    if (scan.count() > 2 || (hxregion::clean(s.c_str(), r) && (!hxregion::clean(r, again) || s.find('"') < strlen(s.c_str()))))
        __builtin_trap();
    hxfeed::listPath(s.c_str(), path, sizeof(path));
    return 0;
}
