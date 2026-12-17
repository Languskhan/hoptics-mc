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
static Input site(int floor, int boosted, int saving, int band, float peakAt = 0, int peakDb = 0, float peakWidth = 1)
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
    in.nScan = GRID_POINTS; // the whole grid, as after a day of watching
    for (int i = 0; i < GRID_POINTS; i++) {
        const float f = SCAN_START + SCAN_STEP * i;
        in.scan[i] = (int16_t)band;
        if (peakDb && std::fabs(f - peakAt) < peakWidth / 2.0f + 0.01f)
            in.scan[i] = (int16_t)(band + peakDb);
    }
    in.sweeps = 20;
    in.agcKnown = true;
    return in;
}

static void show(const char *name, const Result &r)
{
    char b[2000];
    describe(r, b, sizeof(b));
    printf("--- %s\n%s\n", name, b);
}

int main()
{
    { // reset() puts every field back to its default, in place
        static Input in;
        in.nNoise = 5, in.noise[3] = -90, in.scan[100] = -40, in.nScan = 7, in.scanStep = 9, in.hasAmp = true, in.txPower = 30;
        reset(in);
        const Input d;
        CHECK(memcmp(in.noise, d.noise, sizeof d.noise) == 0 && memcmp(in.scan, d.scan, sizeof d.scan) == 0);
        CHECK(in.nNoise == 0 && in.nScan == 0 && in.scanStep == d.scanStep && in.scanStart == d.scanStart && !in.hasAmp);
        CHECK(in.txPower == d.txPower && in.lnaDb == d.lnaDb);
    }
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
        // a narrow signal shows in the 2-3 overlapping 500 kHz slices around it on the 250 kHz grid
        Result r = analyze(site(-106, -106, -109, -110, 930, 75, 0.5f));
        show("pager", r);
        CHECK(r.verdict == Verdict::Notch);
        CHECK(r.peakIsolated);
        CHECK(r.peakDbm >= -35 && r.peakDbm <= -33);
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
        char b[2000];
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
        Result n = analyze(site(-100, -100, -106, -105, 870, 47, 0.5f));
        CHECK(n.peakDbm >= -58 && n.peakDbm <= -56);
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
        char b[2000];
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


    // ---- the reliability work (Dec 2026): the amplifier test, the noise sampler, the 24-hour watch, intermod
    { // the amplifier test against the one field report (MeshCore PR #2140, a Heltec V4.3): -116 dBm in bypass, -87 with
      // the 23 dB amplifier on. A clean amplifier would read about -94: 7 dB over, so overloaded
        const float ex = ampExcess(-116, -87, 62.5f, 23.0f, 2.0f);
        CHECK(ex > 6.5f && ex < 7.8f);
        // a clean one: quiet site, chip floor -120 in bypass; on = 23 + kTB + 2.04 dB = about -101
        CHECK(std::fabs(ampExcess(-120, -101, 62.5f, 23.0f, 2.0f)) < 1.0f);
        // outside noise well above both: on = off + gain
        CHECK(std::fabs(ampExcess(-100, -77, 62.5f, 23.0f, 2.0f)) < 0.5f);
        // nonsense in: 0
        CHECK(ampExcess(-116, -87, 62.5f, std::numeric_limits<float>::quiet_NaN(), 2.0f) == 0.0f);
        CHECK(ampExcess(-116, -87, std::numeric_limits<float>::infinity(), 23.0f, 2.0f) > 6.5f); // bandwidth falls back
        CHECK(ampExcess(0, -87, 62.5f, 23.0f, 2.0f) == 0.0f);
        CHECK(ampExcess(-116, 900, 62.5f, 23.0f, 2.0f) == 0.0f);
        CHECK(ampExcess(-116, -87, 62.5f, -3.0f, 2.0f) == 0.0f);
    }
    { // an overloaded amplifier with a strong signal near the band: a cavity, and run with the amplifier off meanwhile
        Input in = site(-100, -100, -100, -105, 890, 60, 10);
        in.lnaDb = 23, in.lnaNf = 2;
        in.hasAmp = true, in.ampOff = -116, in.ampOn = -87, in.ampGain = 23, in.ampNf = 2;
        Result r = analyze(in);
        show("amplifier overloaded, cell site", r);
        CHECK(r.amp == Amp::Overload);
        CHECK(r.verdict == Verdict::Cavity);
        CHECK(r.suggestAmpOff);
        // overloaded, but nothing outside the band: not a filter verdict
        Input q = site(-100, -100, -100, -105);
        q.lnaDb = 23, q.lnaNf = 2;
        q.hasAmp = true, q.ampOff = -116, q.ampOn = -87, q.ampGain = 23, q.ampNf = 2;
        Result m = analyze(q);
        show("amplifier overloaded, nothing outside", m);
        CHECK(m.verdict == Verdict::Maybe);
        CHECK(m.suggestAmpOff);
        // a clean amplifier test at a quiet site: no filter, high confidence
        Input c = site(-99, -99, -99, -99);
        c.lnaDb = 23, c.lnaNf = 2;
        c.hasAmp = true, c.ampOff = -120, c.ampOn = -101, c.ampGain = 23, c.ampNf = 2;
        Result k = analyze(c);
        CHECK(k.amp == Amp::Clean);
        CHECK(k.verdict == Verdict::NoFilter);
        CHECK(k.confidence == Confidence::High);
    }
    { // behind an amplifier the chip's gain step is not counted: it can't make a filter verdict on its own
        Input in = site(-100, -100, -106, -105);
        in.lnaDb = 17, in.lnaNf = 2; // floor -107: -100 is "some noise", not quiet
        Result r = analyze(in);
        CHECK(r.gain == Gain::Overload);
        CHECK(r.verdict != Verdict::Cavity && r.verdict != Verdict::WideBand && r.verdict != Verdict::Notch);
        char b[2000];
        describe(r, b, sizeof(b));
        CHECK(strstr(b, "not counted") != nullptr);
    }
    { // intermod: 929.75 and 948.75 MHz make 2 x 929.75 - 948.75 = 910.75, inside 910.525 +- (31 kHz + 250 kHz)
        Input in = site(-104, -104, -104, -110);
        for (int i = 0; i < GRID_POINTS; i++) {
            const float f = SCAN_START + SCAN_STEP * i;
            if (std::fabs(f - 929.75f) < 0.01f || std::fabs(f - 948.75f) < 0.01f)
                in.scan[i] = -40;
        }
        Result r = analyze(in);
        show("intermod", r);
        CHECK(r.im);
        CHECK(std::fabs(r.imF1 - 929.75f) < 0.01f && std::fabs(r.imF2 - 948.75f) < 0.01f);
        CHECK(r.imDbm == -110); // 2 x -40 + -40 + 10
        CHECK(r.verdict == Verdict::Cavity || r.verdict == Verdict::Notch || r.verdict == Verdict::WideBand);
        // the same pair on another channel misses it
        in.freq = 915.0f;
        CHECK(!analyze(in).im);
        // too weak to matter: -60 each gives -170 dBm
        Input w = site(-104, -104, -104, -110);
        for (int i = 0; i < GRID_POINTS; i++) {
            const float f = SCAN_START + SCAN_STEP * i;
            if (std::fabs(f - 929.75f) < 0.01f || std::fabs(f - 948.75f) < 0.01f)
                w.scan[i] = -60;
        }
        CHECK(!analyze(w).im);
    }
    { // a quick look only (no full sweep behind it): never high confidence
        Input in = site(-117, -117, -115, -110);
        in.sweeps = 0;
        CHECK(analyze(in).confidence == Confidence::Medium);
    }
    { // a very strong signal: more than the 60 dB tier
        Result r = analyze(site(-100, -100, -106, -105, 865, 100, 8)); // about +5 dBm in all
        CHECK(r.rejection == 60 && r.rejectionOver);
        char b[2000];
        describe(r, b, sizeof(b));
        CHECK(strstr(b, "more than 60 dB") != nullptr);
    }
    { // the noise sampler: the median, not the mean, and nothing kept between takes
        NoiseSampler s;
        for (int i = 0; i < 100; i++)
            s.add(-110.0f);
        for (int i = 0; i < 40; i++)
            s.add(-80.0f); // packets on the air: under half the time, so they don't move the median
        CHECK(s.take() == -110);
        CHECK(s.n == 0 && s.take() == 0); // cleared
        for (int i = 0; i < 5; i++)
            s.add(-100.0f);
        CHECK(s.take(10) == 0); // too few
        s.add(std::numeric_limits<float>::quiet_NaN());
        s.add(-1e9f);
        s.add(1e9f);
        s.add(std::numeric_limits<float>::infinity());
        CHECK(s.n == 0);
        for (int i = 0; i < 20; i++)
            s.add(-150.0f); // under the range: kept at -140
        CHECK(s.take() == -140);
        for (int i = 0; i < 20; i++)
            s.add(-110.25f);
        const int16_t h = s.take();
        CHECK(h == -110 || h == -111);
        for (int i = 0; i < 70000; i++) // more than a bin holds: no wrap
            s.add(-100.0f);
        CHECK(s.take() == -100);
    }
    { // the watch: what counts, the chunks, a fresh start after 24 h, and readings that don't fit
        watchStart(1000);
        CHECK(watchActive(1000) && watchActive(1000 + WATCH_MS - 1) && !watchActive(1000 + WATCH_MS));
        const int16_t once[1] = {-30}, quiet[1] = {-105};
        watchStore(10, 1, once, 1);
        watchStore(10, 1, quiet, 1); // strong once, then gone: the latest counts
        int16_t lv[GRID_POINTS];
        CHECK(watchLevels(lv, GRID_POINTS) == GRID_POINTS);
        CHECK(lv[10] == -105);
        watchStore(10, 1, once, 1); // strong a second time: the highest counts from now on
        watchStore(10, 1, quiet, 1);
        watchLevels(lv, GRID_POINTS);
        CHECK(lv[10] == -30);
        CHECK(lv[11] == 0); // never read
        const int16_t q4[3] = {-100, -101, -102};
        watchStore(1, 4, q4, 3); // a quick look: every 4th point
        watchLevels(lv, GRID_POINTS);
        CHECK(lv[1] == -100 && lv[5] == -101 && lv[9] == -102 && lv[2] == 0);
        // hostile: off the grid, a bad stride, nonsense values
        const int16_t junk[4] = {0, 500, -32768, -90};
        watchStore(-5, 1, junk, 4);
        watchStore(GRID_POINTS - 1, 1000, junk, 4);
        watchStore(0, 0, junk, 4);
        watchStore(0, 1, nullptr, 4);
        watchStore(397, 1, junk, 4); // 397..400: only the last value is a reading
        watchStore(399, 1, q4, 3);   // 399, 400, then off the end
        watchLevels(lv, GRID_POINTS);
        CHECK(lv[397] == 0 && lv[398] == 0 && lv[399] == -100 && lv[GRID_POINTS - 1] == -101); // the latest, not the max: never strong
        CHECK(watchLevels(nullptr, 10) == 0 && watchLevels(lv, -1) == 0 && watchLevels(lv, 5) == 5);
        // chunks walk the grid and count sweeps
        const uint16_t sw = watch().sweeps;
        int first = -1, total = 0, chunks = 0;
        while (watch().sweeps == sw && chunks < 1000) {
            const int n = watchNextChunk(first);
            CHECK(n >= 1 && n <= WATCH_CHUNK && first >= 0 && first + n <= GRID_POINTS);
            total += n, chunks++;
        }
        CHECK(watch().sweeps == sw + 1 && total == GRID_POINTS);
        // still running: a new check keeps what is there; after 24 h it starts afresh
        watchStart(2000);
        watchLevels(lv, GRID_POINTS);
        CHECK(lv[10] == -30);
        watchStart(2000 + WATCH_MS);
        watchLevels(lv, GRID_POINTS);
        CHECK(lv[10] == 0 && watch().sweeps == 0);
    }
    printf(fails ? "%d FAILED\n" : "site check: all passed\n", fails);
    return fails ? 1 : 0;
}
