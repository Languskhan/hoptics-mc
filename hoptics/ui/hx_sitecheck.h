// Hoptics-MC: the site check ("do I need a filter?"). MIT licence, see LICENSE.
//
// The radio measures three things, all receive-only (it never transmits for a test and puts its settings back):
//   A. its noise floor over the last 24 hours (the 5-minute history the charts already keep),
//   B. a gain step: the floor in boosted and in power-saving receive gain (SX1262 only),
//   C. a scan from 860 to 960 MHz: the signal level in a 500 kHz slice every 1 MHz.
// analyze() turns those into a verdict (no filter / which kind / a filter won't help), what to tune it to, how much
// rejection and power rating it needs, and which measured filters fit. Pure C++: no Arduino, no LVGL, tested on a PC.
//
// Where each threshold comes from:
//  - noise floor: thermal noise in the channel, -174 dBm/Hz + 10 log10(bandwidth) + a 6 dB receiver noise figure, is
//    -120 dBm at 62.5 kHz; CSRA's MeshCore testing calls -115 to -120 quiet and -105 or higher noisy there. The bands
//    are kept as floor + 8 dB and floor + 15 dB, so they stay right at every bandwidth (noiseBands()).
//  - a "strong" signal is an absolute level at the radio, not a level above the band: the SX1262 data sheet (Semtech
//    DS.SX1261-2, table 3-8) gives a third-order intercept of -5 dBm and 88 / 99 dB of blocking 1 / 10 MHz away from a
//    signal 3 dB over sensitivity. Two tones at P dBm make an in-channel product at 3P + 10 dBm, which reaches the
//    -120 dBm floor at P = -43 dBm; blocking starts between about -46 and -35 dBm. STRONG_DBM sits a little under that.
//  - the gain step: receiver theory (an overloaded front end gets quieter with less gain). It is a heuristic: there is
//    no published test of it on this chip, so it only ever supports the scan, and it is measured several times over.
//  - the near/far split: measured filters (wide boards reject 2-7 dB at 894 and 930 MHz, cavities 48-71 dB).
// What it cannot see: a carrier narrower than the gap between two scan slices (500 kHz every 1 MHz), and anything a
// board's own front-end filter has already removed. To be tuned from the community's test results.
#pragma once
#include <cstddef>
#include <cstdint>

namespace hxsite
{

constexpr int MAX_NOISE = 288; // 24 h of 5-minute samples
constexpr int MAX_SCAN = 128;

// the scan the radio runs (UITask::siteScan): 860..960 MHz in 1 MHz steps
constexpr float SCAN_START = 860.0f, SCAN_STEP = 1.0f;
constexpr int SCAN_POINTS = 101;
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
// plus the receiver's noise figure. The chip's own is 6 dB (the figure B&Q and Heltec both use for the SX1262); with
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

struct Input {
    int16_t noise[MAX_NOISE] = {}; // noise floor samples (dBm), oldest first; 0 = no reading
    int nNoise = 0;
    bool hasGain = false;
    int16_t gainBoosted = 0, gainSaving = 0; // the floor (dBm) in each receive gain
    int16_t scan[MAX_SCAN] = {};             // dBm in a 500 kHz slice at scanStart + i * scanStep
    int nScan = 0;
    float scanStart = SCAN_START, scanStep = SCAN_STEP;
    float freq = 0;      // the radio's frequency (MHz)
    float bw = 0;        // its bandwidth (kHz); 0 = unknown, taken as 62.5
    float lnaDb = boardLnaDb(), lnaNf = boardLnaNf(); // a receive amplifier ahead of the chip (0: none)
    int8_t txPower = 22; // the transmit power setting (dBm)
    int16_t txOutTenths = 0; // what leaves the board after an amplifier, in tenths of a dBm; 0 = the same as txPower
    bool agcKnown = false;
    uint16_t agcSecs = 0; // MeshCore's periodic AGC reset (0 = off)
};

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

struct Result {
    Verdict verdict = Verdict::NeedData;
    Confidence confidence = Confidence::Low;
    Level level = Level::Unknown;
    Gain gain = Gain::Unknown;
    bool lna = false; // the board has a receive amplifier ahead of the chip
    int16_t median = 0, p95 = 0; // noise floor (dBm), 0 = unknown
    int samples = 0;             // noise samples used
    int8_t gainDelta = 0;        // saving - boosted (dB)
    bool scanned = false;
    int16_t baseline = 0;  // median in-band level of the scan (dBm)
    float peakMhz = 0;     // the strongest signal outside 902-928 MHz
    int16_t peakExcess = 0; // how far above the in-band level it is (dB)
    int16_t peakDbm = 0;    // its level at the radio, a wide carrier's slices added up (dBm)
    int16_t quietMax = 0, noisyMin = 0; // the noise-floor bands used (dBm)
    bool peakIsolated = false;
    uint8_t rejection = 0;  // rejection the filter needs at peakMhz (dB, a rough tier)
    float tuneMhz = 0;      // what to tune it to: the radio's own frequency
    float ratingW = 0;      // power rating to look for (W): twice what the board puts out, a safety margin (our rule)
    bool suggestAgc = false; // the AGC reset is off: try it first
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
void describe(const Result &r, char *out, size_t n);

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
    uint32_t at = 0;      // when it finished (Unix time; 0: the node had no clock)
    uint32_t version = 0; // goes up with every finished check
    char text[1400] = "";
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
