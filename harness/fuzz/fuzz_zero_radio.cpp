// Fuzzes what Hoptics Radio reads from outside: the companion link's byte stream (hr::TcpInterface::feed), the
// simulation's datagrams (hr::SimRadio::decode) and the file names MeshCore asks the file layer for (hr::safePath).
// Checks, beyond "no crash": every whole frame is 1..MAX_FRAME_SIZE bytes, a decoded packet lies inside the datagram,
// and an accepted path always stays inside the data folder.
#include "hr_fs.h"
#include "hr_sim.h"
#include "hr_tcp.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    if (n == 0)
        return 0;
    const uint8_t which = d[0] % 3;
    d++;
    n--;
    if (which == 0) {
        hr::TcpInterface t;
        size_t at = 0;
        while (at < n) { // in chunks, as TCP delivers them
            size_t k = 1 + (d[at] % 97);
            if (k > n - at)
                k = n - at;
            if (!t.feed(d + at, k))
                break;
            at += k;
            while (!t.frames().empty()) {
                const auto &f = t.frames().front();
                assert(!f.empty() && f.size() <= MAX_FRAME_SIZE);
                t.frames().pop_front();
            }
        }
    } else if (which == 1) {
        uint32_t fk, bh;
        uint8_t sf;
        const uint8_t *p = nullptr;
        int len = 0;
        if (hr::SimRadio::decode(d, n, fk, bh, sf, p, len)) {
            assert(len > 0 && p >= d && p + len == d + n);
            auto again = hr::SimRadio::encode(fk, bh, sf, p, len);
            assert(again.size() == n && memcmp(again.data(), d, n) == 0);
        }
    } else {
        std::string s((const char *)d, n), out;
        const std::string root = "/var/lib/hoptics-radio";
        if (hr::safePath(root, s.c_str(), out)) {
            assert(out.compare(0, root.size(), root) == 0);
            assert(out.size() == root.size() || out[root.size()] == '/');
            assert(out.find("/../") == std::string::npos && out.find("/./") == std::string::npos);
            assert(out.size() < 3 || out.compare(out.size() - 3, 3, "/..") != 0);
            assert(out.find("//") == std::string::npos);
        }
    }
    return 0;
}
