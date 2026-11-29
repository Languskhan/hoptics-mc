// Tests for hoptics/ui/hx_sitecheck: one made-up site per verdict, then readings no radio should give.
#include "hx_sitecheck.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

using namespace hxsite;

static int fails = 0;
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);                                                        \
            fails++;                                                                                                   \
        }                                                                                                              \
    } while (0)

// a day of noise floor readings around 'floor', a gain step, and a flat scan at 'band' with an optional peak
static Input site(int floor, int boosted, int saving, int band, float peakAt = 0, int peakDb = 0, int peakWidth = 1)
{
    Input in;
    in.freq = 910.525f;
    in.txPower = 22;
    in.nNoise = MAX_NOISE;
    for (int i = 0; i < MAX_NOISE; i++)
        in.noise[i] = (int16_t)(floor + (i % 3) - 1);
    in.hasGain = true;
    in.gainBoosted = (int16_t)boosted;
    in.gainSaving = (int16_t)saving;
    in.nScan = SCAN_POINTS;
    for (int i = 0; i < SCAN_POINTS; i++) {
        const float f = SCAN_START + SCAN_STEP * i;
        in.scan[i] = (int16_t)band;
        if (peakDb && std::fabs(f - peakAt) < peakWidth / 2.0f + 0.01f)
            in.scan[i] = (int16_t)(band + peakDb);
    }
    in.agcKnown = true;
    return in;
}

static void show(const char *name, const Result &r)
{
    char b[1200];
    describe(r, b, sizeof(b));
    printf("--- %s\n%s\n", name, b);
}

