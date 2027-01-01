// hoptics/hal/hx_nmea.h: what real receivers send gets through whole, and nothing malformed does.
#include "hx_nmea.h"
#include "hx_gpsspeed.h"
#include <stdio.h>
#include <string>

static int fails = 0, checks = 0;
static std::string cs(const std::string &b)
{
    uint8_t x = 0;
    for (char c : b)
        x ^= (uint8_t)c;
    char t[4];
    snprintf(t, sizeof(t), "*%02X", x);
    return "$" + b + t;
}
static bool through(const std::string &raw)
{
    hxnmea::Gate g;
    bool good = false;
    for (char c : raw + "\r\n")
        good |= g.feed(c) == hxnmea::Gate::Good && raw == g.line();
    return good;
}
static void want(bool ok, const std::string &body)
{
    checks++;
    if (through(cs(body)) != ok)
        fails++, printf("FAIL (%s expected): %s\n", ok ? "accept" : "reject", body.c_str());
}
static void check(bool c, const char *what)
{
    checks++;
    if (!c)
        fails++, printf("FAIL: %s\n", what);
}

int main()
{
    // no fix yet, then a fix: two and three decimals of a second, 12 to 14 RMC fields, other sentences
    want(true, "GNGGA,,,,,,0,00,25.5,,,,,,");
    want(true, "GNRMC,,V,,,,,,,,,,N,V");
    want(true, "GPRMC,235947.000,V,,,,,,,060180,,,N");
    want(true, "GNGGA,120000.00,3840.12345,N,12115.67890,W,1,08,1.02,50.0,M,-28.1,M,,");
    want(true, "GNGGA,120000.000,3840.1234,N,12115.6789,W,2,24,0.55,-12.3,M,-28.1,M,1.0,0000");
    want(true, "GPRMC,120000.00,A,3840.0000,N,12115.0000,W,0.1,20.0,281226,,");
    want(true, "GNRMC,120000.000,A,3340.0000,S,15115.0000,E,0.00,359.99,281226,,,A");
    want(true, "GNRMC,120000.00,A,3840.0000,N,12115.0000,W,0.1,,281226,,,A,V");
    want(true, "GNGSA,A,3,01,02,03,,,,,,,,,,1.5,1.0,1.1,1");
    want(true, "GPGSV,1,1,00");
    want(true, "GPTXT,01,01,02,ANTENNA OPEN");
    // the edges of the globe
    want(true, "GPGGA,120000.00,9000.0000,S,18000.0000,E,1,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,9000.0001,N,12115.0000,W,1,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,3840.0000,N,18000.0001,W,1,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,9959.9999,N,12115.0000,W,1,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,3840.0000,N,99959.9999,W,1,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,3860.0000,N,12115.0000,W,1,08,1.0,50.0,M,0.0,M,,");
    // malformed fields
    want(false, "GPGGA,120000.00,zz40.0000,N,12115.0000,W,1,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,384.0000,N,12115.0000,W,1,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,3840.000000000,N,12115.0000,W,1,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,3840.0000,,12115.0000,W,1,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,3840.0000,E,12115.0000,W,1,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,,,,,1,08,1.0,50.0,M,0.0,M,,"); // a fix with no position
    want(false, "GPGGA,120000.00,3840.0000,N,12115.0000,W,,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,3840.0000,N,12115.0000,W,1,99,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000.00,3840.0000,N,12115.0000,W,1,99999999999,1.0,50.0,M,0,M,,");
    want(false, "GPGGA,120000.00,3840.0000,N,12115.0000,W,1,08,1.0,9999999999.0,M,0,M,,");
    want(false, "GPGGA,120000.00,3840.0000,N,12115.0000,W,1,08,1.0,-,M,0.0,M,,");
    want(false, "GPGGA,250000.00,3840.0000,N,12115.0000,W,1,08,1.0,50.0,M,0.0,M,,");
    want(false, "GPGGA,120000,3840.0000,N,12115.0000,W,1,08,1.0,50.0,M,0.0,M,,"); // MicroNMEA would misread this one
    want(false, "GPRMC,120000.00,A,3840.0000,N,12115.0000,W,0.1,20.0,321326,,,A");
    want(false, "GPRMC,120000.00,X,3840.0000,N,12115.0000,W,0.1,20.0,281226,,,A");
    // too few and too many fields
    want(false, "GPRMC,120000.00,A");
    want(false, "GPRMC,120000.00,A,3840.0000,N");
    want(false, "GPGGA,120000.00,3840.0000,N,12115.0000,W,1,08,1.0,50.0");
    want(false, "GPRMC,120000.00,A,3840.0000,N,12115.0000,W,0.1,20.0,281226,,,A,V,,");
    want(false, "GPGSV" + std::string(40, ','));
    // sentence IDs
    want(false, "ABCDEFGHIJ,1,2");
    want(false, "GGA,1,2,3,4");
    want(false, "gpgga,1,2,3,4");
    want(false, "PUBX,00,081350.00");
    want(false, "GPGSV");
    // bytes that aren't text, a wrong, missing or lower-case checksum, junk after it
    want(false, "GPGSV,1,\x80,00");
    want(false, "GPGSV,1,$,00");
    check(!through("$GPGSV,1,1,00*00"), "wrong checksum");
    check(!through("$GPGSV,1,1,00"), "no checksum");
    check(!through(cs("GPGSV,1,1,00") + "0"), "junk after the checksum");
    check(!through(cs("GPGSV,1,1,00").substr(1)), "no $");
    // length: 99 characters is the most
    const std::string pad = "GPTXT," + std::string(89, 'A');
    check(cs(pad).size() == 99 && through(cs(pad)), "99 characters");
    check(!through(cs(pad + "A")), "100 characters");
    { // an endless line doesn't stop the next good one, and a NUL ends a line
        hxnmea::Gate g;
        for (int i = 0; i < 100000; i++)
            check(g.feed('$') == hxnmea::Gate::More, "still collecting");
        check(g.feed('\n') == hxnmea::Gate::Bad, "endless line dropped");
        bool good = false;
        for (char c : cs("GPGSV,1,1,00") + std::string(1, '\0'))
            good |= g.feed(c) == hxnmea::Gate::Good;
        check(good, "the next line is read");
        check(g.feed('\r') == hxnmea::Gate::More && g.feed('\n') == hxnmea::Gate::More, "empty lines are nothing");
    }
    { // the speed: a ThinkNode M9 (115200) sends a bad stretch while it starts, then reads fine
        HxGpsSpeed g(115200);
        check(!g.judge(0, 500) && !g.judge(6, 246) && !g.judge(0, 500) && g.cur == 115200, "one bad stretch changes nothing");
        check(!g.judge(0, 20) && !g.judge(0, 0) && g.cur == 115200, "a quiet GPS changes nothing");
    }
    for (uint32_t board : {9600u, 38400u, 115200u}) // whatever the GPS talks at is found, from any speed, and kept
        for (uint32_t gps : {9600u, 38400u, 115200u, 57600u, 19200u}) {
            HxGpsSpeed g(board);
            int n = 0;
            for (; n < 20 && !(g.cur == gps && !g.searching && n); n++)
                g.judge(g.cur == gps ? 6 : 0, g.cur < gps ? 21 : 600); // too low a speed: only a few bytes
            if (board >= gps)
                check(g.cur == gps && n < 10, "the GPS's speed is found");
            g = HxGpsSpeed(board);
            g.judge(0, 600), g.judge(0, 600); // a false alarm
            check(g.searching && g.cur != board, "two bad stretches start a search");
            for (n = 0; n < 20 && g.searching; n++)
                g.judge(g.cur == gps ? 6 : 0, g.cur < gps ? 21 : 600);
            check(g.cur == gps && n < 8, "a search ends at the GPS's speed");
            check(!g.judge(0, 600) && !g.judge(6, 246) && g.cur == gps, "and stays there");
        }
    printf("nmea_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
