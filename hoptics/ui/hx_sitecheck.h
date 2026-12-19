// Hoptics-MC: the site check ("do I need a filter?"). MIT licence, see LICENSE.
//
// The radio measures, all receive-only (it never transmits for a test and puts its settings back):
//   A. its noise floor over the last 24 hours: Hoptics' own sampler (NoiseSampler), the median of about one reading a
//      second in each 5 minutes. Not MeshCore's floor: that one only accepts readings under its last value + 14 dB, so
//      after a jump of more than 14 dB it freezes or lags far behind, and it is clamped at -120 dBm,
//   B. an amplifier test, on boards whose receive amplifier can be switched off (Heltec V4.3 / V4-R8, KCT8103L): the
//      level with it on and in bypass. A clean amplifier can't make the level at the antenna worse; if it reads clearly
//      higher than Friis' formula allows, the amplifier is being overloaded (ampExcess()),
//   C. a gain step: the level in boosted and power-saving receive gain. Only counted on boards with no amplifier ahead
//      of the chip: behind 17-23 dB of amplification it moves the total noise figure by 0.05-0.3 dB,
//   D. a scan from 860 to 960 MHz on a 250 kHz grid (500 kHz slices, so they overlap). A check reads a quarter of the
//      grid at once (1 MHz steps, a different quarter each time); after a check the node keeps reading a few points a
//      minute for 24 hours (Watch), so pagers and other bursty signals are caught. A level counts when it is there now
//      or was seen on two separate sweeps (a car radio going past once doesn't decide the verdict),
//   E. intermodulation: two strong signals outside the band whose product 2f1 - f2 lands on the channel.
// analyze() turns those into a verdict, what to tune a filter to, how much rejection and power rating it needs, and
// which measured filters fit. Pure C++: no Arduino, no LVGL, tested on a PC.
//
// Where each threshold comes from (sources and checks: the "Hoptics Site Check - filter science, audit and accuracy
// plan" doc):
//  - noise floor: thermal noise in the channel, -174 dBm/Hz + 10 log10(bandwidth), plus the receiver's noise figure.
//    The SX1262's is about 6 dB: its data sheet sensitivity (-137 dBm at SF12, -124 dBm at SF7, 125 kHz) minus thermal
//    noise minus the demodulator's SNR limit (-20 / -7.5 dB) gives 6.0 / 6.5 dB. So -120 dBm at 62.5 kHz with no
//    amplifier. CSRA's MeshCore testing calls -115 to -120 quiet and -105 or higher noisy; the bands are kept as
//    floor + 8 dB and floor + 15 dB so they stay right at every bandwidth (noiseBands()).
//  - a "strong" signal is an absolute level at the chip: the SX1262 data sheet (DS.SX1261-2, table 3-8) gives an IIP3
//    of -5 dBm and 88 / 90 / 99 dB of blocking 1 / 2 / 10 MHz away (one unmodulated tone, SF12, the wanted signal 3 dB
//    over sensitivity), so overload starts between about -46 and -35 dBm; two tones at P dBm make an in-channel
//    product at 3P + 10 dBm, which reaches -120 dBm at P = -43 dBm. STRONG_DBM sits a little under that. Blocking
//    further than 10 MHz away is not published: the cell and pager bands are 17-42 MHz away, so this extrapolates.
//  - the near/far split: wide filter boards barely touch signals within ~30 MHz of the channel; a cavity is needed.
// What it cannot see: anything the board's own front-end filter has already removed, and the amplifier's own overload
// point (not published) except through the amplifier test. To be tuned from the community's test results.
#pragma once
#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>

