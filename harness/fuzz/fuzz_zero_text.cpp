// libFuzzer: the Zero's text parsers (zero/hx_gps, zero/zero_text, zero/hx_link safeText): GPS NMEA lines, QR codes
// the camera reads (meshcore:// links) and lines from the alerts helper, under ASan/UBSan. A QR code can be shown by
// anyone, and the GPS and alert sources are outside input too. Run: bash harness/fuzz/run.sh [seconds]
#include "hx_gps.h"
#include "hx_link.h"
#include "zero_text.h"
#include <stdint.h>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static hz::Gps gps(""); // line() only parses; nothing is opened
    const std::string all((const char *)data, size);
    size_t i = 0;
    while (i <= all.size()) {
        size_t e = all.find('\n', i);
        if (e == std::string::npos)
            e = all.size();
        const std::string line = all.substr(i, e - i);
        gps.line(line.data(), line.size(), (uint32_t)i);
        std::string kind, name, hex, id, text;
        int type;
        hz::parseMeshcoreUri(line, kind, name, hex, type);
        hz::alertLine(line, id, text);
        i = e + 1;
    }
    uint8_t key[32];
    hz::fromHex(all, key, sizeof(key));
    hz::urlDecode(all);
    hz::clean(all, 255);
    char out[64];
    hz::safeText(out, sizeof(out), data, size);
    return 0;
}
