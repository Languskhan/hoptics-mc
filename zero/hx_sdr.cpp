// Hoptics Zero: the RTL-SDR waterfall (see hx_sdr.h). MIT licence, see LICENSE.
#include "hx_sdr.h"
#include "zero_paths.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

namespace hz
{
namespace
{
constexpr int kLinesPerSec = 10, kFftsPerLine = 16;
const std::string kBundled = libDir() + "/rtl_sdr";

std::string readSmall(const std::string &path)
{
    char b[16] = {};
    const int f = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (f < 0)
        return "";
    const ssize_t n = ::read(f, b, sizeof(b) - 1);
    ::close(f);
    return n > 0 ? std::string(b, (size_t)n) : "";
}


// every RTL2832U stick the RTL-SDR Blog drivers know (their known_devices table, V1.4.1): the RTL-SDR Blog V3, V4 and
// V4 Lite and most others are 0bda:2838, the rest are DVB-T and DAB sticks from Terratec, Nooelec's OEMs and the like
const uint16_t kSticks[][2] = {
    {0x0bda, 0x2832},
    {0x0bda, 0x2838},
    {0x0413, 0x6680},
    {0x0413, 0x6f0f},
    {0x0458, 0x707f},
    {0x0ccd, 0x00a9},
    {0x0ccd, 0x00b3},
    {0x0ccd, 0x00b4},
    {0x0ccd, 0x00b5},
    {0x0ccd, 0x00b7},
    {0x0ccd, 0x00b8},
    {0x0ccd, 0x00b9},
    {0x0ccd, 0x00c0},
    {0x0ccd, 0x00c6},
    {0x0ccd, 0x00d3},
    {0x0ccd, 0x00d7},
    {0x0ccd, 0x00e0},
    {0x1554, 0x5020},
    {0x15f4, 0x0131},
    {0x15f4, 0x0133},
    {0x185b, 0x0620},
    {0x185b, 0x0650},
    {0x185b, 0x0680},
    {0x1b80, 0xd393},
    {0x1b80, 0xd394},
    {0x1b80, 0xd395},
    {0x1b80, 0xd397},
    {0x1b80, 0xd398},
    {0x1b80, 0xd39d},
    {0x1b80, 0xd3a4},
    {0x1b80, 0xd3a8},
    {0x1b80, 0xd3af},
    {0x1b80, 0xd3b0},
    {0x1d19, 0x1101},
    {0x1d19, 0x1102},
    {0x1d19, 0x1103},
    {0x1d19, 0x1104},
    {0x1f4d, 0xa803},
    {0x1f4d, 0xb803},
    {0x1f4d, 0xc803},
    {0x1f4d, 0xd286},
    {0x1f4d, 0xd803},
};
} // namespace

// "0bda\n" from /sys: exactly four hex digits, then nothing or a newline
bool Sdr::usbId(const std::string &t, uint16_t &out)
{
    if (t.size() < 4 || (t.size() > 4 && !(t.size() == 5 && t[4] == '\n')))
        return false;
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        const char c = t[i];
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0)
            return false;
        v = v * 16 + (unsigned)d;
    }
    out = (uint16_t)v;
    return true;
}

bool Sdr::knownStick(uint16_t vendor, uint16_t product)
{
    for (const auto &k : kSticks)
        if (k[0] == vendor && k[1] == product)
            return true;
    return false;
}