namespace hxsite
{

constexpr int MAX_NOISE = 288; // 24 h of 5-minute samples

// the scan: 860..960 MHz on a 250 kHz grid. A check reads every 4th point (1 MHz steps, a different quarter each time,
// SCAN_POINTS of them); the Watch fills the rest in afterwards. Each point is a 500 kHz slice, so neighbours overlap
constexpr float SCAN_START = 860.0f, SCAN_STEP = 0.25f;
constexpr int GRID_POINTS = 401; // 860.00 .. 960.00
constexpr int MAX_SCAN = GRID_POINTS;
constexpr int QUICK_EVERY = 4;   // a check reads 1 point in 4
constexpr int SCAN_POINTS = 100; // ... 100 of them
constexpr float SCAN_SLICE = 0.5f; // MHz the radio hears at each point
// a signal outside the band this strong at the radio (dBm, all of it added up) can overload it; a filter should bring
// it down to SAFE_DBM
constexpr int STRONG_DBM = -50, SAFE_DBM = -60;

// A receive amplifier ahead of the radio chip raises every level the chip reads by its gain, and MeshCore does not
// take that off. Published figures (gain, noise figure):
//   Station G2            18.8 dB, 1.8 dB  (B&Q's wiki, "Ultra-Low Noise Figure LNA for LoRa")
//   Heltec V4 (GC1109)    17 dB,   2 dB    (Heltec's wiki, "LoRa 32 V4 receiver sensitivity issue discussed")
//   Heltec V4.3 / V4-R8   23 dB,   2 dB    (KCT8103L: Meshtastic's 23 dB correction, and bench readings of 21.5-23.5 dB;
//                                           its noise figure is not published: 2 dB is assumed, and 1 dB either way
//                                           moves the floor by 1 dB)
// So a perfectly quiet site reads about -105, -107 and -101 dBm on them at 62.5 kHz, not -120. The firmware says which
// amplifier is in the path right now (the Heltec's can be switched off): 0 dB = none.
void setBoardLna(float gainDb, float nfDb);
float boardLnaDb();
float boardLnaNf();
// the level the chip reads at a perfectly quiet site (dBm): thermal noise in a channel bwKHz wide (62.5 when unknown)
// plus the receiver's noise figure. The chip's own is about 6 dB (from its data sheet sensitivity, see the top); with
// an amplifier ahead of it, Friis' formula gives the pair's, and the amplifier's gain is added
int thermalFloor(float bwKHz, float lnaDb, float lnaNf);
inline int thermalFloor(float bwKHz) { return thermalFloor(bwKHz, boardLnaDb(), boardLnaNf()); }
// the noise-floor bands for that bandwidth: quiet at or under quietMax, noisy at or over noisyMin
void noiseBands(float bwKHz, int &quietMax, int &noisyMin, float lnaDb, float lnaNf);
inline void noiseBands(float bwKHz, int &quietMax, int &noisyMin) { noiseBands(bwKHz, quietMax, noisyMin, boardLnaDb(), boardLnaNf()); }
// the Station G2's setting feeds its amplifier: what leaves the socket, in tenths of a dBm, from B&Q's measurements
// for settings 6 to 19 (19 is 36.5 dBm, 4.47 W, on US915); any other setting is returned as it is (x 10)
int16_t g2OutputTenths(int8_t setting, float freqMhz);
// the Heltec V4's setting feeds its amplifier too: about 12 dB more comes out (MeshCore's board file: 10 gives 22 dBm;
// Heltec: 11 gives about 22), up to the 28 dBm the board is rated for. Tenths of a dBm
int16_t v4OutputTenths(int8_t setting);

// The amplifier test (B): offDbm with the amplifier in bypass, onDbm with it on, both as the chip reads them. Returns
// how many dB the "on" reading is above the most a clean amplifier of gainDb / nfDb could give (<= 0: it behaves).
// From the "off" reading: outside noise = off minus the chip's own noise (Friis), then on = gain + outside noise +
// the amplifier's own noise. Bypass loss and the gain's spread (21.5-23.5 dB measured) are why AMP_OVER is 4 dB.
float ampExcess(int offDbm, int onDbm, float bwKHz, float gainDb, float nfDb);
constexpr int AMP_OVER = 4;

// Hoptics' own noise sampler (A): one reading at a time while the radio listens; take() gives the median of what came
// in since the last take() and starts again. Half-dB bins from -140 to -20 dBm, so no readings are kept
struct NoiseSampler {
    static constexpr int BINS = 241;
    uint16_t bin[BINS] = {};
    uint32_t n = 0;
    void add(float dbm);
    // the median (dBm, rounded), or 0 if fewer than minN readings came in; clears either way
    int16_t take(uint32_t minN = 10);
};

// The 24-hour watch (D): after a check the node keeps reading the grid, a few points at a time, and keeps for each point
// the highest level, the latest, and on how many sweeps it was STRONG_DBM or more. Lives on the main loop: no lock
struct Watch {
    int16_t maxDbm[GRID_POINTS] = {};
    int16_t lastDbm[GRID_POINTS] = {};
    uint8_t strongSweeps[GRID_POINTS] = {};
    uint16_t cursor = 0;   // the next grid point the background reads
    uint16_t sweeps = 0;   // full passes of the grid so far
    uint8_t quickRuns = 0; // checks run (each reads a different quarter)
    uint32_t startMs = 0;
    bool on = false;
};
constexpr uint32_t WATCH_MS = 24UL * 3600UL * 1000UL;
constexpr uint32_t WATCH_EVERY_MS = 60000; // one chunk a minute
constexpr int WATCH_CHUNK = 8;             // points per chunk (~35 ms off the channel)
Watch &watch();
void watchStart(uint32_t ms); // a check ran: watch for 24 h (keeps what is there if a watch is still running)
bool watchActive(uint32_t ms);
// a reading of grid points first, first + every, ... (n of them)
void watchStore(int first, int every, const int16_t *dbm, int n);
// what analyze() should use for each grid point: the highest level if it was strong on 2+ sweeps, else the latest;
// 0 where nothing was read. Returns GRID_POINTS
int watchLevels(int16_t *out, int max);
// the next background chunk: the first grid point and how many (consecutive); moves the cursor on
int watchNextChunk(int &first);

struct Input {
    int16_t noise[MAX_NOISE] = {}; // noise floor samples (dBm), oldest first; 0 = no reading
    int nNoise = 0;
    bool hasGain = false;
    int16_t gainBoosted = 0, gainSaving = 0; // the floor (dBm) in each receive gain
    bool hasAmp = false;                     // the amplifier test ran
    int16_t ampOff = 0, ampOn = 0;           // the level (dBm) with the amplifier in bypass and on
    float ampGain = 0, ampNf = 0;            // that amplifier's gain and noise figure
    int16_t scan[MAX_SCAN] = {};             // dBm in a 500 kHz slice at scanStart + i * scanStep; 0 = not read
    int nScan = 0;
    float scanStart = SCAN_START, scanStep = SCAN_STEP;
    int16_t sweeps = 0;  // full background sweeps behind the scan
    float freq = 0;      // the radio's frequency (MHz)
    float bw = 0;        // its bandwidth (kHz); 0 = unknown, taken as 62.5
    float lnaDb = boardLnaDb(), lnaNf = boardLnaNf(); // a receive amplifier ahead of the chip (0: none)
    int8_t txPower = 22; // the transmit power setting (dBm)
    int16_t txOutTenths = 0; // what leaves the board after an amplifier, in tenths of a dBm; 0 = the same as txPower
    bool agcKnown = false;
    uint16_t agcSecs = 0; // MeshCore's periodic AGC reset (0 = off)
};

// back to the defaults above, built in place (no ~1.4 KB temporary on the stack, as `in = Input()` may make)
static_assert(std::is_trivially_destructible<Input>::value, "reset() rebuilds Input in place");
inline void reset(Input &in)
{
    in.~Input();
    ::new (static_cast<void *>(&in)) Input();
}

enum class Verdict : uint8_t {
    NeedData,  // nothing measured yet
    NoFilter,  // quiet site: a filter would only cost a little sensitivity
    WideBand,  // strong signals far from the band: a whole-band (902-928) bandpass board
    Cavity,    // strong signals close to the band edges: a cavity tuned to your channel
    Notch,     // one strong carrier and little else: a notch at that frequency (or a cavity)
    WontHelp,  // the noise is inside 902-928 MHz: no bandpass filter removes it
    Maybe,     // mixed signs: try the AGC reset, watch the floor, run the check again
};
enum class Confidence : uint8_t { Low, Medium, High };
enum class Level : uint8_t { Unknown, Quiet, Elevated, Noisy };
enum class Gain : uint8_t { Unknown, ReceiverLimited, External, Overload };
enum class Amp : uint8_t { Unknown, Clean, Overload };

struct Result {
    Verdict verdict = Verdict::NeedData;
    Confidence confidence = Confidence::Low;
    Level level = Level::Unknown;
    Gain gain = Gain::Unknown;
    bool lna = false; // the board has a receive amplifier ahead of the chip
    int16_t median = 0, p95 = 0; // noise floor (dBm), 0 = unknown
    int samples = 0;             // noise samples used
    int8_t gainDelta = 0;        // saving - boosted (dB)
    Amp amp = Amp::Unknown;
    int8_t ampOver = 0;          // dB over what a clean amplifier gives (the amplifier test)
    bool scanned = false;
    int16_t baseline = 0;  // median in-band level of the scan (dBm)
    float peakMhz = 0;     // the strongest signal outside 902-928 MHz
    int16_t peakExcess = 0; // how far above the in-band level it is (dB)
    int16_t peakDbm = 0;    // its level at the radio, a wide carrier's slices added up (dBm)
    int16_t quietMax = 0, noisyMin = 0; // the noise-floor bands used (dBm)
    bool peakIsolated = false;
    uint8_t rejection = 0;  // rejection the filter needs at peakMhz (dB, a rough tier)
    bool rejectionOver = false; // it needs more than 60 dB
    bool im = false;            // two signals outside the band make a product on the channel
    float imF1 = 0, imF2 = 0;   // 2 x imF1 - imF2 lands on the channel (MHz)
    int16_t imDbm = 0;          // the product's level at the chip (dBm)
    int16_t imOver = 0;         // how far above the chip's quiet level it is (dB)
    int16_t sweeps = 0;         // full background sweeps behind the scan (0: just this check's quarter)
    float tuneMhz = 0;      // what to tune it to: the radio's own frequency
    float ratingW = 0;      // power rating to look for (W): twice what the board puts out, a safety margin (our rule)
    bool suggestAgc = false; // the AGC reset is off: try it first
    bool suggestAmpOff = false; // the amplifier test found overload: run with it off ("fem rxgain") until it is fixed
};

Result analyze(const Input &in);

// filters with published VNA measurements (RF Index, MeshOregon); the passband is the measured -3 dB width
struct Filter {
    const char *name;
    float lo, hi; // MHz
    bool cavity;
};
// the measured filters that pass freq with at least 1 MHz to spare and are the kind the verdict asks for; returns how
// many were written to out (at most max)
int matchFilters(const Result &r, const Filter **out, int max);

// one short line for the verdict, and the full explanation (several lines); both always end in '\0', even when cut
const char *headline(Verdict v);
const char *confidenceName(Confidence c);
void describe(const Result &r, char *out, size_t n, uint16_t *advice = nullptr); // advice: where the "what to do" lines start

// the verdict in two lines of at most 21 characters, for the 128x64 screen of a bare Heltec board
void brief(const Result &r, char line1[22], char line2[22]);
const char *verdictKey(Verdict v); // a fixed word for the web page ("cavity", ...)

// ---- one check at a time, shared by the colour screen, the small screen and the web page. Everything here runs on
// the main loop (the web page asks through hxweb's queries), so it needs no lock
struct Report {
    bool done = false;     // a check has finished since start-up
    bool radioBusy = false; // neither the gain test nor the scan could run
    Result r;
    int16_t scan[MAX_SCAN] = {}; // what the scan read, for the page's chart
    int nScan = 0;
    int16_t gainBoosted = 0, gainSaving = 0;
    bool hasGain = false;
    bool hasAmp = false;
    int16_t ampOff = 0, ampOn = 0;
    uint32_t at = 0;      // when it finished (Unix time; 0: the node had no clock)
    uint32_t version = 0; // goes up with every finished check
    char text[1800] = "";
    uint16_t advice = 0; // where in it the "what to do" lines start
};
constexpr uint32_t RUN_GAP_MS = 30000; // between checks, whoever asks: each one takes the radio off the air ~2 s
enum class Ask : uint8_t { Started, Already, TooSoon };
// a check is wanted; TooSoon: waitS (if given) says how many seconds are left
Ask request(uint32_t ms, uint32_t *waitS = nullptr);
bool pending();          // asked and not yet run
uint32_t waitLeft(uint32_t ms); // seconds until another check may start (0: now)
bool due(uint32_t ms);   // asked at least 100 ms ago (long enough for "Checking..." to be drawn): run it now
void finished(uint32_t ms, uint32_t unixNow); // the runner has filled report(): it is done
Report &report();
// the small screen's Site check page: 8 rows of up to 21 characters
void oledRows(char rows[8][22]);

} // namespace hxsite
