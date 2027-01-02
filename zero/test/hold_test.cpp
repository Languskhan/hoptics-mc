// ESC held for 3 seconds closes Hoptics; a tap, a let go or another key doesn't (zero_hold.h). MIT licence.
#include "../zero_hold.h"
#include <cstdio>
#include <initializer_list>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL hold_test:%d %s\n", __LINE__, #c); } } while (0)
int main()
{
    for (uint32_t t0 : {5000u, 0xFFFFFA00u}) { // the clock going round doesn't matter
        hz::EscHold h;
        CHECK(!h.close(t0) && !h.hint(t0));
        h.down(t0);
        CHECK(!h.hint(t0 + 999) && !h.close(t0 + 999));
        for (uint32_t t = 300; t < 2900; t += 33) h.down(t0 + t); // the key repeating doesn't start it again
        CHECK(h.hint(t0 + 1000) && !h.hint(t0 + 1100)); // said once
        CHECK(!h.close(t0 + 2999) && h.close(t0 + 3000));
        h.up();
        CHECK(!h.close(t0 + 9000) && !h.hint(t0 + 9000));
        for (uint32_t t = 0; t < 9000; t += 400) { // taps, for as long as you like
            h.down(t0 + t);
            CHECK(!h.close(t0 + t + 200) && !h.hint(t0 + t + 200));
            h.up();
        }
    }
    printf(fails ? "hold tests: %d FAILED\n" : "hold tests: ok\n", fails);
    return fails != 0;
}