int main()
{
    { // quiet hilltop-free site: nothing to fix
        Result r = analyze(site(-117, -117, -115, -110));
        show("quiet", r);
        CHECK(r.verdict == Verdict::NoFilter);
        CHECK(r.level == Level::Quiet);
        CHECK(r.gain == Gain::ReceiverLimited);
        CHECK(r.confidence == Confidence::High);
        CHECK(r.samples == MAX_NOISE);
    }
    { // near a cell site: overloaded, strong signals at 885-894 (close to the band): a cavity
        Result r = analyze(site(-100, -100, -106, -105, 890, 30, 10));
        show("cell site, close", r);
        CHECK(r.verdict == Verdict::Cavity);
        CHECK(r.gain == Gain::Overload);
        CHECK(r.peakMhz >= 885 && r.peakMhz <= 895);
        CHECK(r.rejection == 40);
        CHECK(r.confidence == Confidence::High);
        const Filter *f[4];
        CHECK(matchFilters(r, f, 4) == 2); // both measured cavities pass 910.525 with 1 MHz to spare
        CHECK(r.suggestAgc);
    }
    { // the whole cellular downlink 869-894 MHz lit up: the top end sits next to the band, so a cavity, and the
      // peak reported is the one by the band edge, not the first equal one at 869
        Result r = analyze(site(-100, -100, -106, -105, 881.5f, 30, 26));
        show("cell band, wide", r);
        CHECK(r.verdict == Verdict::Cavity);
        CHECK(r.peakMhz >= 890 && r.peakMhz <= 895);
        CHECK(!r.peakIsolated);
    }
    { // strong signals far below the band (around 865): a whole-band board
        Result r = analyze(site(-104, -104, -108, -108, 865, 25, 8));
        show("far below", r);
        CHECK(r.verdict == Verdict::WideBand);
        const Filter *f[4];
        CHECK(matchFilters(r, f, 4) == 3);
    }
    { // one pager at 930: a notch
        Result r = analyze(site(-106, -106, -109, -110, 930, 35, 1));
        show("pager", r);
        CHECK(r.verdict == Verdict::Notch);
        CHECK(r.peakIsolated);
        CHECK(r.rejection == 50);
    }
    { // noisy, but nothing outside the band and no overload: in-band noise
        Result r = analyze(site(-98, -98, -98, -100));
        show("in-band noise", r);
        CHECK(r.verdict == Verdict::WontHelp);
        CHECK(r.gain == Gain::External);
    }
    { // nothing measured
        Input in;
        Result r = analyze(in);
        show("empty", r);
        CHECK(r.verdict == Verdict::NeedData);
        CHECK(r.confidence == Confidence::Low);
    }
    { // no gain step (an LR1110 radio): at most medium confidence
        Input in = site(-117, 0, 0, -110);
        in.hasGain = false;
        Result r = analyze(in);
        CHECK(r.verdict == Verdict::NoFilter);
        CHECK(r.confidence == Confidence::Medium);
    }
    { // a channel the measured cavities don't pass: none suggested, the text says to ask for one
        Input in = site(-100, -100, -106, -105, 890, 30, 10);
        in.freq = 927.875f;
        Result r = analyze(in);
        const Filter *f[4];
        CHECK(r.verdict == Verdict::Cavity);
        CHECK(matchFilters(r, f, 4) == 0);
        char b[1200];
        describe(r, b, sizeof(b));
        CHECK(strstr(b, "927.875") != nullptr);
    }
    { // power rating: a 1 W radio needs 2 W
        Input in = site(-100, -100, -106, -105, 890, 30, 10);
        in.txPower = 30;
        CHECK(analyze(in).ratingW == 2.0f);
        in.txPower = 22;
        CHECK(analyze(in).ratingW == 1.0f);
    }

    // ---- readings no radio should give
    {
        Input in = site(-100, -100, -106, -105, 890, 30, 10);
        in.nNoise = 1 << 30;
        in.nScan = -5;
        in.freq = std::numeric_limits<float>::quiet_NaN();
        Result r = analyze(in);
        CHECK(!r.scanned);
        CHECK(r.tuneMhz == 0);
        const Filter *f[4];
        CHECK(matchFilters(r, f, 4) == 0);
        CHECK(matchFilters(r, nullptr, 4) == 0);
        CHECK(matchFilters(r, f, -1) == 0);
    }
    {
        Input in = site(-100, -100, -106, -105);
        in.nScan = 1 << 20;
        in.scanStep = std::numeric_limits<float>::infinity();
        CHECK(!analyze(in).scanned);
        in.scanStep = 0;
        CHECK(!analyze(in).scanned);
        in.scanStep = -1;
        CHECK(!analyze(in).scanned);
        in.scanStep = 1;
        in.scanStart = std::numeric_limits<float>::quiet_NaN();
        CHECK(!analyze(in).scanned);
    }
    { // extreme values: every reading the int16 can hold
        Input in;
        in.nNoise = MAX_NOISE;
        in.nScan = MAX_SCAN;
        for (int i = 0; i < MAX_NOISE; i++)
            in.noise[i] = (int16_t)(i % 2 ? 32767 : -32768);
        for (int i = 0; i < MAX_SCAN; i++)
            in.scan[i] = (int16_t)(i % 2 ? 32767 : -32768);
        in.hasGain = true;
        in.gainBoosted = -32768;
        in.gainSaving = 32767;
        in.txPower = 127;
        in.freq = 1e30f;
        Result r = analyze(in);
        CHECK(r.samples == 0);
        CHECK(r.gain == Gain::Unknown);
        char b[600];
        describe(r, b, sizeof(b));
        CHECK(strlen(b) < sizeof(b));
        in.txPower = -128;
        CHECK(analyze(in).ratingW == 1.0f);
    }
    { // describe() into tiny buffers: always terminated, never past the end
        Result r = analyze(site(-100, -100, -106, -105, 890, 30, 10));
        for (size_t n = 0; n < 64; n++) {
            char *b = (char *)malloc(n ? n : 1);
            describe(r, n ? b : nullptr, n);
            if (n)
                CHECK(strlen(b) < n);
            free(b);
        }
    }

    printf(fails ? "%d FAILED\n" : "site check: all passed\n", fails);
    return fails ? 1 : 0;
}
