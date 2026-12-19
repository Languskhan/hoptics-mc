// Hoptics-MC: the site check ("do I need a filter?"). See hx_sitecheck.h. MIT licence, see LICENSE.
#include "hx_sitecheck.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace hxsite
{
namespace
{
// noise floor (Hoptics' sampler, dBm in the channel): quiet up to 8 dB over the thermal floor, noisy from 15 dB over it.
// At 62.5 kHz that is -112 and -105: CSRA measured quiet sites at -115 to -120 and called -105 or higher noisy
constexpr int QUIET_OVER = 8, NOISY_OVER = 15, NOISE_FIGURE = 6;
// gain step (power-saving minus boosted, dB): the reading is the level at the antenna, so outside noise reads the same
// in both gains; a radio limited by its own noise reads up to ~3 dB higher with less gain; an overloaded front end
// (blocking, intermod made inside the radio) reads lower with less gain, because the overload shrinks faster
constexpr int OVERLOAD_MAX = -2, RECEIVER_MIN = 1;
// scan: slices within this far of a point, and within 10 dB of it, are taken as one carrier and added up
constexpr float CARRIER_HALF_MHZ = 5.0f;
constexpr int CARRIER_DB = 10;
// another signal this far or further from the strongest one is a different signal (a pager is seen in two or three
// overlapping 500 kHz slices on the 250 kHz grid)
constexpr float ISOLATE_MHZ = 1.01f;
// intermodulation: the chip's third-order intercept (data sheet table 3-8), and the weakest signal worth pairing
constexpr int IIP3_DBM = -5, IM_MIN_DBM = -75, IM_PEAKS = 16;
// near the band edges: wide filter boards barely touch these and a cavity is needed
constexpr float BAND_LO = 902.0f, BAND_HI = 928.0f, NEAR_LO = 880.0f, NEAR_HI = 941.0f;
constexpr int FULL_DAY = 240; // ~20 h of 5-minute samples counts as a full day

bool plausible(int v) { return v >= -150 && v <= 20 && v != 0; } // 0 = no reading

int16_t medianOf(int16_t *v, int n) // sorts v
{
    std::sort(v, v + n);
    return n % 2 ? v[n / 2] : (int16_t)((v[n / 2 - 1] + v[n / 2]) / 2);
}

bool finite(float f) { return std::isfinite(f) != 0; }
float mw(int dbm) { return std::pow(10.0f, (float)dbm / 10.0f); }

// appends to a fixed buffer; never writes past it and always leaves it terminated
struct Out {
    char *p;
    size_t n, used;
    Out(char *buf, size_t len) : p(buf), n(len), used(0) {} // a constructor: the firmware builds as C++11
    void add(const char *fmt, ...) __attribute__((format(printf, 2, 3)))
    {
        if (!n || used >= n - 1)
            return;
        va_list ap;
        va_start(ap, fmt);
        const int w = vsnprintf(p + used, n - used, fmt, ap);
        va_end(ap);
        if (w > 0)
            used = std::min(n - 1, used + (size_t)w);
    }
};

const Filter FILTERS[] = {
    // RF Index VNA sweeps (rfindex.com/mesh/filters): the -3 dB passband; where two units were swept, the range both
    // pass. "cavity" here means a narrow filter tuned to one channel (RF Index lists widths, not the technology)
    {"Wehooper 915 MHz BPF board", 893.9f, 938.4f, false},
    {"GPIO Labs 915 BPF (red)", 895.5f, 935.5f, false},
    {"GPIO Labs 915 BPF (green)", 895.9f, 936.1f, false},
    {"Airframes custom-tune, 910.525 MHz", 906.3f, 914.9f, true},
    {"BayMesh 3 (narrow, tuned)", 907.5f, 913.9f, true},
};
} // namespace

namespace
{
float lnaGain = 0, lnaNoise = 0;
}
void setBoardLna(float gainDb, float nfDb) { lnaGain = gainDb, lnaNoise = nfDb; }
float boardLnaDb() { return lnaGain; }
float boardLnaNf() { return lnaNoise; }

float ampExcess(int offDbm, int onDbm, float bwKHz, float gainDb, float nfDb)
{
    if (!plausible(offDbm) || !plausible(onDbm) || !finite(gainDb) || !finite(nfDb) || gainDb <= 0.0f || gainDb > 40.0f || nfDb < 0.0f ||
        nfDb > 20.0f)
        return 0.0f;
    if (!finite(bwKHz) || bwKHz < 1.0f || bwKHz > 2000.0f)
        bwKHz = 62.5f;
    const auto lin = [](float db) { return std::pow(10.0f, db / 10.0f); };
    const float kt = -174.0f + 10.0f * std::log10(bwKHz * 1000.0f);
    // the noise above thermal arriving at the antenna: what the chip read in bypass minus its own (Friis' F x kTB)
    const float outside = std::max(0.0f, lin((float)offDbm) - lin(kt + (float)NOISE_FIGURE));
    const float fSys = lin(nfDb) + (lin((float)NOISE_FIGURE) - 1.0f) / lin(gainDb);
    const float expect = gainDb + 10.0f * std::log10(outside + lin(kt) * fSys);
    return (float)onDbm - expect;
}

void NoiseSampler::add(float dbm)
{
    if (!(dbm > -200.0f && dbm < 50.0f))
        return;
    const float c = std::max(-140.0f, std::min(-20.0f, dbm));
    const long b = std::lround((c + 140.0f) * 2.0f);
    if (b < 0 || b >= BINS || n >= 0xFFFFFFF0UL)
        return;
    if (bin[b] < 0xFFFF)
        bin[b]++, n++;
}

int16_t NoiseSampler::take(uint32_t minN)
{
    int16_t out = 0;
    if (n >= minN && n) {
        const uint32_t half = (n + 1) / 2;
        uint32_t sum = 0;
        for (int b = 0; b < BINS; b++) {
            sum += bin[b];
            if (sum >= half) {
                out = (int16_t)std::lround(-140.0f + 0.5f * (float)b);
                break;
            }
        }
    }
    memset(bin, 0, sizeof(bin));
    n = 0;
    return out;
}

namespace
{
Watch wat;
}
Watch &watch() { return wat; }
bool watchActive(uint32_t ms) { return wat.on && ms - wat.startMs < WATCH_MS; }
void watchStart(uint32_t ms)
{
    if (!watchActive(ms)) {
        const uint8_t runs = wat.quickRuns;
        wat = Watch();
        wat.quickRuns = runs;
    }
    wat.on = true;
    wat.startMs = ms;
}
void watchStore(int first, int every, const int16_t *dbm, int n)
{
    if (!dbm || first < 0 || every < 1 || n <= 0)
        return;
    for (int i = 0; i < n; i++) {
        const long idx = (long)first + (long)i * every;
        if (idx >= GRID_POINTS)
            break;
        const int16_t v = dbm[i];
        if (!plausible(v))
            continue;
        wat.lastDbm[idx] = v;
        if (!wat.maxDbm[idx] || v > wat.maxDbm[idx])
            wat.maxDbm[idx] = v;
        if (v >= STRONG_DBM && wat.strongSweeps[idx] < 255)
            wat.strongSweeps[idx]++;
    }
}
int watchLevels(int16_t *out, int max)
{
    if (!out || max <= 0)
        return 0;
    const int n = std::min(max, GRID_POINTS);
    for (int i = 0; i < n; i++)
        out[i] = wat.strongSweeps[i] >= 2 ? wat.maxDbm[i] : wat.lastDbm[i];
    return n;
}
int watchNextChunk(int &first)
{
    if (wat.cursor >= GRID_POINTS)
        wat.cursor = 0;
    first = wat.cursor;
    const int n = std::min(WATCH_CHUNK, GRID_POINTS - (int)wat.cursor);
    wat.cursor = (uint16_t)(wat.cursor + n);
    if (wat.cursor >= GRID_POINTS) {
        wat.cursor = 0;
        if (wat.sweeps < 0xFFFF)
            wat.sweeps++;
    }
    return n;
}

int16_t v4OutputTenths(int8_t setting) { return (int16_t)std::max(-90, std::min(280, (int)setting * 10 + 120)); }

int thermalFloor(float bwKHz, float lnaDb, float lnaNf)
{
    if (!finite(bwKHz) || bwKHz < 1.0f || bwKHz > 2000.0f)
        bwKHz = 62.5f;
    float nf = (float)NOISE_FIGURE, gain = 0;
    if (finite(lnaDb) && finite(lnaNf) && lnaDb > 0.0f && lnaDb <= 40.0f && lnaNf >= 0.0f && lnaNf <= 20.0f) {
        // Friis: F = F1 + (F2 - 1) / G1
        const float f = std::pow(10.0f, lnaNf / 10.0f) + (std::pow(10.0f, nf / 10.0f) - 1.0f) / std::pow(10.0f, lnaDb / 10.0f);
        nf = 10.0f * std::log10(f);
        gain = lnaDb;
    }
    return (int)std::lround(-174.0f + 10.0f * std::log10(bwKHz * 1000.0f) + nf + gain);
}

void noiseBands(float bwKHz, int &quietMax, int &noisyMin, float lnaDb, float lnaNf)
{
    const int f = thermalFloor(bwKHz, lnaDb, lnaNf);
    quietMax = f + QUIET_OVER;
    noisyMin = f + NOISY_OVER;
}

int16_t g2OutputTenths(int8_t setting, float freqMhz)
{
    // tenths of a dBm for settings 6..19 (wiki.bqvoy.com, "Summary for Lora Power Amplifier Conduction Test")
    static const uint16_t US[] = {260, 270, 280, 290, 300, 310, 320, 330, 340, 345, 350, 355, 360, 365};
    static const uint16_t EU[] = {270, 280, 290, 300, 310, 320, 330, 340, 345, 350, 355, 360, 365, 370};
    if (setting < 6 || setting > 19)
        return (int16_t)(setting * 10);
    const bool eu = finite(freqMhz) && freqMhz > 0 && freqMhz < 880;
    return (int16_t)(eu ? EU : US)[setting - 6];
}

Result analyze(const Input &in)
{
    Result r;
    if (finite(in.freq) && in.freq > 0 && in.freq < 3000)
        r.tuneMhz = in.freq;

    // A. the noise floor over the day
    int16_t v[MAX_NOISE];
    int n = 0;
    const int nn = std::max(0, std::min(in.nNoise, MAX_NOISE));
    for (int i = 0; i < nn; i++)
        if (plausible(in.noise[i]))
            v[n++] = in.noise[i];
    if (n) {
        r.samples = n;
        r.median = medianOf(v, n); // v is sorted now
        r.p95 = v[std::min(n - 1, (n * 95) / 100)];
    } else if (in.hasGain && plausible(in.gainBoosted)) {
        r.median = r.p95 = in.gainBoosted; // one reading, from the gain step
    }
    int quietMax, noisyMin;
    noiseBands(in.bw, quietMax, noisyMin, in.lnaDb, in.lnaNf);
    r.lna = finite(in.lnaDb) && in.lnaDb > 0.0f;
    r.quietMax = (int16_t)quietMax, r.noisyMin = (int16_t)noisyMin;
    if (r.median)
        r.level = r.median <= quietMax ? Level::Quiet : r.median >= noisyMin ? Level::Noisy : Level::Elevated;

    // B. the gain step
    if (in.hasGain && plausible(in.gainBoosted) && plausible(in.gainSaving)) {
        const int d = std::max(-60, std::min(60, (int)in.gainSaving - (int)in.gainBoosted));
        r.gainDelta = (int8_t)d;
        r.gain = d <= OVERLOAD_MAX ? Gain::Overload : d >= RECEIVER_MIN ? Gain::ReceiverLimited : Gain::External;
    }
    // B. the amplifier test
    if (in.hasAmp && plausible(in.ampOff) && plausible(in.ampOn) && in.ampGain > 0.0f) {
        const float ex = ampExcess(in.ampOff, in.ampOn, in.bw, in.ampGain, in.ampNf);
        r.ampOver = (int8_t)std::max(-99, std::min(99, (int)std::lround(ex)));
        r.amp = ex >= (float)AMP_OVER ? Amp::Overload : Amp::Clean;
    }

    // C. the scan: the strongest signal outside the band, against the level inside it
    const int ns = std::max(0, std::min(in.nScan, MAX_SCAN));
    const bool scanOk = ns >= 3 && finite(in.scanStart) && finite(in.scanStep) && in.scanStep >= 0.1f && in.scanStep < 50 &&
                        in.scanStart > 100 && in.scanStart < 3000;
    bool strong = false;
    if (scanOk) {
        static int16_t band[MAX_SCAN]; // 800 bytes off the stack: analyze() runs only on the main loop
        int nb = 0;
        for (int i = 0; i < ns; i++) {
            const float f = in.scanStart + in.scanStep * (float)i;
            if (f >= BAND_LO && f <= BAND_HI && plausible(in.scan[i]))
                band[nb++] = in.scan[i];
        }
        if (nb) {
            r.scanned = true;
            r.baseline = medianOf(band, nb);
            // each point's carrier: the slices around it that belong to the same signal. A wide carrier (LTE is 5-10 MHz)
            // overloads the radio with all of it, not with one slice: its total is the average slice power times how many
            // slice-widths it spans. That holds however many grid points were read (a quick check reads 1 in 4, the
            // watch fills the rest, and neighbouring slices overlap); a narrow signal comes out at its own level
            const auto outside = [&](int i, float &f) -> bool {
                f = in.scanStart + in.scanStep * (float)i;
                return !(f >= BAND_LO && f <= BAND_HI) && plausible(in.scan[i]);
            };
            const auto carrier = [&](int i) -> int {
                float fi, fj, sum = 0;
                int k = 0;
                outside(i, fi);
                float lo = fi, hi = fi;
                for (int j = 0; j < ns; j++)
                    if (outside(j, fj) && std::fabs(fj - fi) <= CARRIER_HALF_MHZ && std::abs((int)in.scan[j] - (int)in.scan[i]) <= CARRIER_DB)
                        sum += mw(in.scan[j]), k++, lo = std::min(lo, fj), hi = std::max(hi, fj);
                if (!(sum > 0.0f) || !k) // can't happen (the point itself is always counted), but log10(0) must not either
                    return (int)in.scan[i];
                // slice-widths the carrier covers: from the first to the last slice it shows in, plus one grid step
                // (the spacing of the points read); one slice alone is one slice-width
                const float spacing = k > 1 ? (hi - lo) / (float)(k - 1) : SCAN_SLICE;
                const float span = (hi - lo + spacing) / SCAN_SLICE;
                const float d = 10.0f * std::log10(sum / (float)k * std::max(1.0f, span));
                return (int)std::lround(std::max(-150.0f, std::min(20.0f, d)));
            };
            // the strongest carrier outside the band; but a strong one near the band edges decides what is needed (a
            // wide board barely touches it), so it is the one reported even when something further out is stronger
            int best = -1, bestP = -1000, near = -1, nearP = -1000;
            for (int i = 0; i < ns; i++) {
                float f;
                if (!outside(i, f))
                    continue;
                const int p = carrier(i);
                if (p > bestP)
                    bestP = p, best = i;
                if (f >= NEAR_LO && f <= NEAR_HI && p >= nearP)
                    nearP = p, near = i; // >=: the one closest to the band above it
            }
            if (near >= 0 && nearP >= STRONG_DBM)
                best = near, bestP = nearP;
            if (best >= 0) {
                r.peakMhz = in.scanStart + in.scanStep * (float)best;
                r.peakDbm = (int16_t)bestP;
                r.peakExcess = (int16_t)std::max(-200, std::min(200, (int)in.scan[best] - (int)r.baseline));
                strong = bestP >= STRONG_DBM;
                // isolated: one narrow carrier (a pager), with nothing else outside the band above the safe level
                bool alone = true;
                for (int i = 0; i < ns; i++) {
                    float f;
                    if (outside(i, f) && std::fabs(f - r.peakMhz) > ISOLATE_MHZ && in.scan[i] >= SAFE_DBM)
                        alone = false;
                }
                r.peakIsolated = strong && alone;
                if (strong) { // bring it down to the safe level, rounded up to a 10 dB tier
                    const int tier = ((bestP - SAFE_DBM + 9) / 10) * 10;
                    r.rejection = (uint8_t)std::max(20, std::min(60, tier));
                    r.rejectionOver = tier > 60;
                }
            }

            // E. intermodulation: the strongest local peaks outside the band, in pairs; 2 x f1 - f2 on the channel at
            // 2 P1 + P2 - 2 IIP3 (the standard third-order product), counted when it reaches the chip's quiet level
            if (r.tuneMhz > 0) {
                int pk[IM_PEAKS], np = 0;
                for (int i = 0; i < ns; i++) {
                    float f, fj;
                    if (!outside(i, f) || in.scan[i] < IM_MIN_DBM)
                        continue;
                    bool top = true; // the highest within 1 MHz (ties: the first)
                    for (int j = 0; j < ns && top; j++)
                        if (j != i && outside(j, fj) && std::fabs(fj - f) <= 1.0f &&
                            (in.scan[j] > in.scan[i] || (j < i && in.scan[j] == in.scan[i])))
                            top = false;
                    if (!top)
                        continue;
                    if (np < IM_PEAKS)
                        pk[np++] = i;
                    else { // keep the strongest
                        int w = 0;
                        for (int q = 1; q < IM_PEAKS; q++)
                            if (in.scan[pk[q]] < in.scan[pk[w]])
                                w = q;
                        if (in.scan[i] > in.scan[pk[w]])
                            pk[w] = i;
                    }
                }
                const float bwMhz = (finite(in.bw) && in.bw >= 1.0f && in.bw <= 2000.0f ? in.bw : 62.5f) / 1000.0f;
                const int quiet = thermalFloor(in.bw, in.lnaDb, in.lnaNf); // the chip's level at a quiet site
                int bestOver = -1000;
                for (int a = 0; a < np; a++)
                    for (int b = 0; b < np; b++) {
                        if (a == b)
                            continue;
                        const float fa = in.scanStart + in.scanStep * (float)pk[a], fb = in.scanStart + in.scanStep * (float)pk[b];
                        const float fim = 2.0f * fa - fb;
                        if (std::fabs(fim - r.tuneMhz) > bwMhz / 2.0f + SCAN_SLICE / 2.0f)
                            continue;
                        const int pim = 2 * (int)in.scan[pk[a]] + (int)in.scan[pk[b]] - 2 * IIP3_DBM;
                        if (pim - quiet >= 0 && pim - quiet > bestOver) {
                            bestOver = pim - quiet;
                            r.im = true, r.imF1 = fa, r.imF2 = fb;
                            r.imDbm = (int16_t)std::max(-200, std::min(50, pim));
                            r.imOver = (int16_t)std::min(200, bestOver);
                        }
                    }
            }
        }
    }
    r.sweeps = std::max<int16_t>(0, in.sweeps);

    // the power rating to look for: twice the transmit power, at least 1 W
    const int tx = std::max(-100, std::min(400, in.txOutTenths ? (int)in.txOutTenths : (int)in.txPower * 10));
    const float w = std::pow(10.0f, (float)tx / 100.0f) / 1000.0f * 2.0f;
    r.ratingW = w <= 1.0f ? 1.0f : std::ceil(w);

    r.suggestAgc = in.agcKnown && in.agcSecs == 0 && (r.level == Level::Elevated || r.level == Level::Noisy || r.gain == Gain::Overload || r.amp == Amp::Overload);

    r.suggestAmpOff = r.amp == Amp::Overload;

    // the verdict. The gain step only counts on a board with no amplifier ahead of the chip (see the top)
    const bool gainCounts = !r.lna && r.gain != Gain::Unknown;
    const bool testKnown = gainCounts || r.amp != Amp::Unknown;
    const bool overload = (gainCounts && r.gain == Gain::Overload) || r.amp == Amp::Overload;
    const bool signal = strong || r.im; // something outside the band a filter can take away
    const auto outsideNear = [&](float f) { return f >= NEAR_LO && f <= NEAR_HI; };
    bool near = strong && outsideNear(r.peakMhz);
    if (!strong && r.im) // a product: cutting either signal ends it; the one further from the band is the easier cut
        near = outsideNear(std::fabs(r.imF1 - 915.0f) > std::fabs(r.imF2 - 915.0f) ? r.imF1 : r.imF2);
    if (r.level == Level::Unknown && !r.scanned && !testKnown)
        r.verdict = Verdict::NeedData;
    else if ((r.level == Level::Quiet || r.level == Level::Unknown) && !overload && !signal)
        r.verdict = r.level == Level::Quiet ? Verdict::NoFilter : Verdict::Maybe;
    else if (signal && (overload || r.level != Level::Quiet))
        r.verdict = strong && r.peakIsolated && !r.im ? Verdict::Notch : near ? Verdict::Cavity : Verdict::WideBand;
    else if (r.level == Level::Noisy && !signal && !overload && r.scanned)
        r.verdict = Verdict::WontHelp;
    else
        r.verdict = Verdict::Maybe;

    // how sure: a full day of the floor, an overload test that counts, and a scan with at least one full background
    // sweep behind it, agreeing
    const int have = (r.samples >= FULL_DAY) + testKnown + (r.scanned && r.sweeps >= 1);
    const bool agree = !testKnown || (overload == signal) || r.verdict == Verdict::WontHelp;
    r.confidence = have == 3 && agree ? Confidence::High : have >= 2 && agree ? Confidence::Medium : Confidence::Low;
    return r;
}

int matchFilters(const Result &r, const Filter **out, int max)
{
    if (!out || max <= 0 || !(r.tuneMhz > 0))
        return 0;
    const bool wantCavity = r.verdict == Verdict::Cavity || r.verdict == Verdict::Notch;
    const bool wantWide = r.verdict == Verdict::WideBand;
    if (!wantCavity && !wantWide)
        return 0;
    int k = 0;
    for (const Filter &f : FILTERS)
        if (k < max && f.cavity == wantCavity && f.lo <= r.tuneMhz - 1.0f && f.hi >= r.tuneMhz + 1.0f)
            out[k++] = &f;
    return k;
}

const char *headline(Verdict v)
{
    switch (v) {
    case Verdict::NeedData: return "Not enough data yet";
    case Verdict::NoFilter: return "No filter needed";
    case Verdict::WideBand: return "A whole-band filter should help";
    case Verdict::Cavity: return "A cavity filter tuned to your channel";
    case Verdict::Notch: return "A notch filter (or a cavity) for one signal";
    case Verdict::WontHelp: return "A filter won't help here";
    case Verdict::Maybe: return "Maybe: check again later";
    }
    return "";
}

const char *confidenceName(Confidence c)
{
    return c == Confidence::High ? "high" : c == Confidence::Medium ? "medium" : "low";
}

void describe(const Result &r, char *out, size_t n, uint16_t *advice)
{
    if (advice)
        *advice = 0;
    if (!out || !n)
        return;
    out[0] = 0;
    Out o{out, n};
    o.add("%s (confidence: %s)\n", headline(r.verdict), confidenceName(r.confidence));

    if (r.median) {
        const char *lv = r.level == Level::Quiet ? "quiet" : r.level == Level::Noisy ? "noisy" : "elevated";
        if (r.samples)
            o.add("Noise floor: %d dBm typical, %d dBm worst (%s; %d readings)\n", r.median, r.p95, lv, r.samples);
        else
            o.add("Noise floor: %d dBm now (%s; one reading - leave the radio on a day for more)\n", r.median, lv);
    } else
        o.add("Noise floor: no readings yet\n");

    switch (r.amp) {
    case Amp::Overload:
        o.add("Amplifier test: with it on, the radio hears %d dB more than a clean amplifier can add - it is being overloaded\n",
              r.ampOver);
        break;
    case Amp::Clean: o.add("Amplifier test: on and in bypass agree with a clean amplifier (%+d dB)\n", r.ampOver); break;
    case Amp::Unknown: break;
    }
    if (r.lna && r.gain != Gain::Unknown)
        o.add("Gain test: not counted on this board - its receive amplifier sets the noise, so the chip's gain hardly moves it\n");
    else
        switch (r.gain) {
        case Gain::Overload: o.add("Gain test: the floor dropped %d dB with less gain - the receiver is being overloaded\n", -r.gainDelta); break;
        case Gain::External: o.add("Gain test: no change with less gain - the noise comes from outside the radio\n"); break;
        case Gain::ReceiverLimited: o.add("Gain test: the floor rose %d dB with less gain - normal for a quiet site\n", r.gainDelta); break;
        case Gain::Unknown:
            if (r.amp == Amp::Unknown)
                o.add("Gain test: not available on this radio\n");
            break;
        }

    if (r.scanned) {
        if (r.peakDbm >= STRONG_DBM)
            o.add("Scan: strongest signal outside the band at %.0f MHz, about %d dBm at the radio%s\n", r.peakMhz, r.peakDbm,
                  r.peakIsolated ? " (a single carrier)" : "");
        else
            o.add("Scan: nothing outside the band strong enough to overload the radio (%d dBm or more)\n", STRONG_DBM);
        if (r.sweeps > 0)
            o.add("(%d full sweeps of 860-960 MHz behind this; the node watches for 24 h after a check)\n", r.sweeps);
        else
            o.add("(one quick look; the node keeps watching for 24 h, so run it again later for a fuller answer)\n");
        if (r.im)
            o.add("Intermod: %.2f and %.2f MHz mix to land on your channel, about %d dB over the quiet level - cutting "
                  "either one ends it\n", r.imF1, r.imF2, r.imOver);
    } else
        o.add("Scan: not run\n");

    if (advice)
        *advice = (uint16_t)o.used;
    switch (r.verdict) {
    case Verdict::WideBand:
    case Verdict::Cavity:
    case Verdict::Notch:
        if (r.verdict == Verdict::Notch)
            o.add("What to get: a notch at %.0f MHz, or a cavity tuned to your channel\n", r.peakMhz);
        else if (r.verdict == Verdict::Cavity)
            o.add("What to get: a cavity bandpass tuned to %.3f MHz\n", r.tuneMhz);
        else
            o.add("What to get: a bandpass that passes all of 902-928 MHz\n");
        if (r.verdict == Verdict::Cavity)
            o.add("Tune / passband: must pass %.3f MHz with 1 MHz to spare; if your mesh changes channel, the cavity "
                  "has to be retuned\n", r.tuneMhz);
        else
            o.add("Tune / passband: must pass %.3f MHz with 1 MHz to spare\n", r.tuneMhz);
        if (r.rejectionOver)
            o.add("Rejection: more than 60 dB at %.0f MHz - a very strong signal: a cavity, and more distance from that "
                  "antenna if you can\n", r.peakMhz);
        else if (r.rejection)
            o.add("Rejection: about %u dB or more at %.0f MHz (to bring it under %d dBm; a rough tier)\n", (unsigned)r.rejection,
                  r.peakMhz, SAFE_DBM);
        o.add("Power rating: %.0f W or more (it carries your transmit too)\n", r.ratingW);
        break;
    case Verdict::NoFilter: o.add("A filter would only cost you 0.5-2.5 dB of hearing here.\n"); break;
    case Verdict::WontHelp:
        o.add("The noise is inside 902-928 MHz, where a filter passes it. Check the antenna, coax and connectors "
              "(corroded joints make their own noise) and other users nearby.\n");
        break;
    case Verdict::NeedData: o.add("Run the check, and leave the radio on for a day to build up the noise history.\n"); break;
    case Verdict::Maybe:
        if (r.amp == Amp::Overload && r.verdict == Verdict::Maybe)
            o.add("The amplifier is overloaded but nothing strong showed outside the band: the cause may be inside the band "
                  "(a filter won't help), a signal the watch hasn't caught yet, or the amplifier itself. Compare a day with "
                  "it off.\n");
        else
            o.add("Keep the radio on for a day and run the check again.\n");
        break;
    }
    if (r.suggestAmpOff)
        o.add("Try now: run with the receive amplifier off (the FEM LNA / fem rxgain setting) - an overloaded amplifier "
              "hurts more than it helps.\n");
    if (r.suggestAgc)
        o.add("Try first: the periodic AGC reset in the Radio settings - the MeshCore FAQ suggests it for a deaf radio.\n");

    const Filter *f[4];
    const int k = matchFilters(r, f, 4);
    if (k) {
        o.add("Measured filters that fit your channel:\n");
        for (int i = 0; i < k; i++)
            o.add("- %s (%.1f-%.1f MHz)\n", f[i]->name, f[i]->lo, f[i]->hi);
    } else if (r.verdict == Verdict::Cavity || r.verdict == Verdict::Notch)
        o.add("No measured cavity passes your channel yet: ask for one tuned to %.3f MHz, with its sweep.\n", r.tuneMhz);
    if (r.verdict == Verdict::WideBand || r.verdict == Verdict::Cavity || r.verdict == Verdict::Notch)
        o.add("Prove it: note the floor, the repeaters you hear and their SNR, fit the filter, and compare a day later at "
              "the same hours. Any clear SNR gain means it helps; its loss on transmit is the price.");
}

const char *verdictKey(Verdict v)
{
    switch (v) {
    case Verdict::NoFilter: return "nofilter";
    case Verdict::WideBand: return "wideband";
    case Verdict::Cavity: return "cavity";
    case Verdict::Notch: return "notch";
    case Verdict::WontHelp: return "wonthelp";
    case Verdict::Maybe: return "maybe";
    default: return "needdata";
    }
}

void brief(const Result &r, char line1[22], char line2[22])
{
    // each line is cut at 21 characters by snprintf; the longest here is 21
    switch (r.verdict) {
    case Verdict::NoFilter:
        snprintf(line1, 22, "No filter needed");
        snprintf(line2, 22, "Quiet site");
        break;
    case Verdict::WideBand:
        snprintf(line1, 22, "Whole-band filter");
        snprintf(line2, 22, "(passes 902-928 MHz)");
        break;
    case Verdict::Cavity:
        snprintf(line1, 22, "Cavity filter, tuned");
        if (r.tuneMhz > 0 && r.tuneMhz < 10000)
            snprintf(line2, 22, "to %.3f MHz", r.tuneMhz);
        else
            snprintf(line2, 22, "to your channel");
        break;
    case Verdict::Notch:
        if (r.peakMhz > 0 && r.peakMhz < 10000)
            snprintf(line1, 22, "Notch at %.0f MHz", r.peakMhz);
        else
            snprintf(line1, 22, "A notch filter");
        snprintf(line2, 22, "(or a cavity)");
        break;
    case Verdict::WontHelp:
        snprintf(line1, 22, "A filter won't help");
        snprintf(line2, 22, "Noise is in the band");
        break;
    case Verdict::Maybe:
        snprintf(line1, 22, "Not clear yet");
        snprintf(line2, 22, "Try again later");
        break;
    default:
        snprintf(line1, 22, "Not enough data yet");
        snprintf(line2, 22, "Leave it on a day");
        break;
    }
}

// ---- one check at a time
namespace
{
Report rep;
uint32_t askedAt = 0, lastRun = 0;
bool asked = false, ran = false;
} // namespace

Ask request(uint32_t ms, uint32_t *waitS)
{
    if (asked)
        return Ask::Already;
    if (ran && ms - lastRun < RUN_GAP_MS) {
        if (waitS)
            *waitS = (RUN_GAP_MS - (ms - lastRun) + 999) / 1000;
        return Ask::TooSoon;
    }
    asked = true;
    askedAt = ms;
    return Ask::Started;
}
bool pending() { return asked; }
uint32_t waitLeft(uint32_t ms) { return ran && ms - lastRun < RUN_GAP_MS ? (RUN_GAP_MS - (ms - lastRun) + 999) / 1000 : 0; }
bool due(uint32_t ms) { return asked && ms - askedAt >= 100; }
void finished(uint32_t ms, uint32_t unixNow)
{
    asked = false;
    ran = true;
    lastRun = ms;
    rep.done = true;
    rep.at = unixNow;
    rep.version++;
    rep.text[sizeof(rep.text) - 1] = 0;
}
Report &report() { return rep; }

void oledRows(char rows[8][22])
{
    for (int i = 0; i < 8; i++)
        rows[i][0] = 0;
    snprintf(rows[0], 22, "SITE CHECK");
    snprintf(rows[1], 22, "Testing: help us!");
    if (asked) {
        snprintf(rows[3], 22, "Listening...");
        snprintf(rows[4], 22, "about 2 seconds,");
        snprintf(rows[5], 22, "nothing is sent.");
    } else if (!rep.done) {
        snprintf(rows[3], 22, "Do I need a filter?");
        snprintf(rows[4], 22, "Listens ~2 s, sends");
        snprintf(rows[5], 22, "nothing.");
        snprintf(rows[7], 22, "Hold: run the check");
    } else {
        brief(rep.r, rows[2], rows[3]);
        snprintf(rows[4], 22, "Confidence: %s", confidenceName(rep.r.confidence));
        if (rep.radioBusy)
            snprintf(rows[5], 22, "Radio was busy");
        snprintf(rows[6], 22, "Details: web page");
        snprintf(rows[7], 22, "Hold: run again");
    }
}

} // namespace hxsite