bool Sdr::donglePresent()
{
    DIR *d = opendir("/sys/bus/usb/devices");
    if (!d)
        return false;
    bool found = false;
    while (dirent *e = readdir(d)) {
        if (e->d_name[0] == '.' || strchr(e->d_name, ':'))
            continue; // interfaces ("1-1:1.0"), not devices
        const std::string base = std::string("/sys/bus/usb/devices/") + e->d_name + "/";
        uint16_t v, p;
        if (usbId(readSmall(base + "idVendor"), v) && usbId(readSmall(base + "idProduct"), p) && knownStick(v, p)) {
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

void Sdr::prepare(int sampleRate)
{
    rate = sampleRate;
    if (win.empty()) { // the Hann window and the FFT's tables, once
        win.resize(kBins);
        cosT.resize(kBins / 2);
        sinT.resize(kBins / 2);
        rev.resize(kBins);
        for (int i = 0; i < kBins; i++)
            win[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * i / (kBins - 1));
        for (int i = 0; i < kBins / 2; i++) {
            cosT[i] = cosf(2 * (float)M_PI * i / kBins);
            sinT[i] = -sinf(2 * (float)M_PI * i / kBins);
        }
        int bits = 0;
        while ((1 << bits) < kBins)
            bits++;
        for (int i = 0; i < kBins; i++) {
            int r = 0;
            for (int b = 0; b < bits; b++)
                r |= ((i >> b) & 1) << (bits - 1 - b);
            rev[i] = (uint16_t)r;
        }
        acc.assign(kBins, 0.f);
    }
    // FFT one block in `every`, kFftsPerLine of them averaged to a line, kLinesPerSec lines a second
    const uint32_t blocksPerSec = (uint32_t)(std::max(rate, kBins) / kBins);
    every = std::max<uint32_t>(1, blocksPerSec / (kLinesPerSec * kFftsPerLine));
    avgN = kFftsPerLine;
    avgHave = 0;
    have = 0;
    skip = 0;
    std::fill(acc.begin(), acc.end(), 0.f);
}

bool Sdr::start(double centerMHz, int sampleRate, double gainDb)
{
    stop();
    if (!(centerMHz >= 24 && centerMHz <= 1766) || sampleRate < 250000 || sampleRate > 2400000 ||
        !(gainDb >= 0 && gainDb <= 50)) {
        status = "SDR: settings out of range";
        return false;
    }
    center = centerMHz;
    rate = sampleRate;
    gain = gainDb;
    prepare(sampleRate);

    // rtl_sdr -f HZ -s RATE -g DB -  (numbers we made, argv only: no shell)
    char f[24], s[16], g[16];
    snprintf(f, sizeof(f), "%.0f", centerMHz * 1e6);
    snprintf(s, sizeof(s), "%d", sampleRate);
    snprintf(g, sizeof(g), "%.1f", gainDb);
    // Hoptics' own rtl_sdr (the RTL-SDR Blog drivers, built in: V3, V4, V4 Lite and the rest), else the system's
    const char *argv[] = {kBundled.c_str(), "-f", f, "-s", s, "-g", g, "-", nullptr};
    int out[2], er[2];
    if (pipe2(out, O_CLOEXEC | O_NONBLOCK) != 0)
        return false;
    if (pipe2(er, O_CLOEXEC | O_NONBLOCK) != 0) {
        ::close(out[0]);
        ::close(out[1]);
        return false;
    }
    fcntl(out[0], F_SETPIPE_SZ, 1 << 20); // room for a slow frame (best effort)
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, out[1], 1);
    posix_spawn_file_actions_adddup2(&fa, er[1], 2);
    char *envp[] = {const_cast<char *>("PATH=/usr/local/bin:/usr/bin:/bin"), nullptr};
    pid_t p;
    int rc = posix_spawn(&p, kBundled.c_str(), &fa, nullptr, const_cast<char *const *>(argv), envp);
    if (rc != 0) {
        argv[0] = "rtl_sdr";
        rc = posix_spawnp(&p, argv[0], &fa, nullptr, const_cast<char *const *>(argv), envp);
    }
    posix_spawn_file_actions_destroy(&fa);
    ::close(out[1]);
    ::close(er[1]);
    if (rc != 0) {
        ::close(out[0]);
        ::close(er[0]);
        status = "SDR: rtl_sdr missing (run the installer again)";
        return false;
    }
    pid = p;
    fd = out[0];
    errFd = er[0];
    err.clear();
    status.clear();
    return true;
}

void Sdr::stop()
{
    if (pid > 0) {
        kill(pid, SIGTERM);
        int st;
        for (int i = 0; i < 50 && waitpid(pid, &st, WNOHANG) == 0; i++)
            usleep(10000);
        if (waitpid(pid, &st, WNOHANG) == 0) {
            kill(pid, SIGKILL);
            waitpid(pid, &st, 0);
        }
    }
    pid = -1;
    if (fd >= 0)
        ::close(fd);
    if (errFd >= 0)
        ::close(errFd);
    fd = errFd = -1;
}

void Sdr::pollFds(std::vector<int> &out) const
{
    if (fd >= 0)
        out.push_back(fd);
}

void Sdr::reapChild()
{
    int st;
    if (pid > 0 && waitpid(pid, &st, WNOHANG) == pid) {
        pid = -1;
        stop();
        // its last line of complaint, printable only
        std::string last;
        for (size_t i = 0, b = 0; i <= err.size(); i++)
            if (i == err.size() || err[i] == '\n') {
                if (i > b + 1)
                    last = err.substr(b, i - b);
                b = i + 1;
            }
        for (char &c : last)
            if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7E)
                c = '?';
        if (err.find("usb_claim_interface") != std::string::npos || err.find("Kernel driver is active") != std::string::npos)
            status = "SDR busy: the TV-tuner driver has the stick. Unplug it and plug it in again";
        else if (err.find("No supported devices found") != std::string::npos)
            status = "SDR: no RTL-SDR stick found (rtl_test lists what it sees)";
        else
            status = "SDR stopped" + (last.empty() ? std::string() : ": " + last.substr(0, 80));
    }
}

void Sdr::poll()
{
    if (errFd >= 0) {
        char b[256];
        for (ssize_t n; (n = ::read(errFd, b, sizeof(b))) > 0;)
        {
            err.append(b, (size_t)n);
            if (err.size() > 2048)
                err.erase(0, err.size() - 2048);
        }
    }
    if (fd >= 0) {
        static uint8_t b[65536];
        // at most ~1 MB a call, so a stream can't hold up the screens
        for (int i = 0; i < 16; i++) {
            const ssize_t n = ::read(fd, b, sizeof(b));
            if (n <= 0)
                break;
            feed(b, (size_t)n);
        }
    }
    reapChild();
}

void Sdr::fft(float *re, float *im) const
{
    for (int i = 0; i < kBins; i++)
        if (i < rev[i]) {
            std::swap(re[i], re[rev[i]]);
            std::swap(im[i], im[rev[i]]);
        }
    for (int len = 2; len <= kBins; len <<= 1) {
        const int half = len / 2, step = kBins / len;
        for (int i = 0; i < kBins; i += len)
            for (int j = 0; j < half; j++) {
                const float wr = cosT[j * step], wi = sinT[j * step];
                const int a = i + j, b = a + half;
                const float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] += tr;
                im[a] += ti;
            }
    }
}

