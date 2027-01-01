// Which speed the GPS talks at. Some boards come with either of two GPS chips (T-Deck Plus: u-blox at 38400 or Quectel
// L76K at 9600), so when nothing it sends can be read, the other speeds are tried until one can. Plain C++ (tested on a
// PC in harness/nmea).
#pragma once
#include <stdint.h>

struct HxGpsSpeed {
    uint32_t cur;           // the speed in use
    bool searching = false; // changed, and nothing understood yet
    uint8_t tries = 0, garbled = 0;

    explicit HxGpsSpeed(uint32_t speed) : cur(speed) {}

    // what came in over the last 3 s: good sentences and bytes. Returns the speed to change to, 0 to stay
    uint32_t judge(uint32_t ok, uint32_t bytes)
    {
        if (ok) {
            garbled = 0;
            if (ok >= 3) // one or two can come through by chance
                searching = false;
            return 0;
        }
        // at too low a speed only a few bytes arrive, so a search never waits for more. Otherwise little is just a quiet
        // GPS, and one bad stretch is what some send while they start (ThinkNode M9): it takes two
        if (!searching && (bytes < 300 || ++garbled < 2))
            return 0;
        static const uint32_t speeds[] = {9600, 38400, 115200, 57600, 19200}; // an L76K's default depends on its firmware
        const uint8_t count = sizeof(speeds) / sizeof(speeds[0]);
        uint32_t next = speeds[tries++ % count];
        if (next == cur)
            next = speeds[tries++ % count];
        searching = true;
        garbled = 0;
        return cur = next;
    }
};
