// Hoptics Radio: board, clock and the Arduino shim's functions (see hr_board.h, shim/Arduino.h).
// MIT licence, see LICENSE.
#include "hr_board.h"
#include <cerrno>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <sys/random.h>
#include <unistd.h>

HrLogSerial Serial;

static uint64_t monoNs()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
static uint64_t startNs() // first use, not static-init order, sets the zero point
{
    static const uint64_t s = monoNs();
    return s;
}

static uint64_t sinceStartNs()
{
    const uint64_t s = startNs(); // first, so "now" is never read before the zero point is set
    const uint64_t n = monoNs();
    return n > s ? n - s : 0;
}

unsigned long millis() { return (unsigned long)(sinceStartNs() / 1000000ull); }
unsigned long micros() { return (unsigned long)(sinceStartNs() / 1000ull); }

void delay(unsigned long ms)
{
    struct timespec ts = {(time_t)(ms / 1000), (long)((ms % 1000) * 1000000L)};
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
}

void delayMicroseconds(unsigned int us)
{
    struct timespec ts = {(time_t)(us / 1000000), (long)((us % 1000000) * 1000L)};
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
}

void hr_random_bytes(uint8_t *dest, size_t n)
{
    size_t done = 0;
    while (done < n) {
        ssize_t k = getrandom(dest + done, n - done, 0);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0) {
            fprintf(stderr, "[radio] the kernel's random number generator failed: stopping\n");
            abort(); // never fall back to predictable numbers: keys and nonces depend on these
        }
        done += (size_t)k;
    }
}

// a uniform number in [0, range) with no modulo bias
static uint64_t uniform(uint64_t range)
{
    if (range <= 1)
        return 0;
    uint64_t limit = UINT64_MAX - (UINT64_MAX % range), v;
    do {
        hr_random_bytes((uint8_t *)&v, sizeof v);
    } while (v >= limit);
    return v % range;
}

long random(long howbig) { return howbig <= 0 ? 0 : (long)uniform((uint64_t)howbig); }
long random(long howsmall, long howbig)
{
    if (howsmall >= howbig)
        return howsmall;
    return howsmall + (long)uniform((uint64_t)howbig - (uint64_t)howsmall);
}

char *ltoa(long value, char *buf, int base)
{
    if (!buf)
        return buf;
    if (base == 16)
        sprintf(buf, "%lx", value);
    else
        sprintf(buf, "%ld", value);
    return buf;
}

namespace hr
{

uint32_t SystemClock::getCurrentTime()
{
    int64_t t = (int64_t)time(nullptr) + offset;
    if (t < 0)
        t = 0;
    if (t > 0xFFFFFFFFll)
        t = 0xFFFFFFFFll;
    return (uint32_t)t;
}

void SystemClock::setCurrentTime(uint32_t t) { offset = (int64_t)t - (int64_t)time(nullptr); }

float ZeroBoard::getMCUTemperature()
{
    int fd = open("/sys/class/thermal/thermal_zone0/temp", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return NAN;
    char b[16] = {0};
    ssize_t n = read(fd, b, sizeof b - 1);
    close(fd);
    if (n <= 0)
        return NAN;
    long m = strtol(b, nullptr, 10); // millidegrees
    if (m < -40000 || m > 150000)
        return NAN;
    return (float)m / 1000.0f;
}

uint16_t ZeroBoard::getBattMilliVolts()
{
    unsigned long now = millis();
    if (readOnce && now - lastRead < 30000)
        return lastMv;
    readOnce = true;
    lastRead = now;
    lastMv = 0;
    DIR *d = opendir("/sys/class/power_supply");
    if (!d)
        return 0;
    struct dirent *e;
    while ((e = readdir(d)) != nullptr) {
        if (e->d_name[0] == '.' || strlen(e->d_name) > 64)
            continue;
        std::string base = std::string("/sys/class/power_supply/") + e->d_name;
        char type[16] = {0};
        int fd = open((base + "/type").c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0)
            continue;
        ssize_t n = read(fd, type, sizeof type - 1);
        close(fd);
        if (n <= 0 || strncmp(type, "Battery", 7) != 0)
            continue;
        char v[24] = {0};
        fd = open((base + "/voltage_now").c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0)
            continue;
        n = read(fd, v, sizeof v - 1);
        close(fd);
        if (n <= 0)
            continue;
        long uv = strtol(v, nullptr, 10); // microvolts
        if (uv > 2000000 && uv < 5000000) {
            lastMv = (uint16_t)(uv / 1000);
            break;
        }
    }
    closedir(d);
    return lastMv;
}

} // namespace hr


// MeshCore 1.19 declares LocationProvider::sendSentence() without defining it (the boards' GPS classes override it).
// The ESP32 builds have no RTTI, so nothing needs it there; here CommonGpsPrefs pulls in the class's type info, which
// the compiler puts next to that function. The Zero has no GPS on this link, so it does nothing.
#include <helpers/sensors/LocationProvider.h>
void LocationProvider::sendSentence(const char *) {}
