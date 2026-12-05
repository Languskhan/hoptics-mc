// Hoptics Radio: the small part of the Arduino API that MeshCore's companion code uses, on Linux.
// Time from CLOCK_MONOTONIC, random numbers from the kernel (getrandom), log lines to stderr (the journal).
// MIT licence, see LICENSE.
#pragma once
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>

#ifndef ARDUINO_LINUX_SHIM
#define ARDUINO_LINUX_SHIM 1
#endif

typedef uint8_t byte;
typedef bool boolean;

#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define RISING 1
#define FALLING 2
#define CHANGE 3
#define DEC 10
#define HEX 16

#ifndef PI
#define PI 3.14159265358979323846
#endif
#define DEG_TO_RAD 0.017453292519943295
#define RAD_TO_DEG 57.29577951308232

#define F(s) (s)
#define PSTR(s) (s)

template <class T, class L, class H> inline T constrain(T v, L lo, H hi) { return v < (T)lo ? (T)lo : (v > (T)hi ? (T)hi : v); }
using std::max;
using std::min;

unsigned long millis();
unsigned long micros();
void delay(unsigned long ms);
void delayMicroseconds(unsigned int us);
inline void yield() {}

// random(): from the kernel's generator, never a predictable seed. randomSeed() is accepted and ignored.
long random(long howbig);
long random(long howsmall, long howbig);
inline void randomSeed(unsigned long) {}
// fills dest from the kernel's generator (getrandom); never fails silently: aborts if the kernel can't give bytes
void hr_random_bytes(uint8_t *dest, size_t n);

// GPIO through the Arduino calls is not used on the Zero (RadioLib talks to the pins through its own HAL);
// these exist so shared MeshCore headers compile, and do nothing.
inline void pinMode(uint32_t, uint8_t) {}
inline void digitalWrite(uint32_t, uint8_t) {}
inline int digitalRead(uint32_t) { return 0; }

char *ltoa(long value, char *buf, int base);

class Print
{
  public:
    virtual ~Print() {}
    virtual size_t write(uint8_t c) = 0;
    virtual size_t write(const uint8_t *p, size_t n)
    {
        size_t k = 0;
        while (k < n && write(p[k]))
            k++;
        return k;
    }
    size_t write(const char *s) { return s ? write((const uint8_t *)s, strlen(s)) : 0; }
    size_t print(const char *s) { return write(s); }
    size_t print(char c) { return write((uint8_t)c); }
    size_t print(int v, int base = DEC) { return print((long)v, base); }
    size_t print(unsigned v, int base = DEC) { return print((unsigned long)v, base); }
    size_t print(long v, int base = DEC)
    {
        char b[24];
        snprintf(b, sizeof b, base == HEX ? "%lx" : "%ld", v);
        return write(b);
    }
    size_t print(unsigned long v, int base = DEC)
    {
        char b[24];
        snprintf(b, sizeof b, base == HEX ? "%lx" : "%lu", v);
        return write(b);
    }
    size_t print(double v, int digits = 2)
    {
        char b[48];
        snprintf(b, sizeof b, "%.*f", digits < 0 ? 0 : (digits > 8 ? 8 : digits), v);
        return write(b);
    }
    size_t println() { return write("\n"); }
    template <class T> size_t println(T v) { return print(v) + println(); }
    template <class T> size_t println(T v, int f) { return print(v, f) + println(); }
    size_t printf(const char *fmt, ...) __attribute__((format(printf, 2, 3)))
    {
        char b[256];
        va_list ap;
        va_start(ap, fmt);
        int n = vsnprintf(b, sizeof b, fmt, ap);
        va_end(ap);
        if (n < 0)
            return 0;
        return write((const uint8_t *)b, (size_t)n < sizeof b ? (size_t)n : sizeof b - 1);
    }
};

class Stream : public Print
{
  public:
    virtual int available() { return 0; }
    virtual int read() { return -1; }
    virtual int peek() { return -1; }
    virtual void flush() {}
    virtual size_t readBytes(uint8_t *p, size_t n)
    {
        size_t k = 0;
        int c;
        while (k < n && (c = read()) >= 0)
            p[k++] = (uint8_t)c;
        return k;
    }
    size_t readBytes(char *p, size_t n) { return readBytes((uint8_t *)p, n); }
};

// Serial: log output to stderr, which systemd puts in the journal. Nothing is ever read from it.
class HrLogSerial : public Stream
{
  public:
    void begin(unsigned long) {}
    size_t write(uint8_t c) override { return fputc(c, stderr) == EOF ? 0 : 1; }
    size_t write(const uint8_t *p, size_t n) override { return fwrite(p, 1, n, stderr); }
    using Print::write;
    operator bool() const { return true; }
};
extern HrLogSerial Serial;

// RadioLib talks to the radio through hr_hal (Linux spidev), never through this class. It exists only so MeshCore's
// radio headers, which mention SPIClass, compile.
class SPIClass
{
  public:
    void begin(int = -1, int = -1, int = -1, int = -1) {}
};
