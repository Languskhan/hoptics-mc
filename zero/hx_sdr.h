// Hoptics Zero: an RTL-SDR waterfall. rtl_sdr (Hoptics' own, from the RTL-SDR Blog drivers) runs as a child process, tuned to the mesh
// frequency, and sends raw 8-bit I/Q down a pipe. This turns it into lines of signal power across the band, about ten a
// second, for the TV dashboard and the Zero's own screen. The bytes are only ever numbers to add up: there is nothing
// in them to parse. MIT licence, see LICENSE.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace hz
{
class Sdr
{
  public:
    static constexpr int kBins = 1024; // FFT size: the band split into this many slices
    ~Sdr() { stop(); }
    // starts rtl_sdr at centre (MHz), rate samples a second, gain in dB (0: the dongle's automatic gain)
    bool start(double centerMHz, int rate, double gainDb);
    void stop();
    bool running() const { return pid > 0; }
    void pollFds(std::vector<int> &out) const;
    void poll(); // reads what rtl_sdr sent; notices when it stops (unplugged, say: status says why)
    // raw I/Q bytes (I, Q, I, Q ...), as rtl_sdr sends them; prepare() first (start() does). For tests and the fuzzer
    void prepare(int sampleRate);
    void feed(const uint8_t *p, size_t n);
    // a finished line: power in dB for each slice, lowest frequency first, and the noise floor estimate
    std::function<void(const float *db, int n, float floor)> onLine;
    static bool donglePresent(); // an RTL2832U stick on USB (from /sys, no USB access needed)
    static bool knownStick(uint16_t vendor, uint16_t product); // a USB id the RTL-SDR drivers can open
    static bool usbId(const std::string &sysfs, uint16_t &out); // "0bda\n" (four hex digits) to 0x0bda
    double center = 0;          // MHz
    int rate = 0;               // samples a second (the width shown, in Hz)
    std::string status;         // for the screens: why it isn't running

  private:
    void fft(float *re, float *im) const;
    void reapChild();
    int pid = -1, fd = -1, errFd = -1;
    double gain = 0;
    std::vector<float> win, cosT, sinT, acc;
    std::vector<uint16_t> rev;
    uint8_t block[2 * kBins];
    size_t have = 0;     // bytes in block
    uint32_t skip = 0;   // blocks to skip before the next FFT
    uint32_t every = 1;  // FFT one block in this many (the rest are read and dropped)
    uint32_t avgN = 1, avgHave = 0;
    std::string err;     // rtl_sdr's last words (stderr), for status
};
} // namespace hz
