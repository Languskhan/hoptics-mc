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

// peaks are given in dB over the scan's flat level: -105 + 60 is -45 dBm in each slice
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
        Result r = analyze(site(-100, -100, -106, -105, 890, 60, 10));
        show("cell site, close", r);
        CHECK(r.verdict == Verdict::Cavity);
        CHECK(r.gain == Gain::Overload);
        CHECK(r.peakMhz >= 885 && r.peakMhz <= 895);
        CHECK(r.rejection == 30); // about -32 dBm in all, down to -60
        CHECK(r.confidence == Confidence::High);
        const Filter *f[4];
        CHECK(matchFilters(r, f, 4) == 2); // both measured cavities pass 910.525 with 1 MHz to spare
        CHECK(r.suggestAgc);
    }
    { // the whole cellular downlink 869-894 MHz lit up: the top end sits next to the band, so a cavity, and the
      // peak reported is the one by the band edge, not the first equal one at 869
        Result r = analyze(site(-100, -100, -106, -105, 881.5f, 60, 26));
        show("cell band, wide", r);
        CHECK(r.verdict == Verdict::Cavity);
        CHECK(r.peakMhz >= 890 && r.peakMhz <= 895);
        CHECK(!r.peakIsolated);
    }
    { // strong signals far below the band (around 865): a whole-band board
        Result r = analyze(site(-104, -104, -108, -108, 865, 60, 8));
        show("far below", r);
        CHECK(r.verdict == Verdict::WideBand);
        const Filter *f[4];
        CHECK(matchFilters(r, f, 4) == 3);
    }
    { // one pager at 930: a notch
        Result r = analyze(site(-106, -106, -109, -110, 930, 75, 1));
        show("pager", r);
        CHECK(r.verdict == Verdict::Notch);
        CHECK(r.peakIsolated);
        CHECK(r.peakDbm == -35);
        CHECK(r.rejection == 30);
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
        Input in = site(-100, -100, -106, -105, 890, 60, 10);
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
        Input in = site(-100, -100, -106, -105, 890, 60, 10);
        in.txPower = 30;
        CHECK(analyze(in).ratingW == 2.0f);
        in.txPower = 22;
        CHECK(analyze(in).ratingW == 1.0f);
    }

    { // RF science: a signal well above the band but far too weak to overload the chip is not a reason for a filter.
      // -75 dBm is 45 dB under the SX1262's -5 dBm intercept territory (two such tones make a product at -215 dBm)
        Result r = analyze(site(-100, -100, -100, -105, 890, 30, 10));
        show("weak signals outside the band", r);
        CHECK(r.verdict == Verdict::WontHelp);
        CHECK(r.rejection == 0);
        CHECK(r.peakDbm < STRONG_DBM);
    }
    { // a 10 MHz carrier is added up: ten slices at -58 dBm are about -45 dBm in all (10 dB for ten, 3 dB for the gaps)
        Result r = analyze(site(-100, -100, -106, -105, 870, 47, 10));
        show("wide carrier, each slice under the line", r);
        CHECK(r.peakDbm >= -47 && r.peakDbm <= -44);
        CHECK(r.verdict == Verdict::WideBand);
        // one narrow carrier at the same slice level is not
        Result n = analyze(site(-100, -100, -106, -105, 870, 47, 1));
        CHECK(n.peakDbm == -58);
        CHECK(n.verdict != Verdict::WideBand && n.verdict != Verdict::Notch);
    }
    { // the noise bands follow the bandwidth: kTB + 6 dB is -120 dBm at 62.5 kHz, -117 at 125, -114 at 250, -111 at 500
        CHECK(thermalFloor(62.5f) == -120);
        CHECK(thermalFloor(125) == -117);
        CHECK(thermalFloor(250) == -114);
        CHECK(thermalFloor(500) == -111);
        CHECK(thermalFloor(0) == -120);
        CHECK(thermalFloor(std::numeric_limits<float>::quiet_NaN()) == -120);
        int q, n;
        noiseBands(62.5f, q, n);
        CHECK(q == -112 && n == -105); // CSRA's figures
        // a perfectly quiet site on a 250 kHz channel reads about -112: quiet there, though it would not be at 62.5
        Input in = site(-111, -111, -109, -105);
        in.bw = 250;
        CHECK(analyze(in).level == Level::Quiet);
        CHECK(analyze(in).verdict == Verdict::NoFilter);
        in.bw = 62.5f;
        CHECK(analyze(in).level == Level::Elevated);
    }
    { // the Station G2's setting is not its output: 19 is 36.5 dBm (4.47 W) on US915, so twice that is 8.9 W: 9 W
        CHECK(g2OutputTenths(19, 910.525f) == 365);
        CHECK(g2OutputTenths(10, 910.525f) == 300); // 1 W
        CHECK(g2OutputTenths(6, 869.618f) == 270);
        CHECK(g2OutputTenths(19, 869.618f) == 370);
        CHECK(g2OutputTenths(22, 910.525f) == 220);
        CHECK(g2OutputTenths(-9, 910.525f) == -90);
        Input in = site(-100, -100, -106, -105, 890, 60, 10);
        in.txPower = 19;
        in.txOutTenths = g2OutputTenths(19, in.freq);
        CHECK(analyze(in).ratingW == 9.0f);
        in.txPower = 10;
        in.txOutTenths = g2OutputTenths(10, in.freq);
        CHECK(analyze(in).ratingW == 2.0f); // 1 W out
    }

    { // a receive amplifier ahead of the chip: the Station G2's 18.8 dB of gain and 1.8 dB noise figure make a pair
      // with a 1.9 dB noise figure (B&Q's own sum), so a quiet site reads -174 + 48 + 1.9 + 18.8 = -105 dBm at 62.5 kHz
        CHECK(thermalFloor(62.5f, 18.8f, 1.8f) == -105);
        CHECK(thermalFloor(62.5f, 0, 0) == -120);
        CHECK(thermalFloor(62.5f, std::numeric_limits<float>::quiet_NaN(), 1.8f) == -120);
        CHECK(thermalFloor(62.5f, 500.0f, 1.8f) == -120);
        Input in = site(-104, -104, -104, -100);
        CHECK(analyze(in).level == Level::Noisy); // a bare radio reading -104 is noisy
        in.lnaDb = 18.8f, in.lnaNf = 1.8f;
        Result r = analyze(in);
        CHECK(r.level == Level::Quiet); // a G2 reading -104 is as quiet as it gets
        CHECK(r.verdict == Verdict::NoFilter);
        char b[1200];
        describe(r, b, sizeof(b));
        CHECK(strstr(b, "receive amplifier") != nullptr);
    }

    { // the Heltec boards: the GC1109 (17 dB, 2 dB) reads -107 dBm at a quiet site, the KCT8103L (23 dB) -101; and
      // the board's own setting is used when the firmware says an amplifier is in the path
        CHECK(thermalFloor(62.5f, 17.0f, 2.0f) == -107);
        CHECK(thermalFloor(62.5f, 23.0f, 2.0f) == -101);
        setBoardLna(23.0f, 2.0f);
        CHECK(thermalFloor(62.5f) == -101);
        Input in = site(-90, -90, -90, -95); // Heltec's own median for a V4 with no SAW filter is -88 dBm
        CHECK(in.lnaDb == 23.0f);
        CHECK(analyze(in).level == Level::Elevated);
        setBoardLna(0, 0); // switched off: back to the chip's own floor
        CHECK(thermalFloor(62.5f) == -120);
        CHECK(Input().lnaDb == 0.0f);
        // its amplifier: 12 dB over the setting, up to 28 dBm (0.63 W), so 2 W at the top and 1 W at the default
        CHECK(v4OutputTenths(10) == 220);
        CHECK(v4OutputTenths(22) == 280);
        CHECK(v4OutputTenths(-9) == 30);
        in.txPower = 22, in.txOutTenths = v4OutputTenths(22);
        CHECK(analyze(in).ratingW == 2.0f);
        in.txPower = 10, in.txOutTenths = v4OutputTenths(10);
        CHECK(analyze(in).ratingW == 1.0f);
    }

    // ---- readings no radio should give
    {
        Input in = site(-100, -100, -106, -105, 890, 60, 10);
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
        Result r = analyze(site(-100, -100, -106, -105, 890, 60, 10));
        for (size_t n = 0; n < 64; n++) {
            char *b = (char *)malloc(n ? n : 1);
            describe(r, n ? b : nullptr, n);
            if (n)
                CHECK(strlen(b) < n);
            free(b);
        }
    }

    { // one check at a time, 30 s apart, whoever asks
        CHECK(!pending() && !report().done && waitLeft(5000) == 0);
        char rows[8][22];
        oledRows(rows);
        CHECK(strstr(rows[7], "Hold") != nullptr); // not run yet: how to start it
        CHECK(request(1000) == Ask::Started);
        CHECK(request(1050) == Ask::Already);
        CHECK(pending() && !due(1050) && due(1100));
        oledRows(rows);
        CHECK(strstr(rows[3], "Listening") != nullptr);
        report().r = analyze(site(-100, -100, -106, -105, 890, 60, 10));
        finished(3000, 1795000000);
        CHECK(!pending() && report().done && report().version == 1 && report().at == 1795000000);
        uint32_t w = 0;
        CHECK(request(4000, &w) == Ask::TooSoon && w == 29);
        CHECK(waitLeft(4000) == 29 && waitLeft(33000) == 0);
        CHECK(request(3000 + RUN_GAP_MS) == Ask::Started);
        finished(3000 + RUN_GAP_MS + 2000, 0);
        CHECK(report().version == 2);
        // millis() wrapping round mid-gap still counts the gap right
        CHECK(request(0xFFFFFF00u) == Ask::Started);
        finished(0xFFFFFF00u, 0);
        CHECK(request(0x00000100u) == Ask::TooSoon);
        CHECK(request(0xFFFFFF00u + RUN_GAP_MS) == Ask::Started);
        finished(0xFFFFFF00u + RUN_GAP_MS, 0);
    }
    { // the small screen: every verdict, odd frequencies included, fits 21 characters a row and is terminated
        const float freqs[] = {910.525f, 927.875f, 0.0f, 99999.0f, -5.0f, NAN, INFINITY};
        for (int v = 0; v <= (int)Verdict::Maybe; v++)
            for (float fq : freqs)
                for (int busy = 0; busy < 2; busy++) {
                    Result &r = report().r;
                    r = Result();
                    r.verdict = (Verdict)v;
                    r.tuneMhz = fq;
                    r.peakMhz = fq;
                    r.confidence = Confidence::Medium;
                    report().radioBusy = busy;
                    char rows[8][22];
                    memset(rows, 'x', sizeof(rows));
                    oledRows(rows);
                    for (int i = 0; i < 8; i++)
                        CHECK(memchr(rows[i], 0, 22) != nullptr && strlen(rows[i]) <= 21);
                    char a[22], b[22];
                    brief(r, a, b);
                    CHECK(a[0] && strlen(a) <= 21 && strlen(b) <= 21);
                    CHECK(verdictKey(r.verdict)[0] != 0);
                }
        report().radioBusy = false;
    }

    printf(fails ? "%d FAILED\n" : "site check: all passed\n", fails);
    return fails ? 1 : 0;
}