void Sdr::feed(const uint8_t *p, size_t n)
{
    if (win.empty()) // not prepared
        return;
    while (n) {
        const size_t take = std::min(n, sizeof(block) - have);
        memcpy(block + have, p, take);
        have += take;
        p += take;
        n -= take;
        if (have < sizeof(block))
            break;
        have = 0;
        if (skip) {
            skip--;
            continue;
        }
        skip = every - 1;
        float re[kBins], im[kBins];
        // 8-bit offset binary; the block's own average taken off, which removes the stick's DC offset
        float mi = 0, mq = 0;
        for (int i = 0; i < kBins; i++) {
            mi += block[2 * i];
            mq += block[2 * i + 1];
        }
        mi /= kBins;
        mq /= kBins;
        for (int i = 0; i < kBins; i++) {
            re[i] = (block[2 * i] - mi) / 128.f * win[i];
            im[i] = (block[2 * i + 1] - mq) / 128.f * win[i];
        }
        fft(re, im);
        for (int i = 0; i < kBins; i++) // swap halves: the lowest frequency first, the tuned one in the middle
            acc[(i + kBins / 2) % kBins] += re[i] * re[i] + im[i] * im[i];
        if (++avgHave < avgN)
            continue;
        float db[kBins];
        for (int i = 0; i < kBins; i++)
            db[i] = 10.f * log10f(acc[i] / (float)avgN + 1e-12f);
        // what's left of the stick's spike at the tuned frequency: three slices, filled in from their neighbours
        const int c = kBins / 2;
        db[c - 1] = db[c] = db[c + 1] = 0.5f * (db[c - 2] + db[c + 2]);
        // noise floor: the 20th percentile of the line
        float tmp[kBins];
        memcpy(tmp, db, sizeof(tmp));
        std::nth_element(tmp, tmp + kBins / 5, tmp + kBins);
        const float floor = tmp[kBins / 5];
        std::fill(acc.begin(), acc.end(), 0.f);
        avgHave = 0;
        if (onLine)
            onLine(db, kBins, floor);
    }
}
} // namespace hz
