// Reach's lookups through the feed's task: look_test URL feed|off [n]
#include "hx_feed.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <unistd.h>
static void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static void show(const char *who, hxfeed::Who w, uint32_t id)
{
    char *b, e[64] = "";
    size_t n;
    int r = 0;
    for (int i = 0; i < 80 && !(r = hxfeed::take(w, id, &b, &n, e, sizeof(e))); i++)
        nap(50);
    unsigned long sum = 0;
    for (size_t i = 0; r > 0 && i < n; i++)
        sum = sum * 31 + (unsigned char)b[i];
    printf("%s %d len=%zu nul=%d head=%.12s sum=%lx err='%s'\n", who, r, n, r > 0 ? b[n] == 0 : -1, r > 0 ? b : "", sum & 0xffffffff, e);
    free(b);
    printf("%s again %d\n", who, hxfeed::take(w, id, &b, &n, e, sizeof(e))); // handed over once only
}
int main(int, char **a)
{
    if (!strcmp(a[2], "feed")) {
        hxfeed::start(a[1], "HopticsMC/test");
        for (int i = 0; i < 40 && hxfeed::state() != hxfeed::State::LIVE; i++)
            nap(50);
        printf("LIVE %d\n", hxfeed::state() == hxfeed::State::LIVE);
    }
    const char *bad[] = {"", "/ws", "http://x/api/", nullptr};
    for (const char *p : bad)
        printf("BAD %u\n", hxfeed::ask(hxfeed::PAGE, a[1], p));
    const uint32_t id = hxfeed::ask(hxfeed::PAGE, a[1], "/api/traces/8f31c02a77de41b9"), two = hxfeed::ask(hxfeed::PAGE, a[1], "/api/observers"),
                   scr = hxfeed::ask(hxfeed::SCREEN, a[1], "/api/observers");
    printf("ASKED %d SECOND %u SCREEN %d\n", id != 0, two, scr != 0 && scr != id);
    show("PAGE", hxfeed::PAGE, id);
    show("SCREEN", hxfeed::SCREEN, scr);
    printf("STATE %d err='%s'\n", (int)hxfeed::state(), hxfeed::lastError());
    fflush(stdout);
    _exit(0);
}
