// The card's retries (hoptics/hal/hx_sdretry.h) on a PC: harness/card/run.sh
#include "../../hoptics/hal/hx_sdretry.h"
#include <stdio.h>
static int bad = 0, n = 0;
#define OK(c) (n++, (c) ? 0 : (bad++, printf("FAIL line %d: %s\n", __LINE__, #c)))
struct Run {
    int got, ops, settles;
};
static Run run(int failFirst, uint32_t opMs, uint32_t start)
{
    uint32_t t = start;
    Run r{0, 0, 0};
    r.got = hxsd::tryAgain([&] { t += opMs; return ++r.ops > failFirst; }, [&] { r.settles++; t += 5; }, [&] { return t; });
    return r;
}
int main()
{
    Run r = run(0, 20, 0);
    OK(r.got == 1 && r.ops == 1 && r.settles == 0); // a good card: nothing extra
    r = run(1, 20, 0);
    OK(r.got == 2 && r.ops == 2 && r.settles == 1);
    r = run(4, 20, 0);
    OK(r.got == 5 && r.settles == 4);
    r = run(100, 20, 0);
    OK(r.got == 0 && r.ops == hxsd::TRIES && r.settles == hxsd::TRIES - 1); // gives up
    r = run(100, 500, 0);
    OK(r.got == 0 && r.ops == 1 && r.settles == 0); // no card: one slow time-out, as before
    r = run(2, 20, 0xFFFFFFF0u);
    OK(r.got == 3); // the millisecond clock wraps part way
    printf("card_test: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
