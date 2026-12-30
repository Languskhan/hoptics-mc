// Hoptics Zero: who the phone-app relay lets in, and that a web page's request never becomes a radio command.
// Build and run with test/run_parse.sh (ASan/UBSan). MIT licence, see LICENSE.
#include "hx_link.h"
#include "zero_appgate.h"
#include <cstdio>
#include <random>

using namespace hz;

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main()
{
    using G = AppGate;
    const uint32_t A = 0x0A000005, B = 0xC0A80107, LO = 0x7F000001;
    { // speaks like the app, or is dropped without a question
        G g;
        CHECK(g.look(A, -1, 0, 1) == G::WAIT && !g.asking());
        CHECK(g.look(A, -1, G::kSpeakMs, 1) == G::DROP && !g.asking());
        for (int c = 0; c < 256; c++)
            if (c != '<')
                CHECK(g.look(A, c, 0, 1) == G::DROP && g.look(LO, c, 0, 1) == G::DROP && !g.asking());
        CHECK(g.look(LO, '<', 0, 1) == G::OPEN);
    }
    { // a new address is asked about once, and only the address that was shown is answered
        G g;
        CHECK(g.look(A, '<', 0, 1000) == G::WAIT && g.asking() == A);
        CHECK(g.look(B, '<', 0, 1001) == G::WAIT && g.asking() == A);
        CHECK(!g.answer(B, true) && !g.answer(0, true) && g.look(B, '<', 5, 1002) == G::WAIT);
        CHECK(g.answer(A, true) && !g.answer(A, true));
        CHECK(g.look(A, '<', 9, 1003) == G::OPEN && g.look(A, 'P', 9, 1003) == G::DROP);
        CHECK(g.look(B, '<', 9, 1004) == G::WAIT && g.asking() == B && g.answer(B, false));
        CHECK(g.look(B, '<', 0, 1005) == G::DROP && !g.asking());
        G again; // kept over a restart: the yes, not the no
        again.load(g.save());
        CHECK(g.save() == "10.0.0.5\n" && again.look(A, '<', 0, 1) == G::OPEN && again.look(B, '<', 0, 1) == G::WAIT);
    }
    { // no answer is not a yes, also as the clock wraps
        G g;
        const uint32_t t = 0xFFFFFF00u;
        CHECK(g.look(A, '<', 0, t) == G::WAIT && g.look(A, '<', G::kAskMs - 1, t + G::kAskMs - 1) == G::WAIT);
        CHECK(g.look(A, '<', G::kAskMs, t + G::kAskMs) == G::DROP && !g.asking() && !g.answer(A, true));
    }
    { // the file: only whole home-network addresses count
        G g;
        g.load("8.8.8.8\n10.0.0.5\n10.0.0.5\n10.0.0\n10.0.0.256\n10.0.0.5.1\n10..0.5\n 10.0.0.6\n10.0.0.7x\n4294967306.0.0.1\n\n192.168.1.7");
        CHECK(g.save() == "10.0.0.5\n192.168.1.7\n");
        std::string many;
        for (int i = 0; i < 200; i++)
            many += "10.0.1." + std::to_string(i) + "\n";
        g.load(many);
        const std::string s = g.save();
        CHECK((size_t)std::count(s.begin(), s.end(), '\n') == G::kAllowed);
        CHECK(g.look(A, '<', 0, 1) == G::WAIT && g.answer(A, true)); // full: the oldest makes room
        const std::string s2 = g.save();
        CHECK((size_t)std::count(s2.begin(), s2.end(), '\n') == G::kAllowed && g.look(A, '<', 0, 2) == G::OPEN);
        std::mt19937 rng(7);
        for (int k = 0; k < 20000; k++) {
            std::string j;
            for (int n = (int)(rng() % 40); n > 0; n--)
                j += "0123456789..\n\n\xff\0 "[rng() % 17];
            g.load(j), checks++;
        }
    }
    { // the app's stream: whole frames only. A radio's serial port may still have junk between frames
        const uint8_t cmd[] = {3, 0, 0, 'h', 'i'};
        const std::vector<uint8_t> ok = Framer::wrap(cmd, sizeof(cmd));
        const std::string head = "POST / HTTP/1.1\r\nHost: 10.0.0.69:5001\r\nContent-Type: text/plain\r\n\r\n";
        std::vector<uint8_t> web(head.begin(), head.end());
        web.insert(web.end(), ok.begin(), ok.end());
        int got = 0;
        auto count = [&](const uint8_t *, size_t) { got++; };
        Framer strict('<', true), loose('<');
        strict.feed(web.data(), web.size(), count);
        CHECK(got == 0 && strict.bad());
        strict.feed(ok.data(), ok.size(), count);
        CHECK(got == 0 && strict.bad()); // it stays shut
        strict.reset();
        for (uint8_t b : ok) // a byte at a time
            strict.feed(&b, 1, count);
        CHECK(got == 1 && !strict.bad());
        std::vector<uint8_t> two = ok;
        two.insert(two.end(), ok.begin(), ok.end());
        strict.feed(two.data(), two.size(), count);
        CHECK(got == 3 && !strict.bad());
        for (const std::vector<uint8_t> &x : {std::vector<uint8_t>{'<', 0, 0}, std::vector<uint8_t>{'<', 0, 1}, std::vector<uint8_t>{'<', 255, 255}, std::vector<uint8_t>{'x'}}) {
            strict.reset();
            strict.feed(x.data(), x.size(), count);
            CHECK(got == 3 && strict.bad());
        }
        loose.feed(web.data(), web.size(), count);
        CHECK(got == 4 && !loose.bad());
    }
    printf("appgate_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
