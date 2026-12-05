// Hoptics Radio: RadioLib's hardware layer on Linux (see hr_hal.h). MIT licence, see LICENSE.
#include "hr_hal.h"
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace hr
{

// GpioModeInput 0, Output 1, LevelLow 0, High 1, Rising 1, Falling 2
LinuxHal::LinuxHal() : RadioLibHal(0, 1, 0, 1, 1, 2) {}
LinuxHal::~LinuxHal() { close(); }

static uint64_t nowNs()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

bool LinuxHal::open(const std::string &spidev, const std::string &gpiochip, const CapPins &pins, uint32_t spiHz, std::string &err)
{
    close();
    spiFd = ::open(spidev.c_str(), O_RDWR | O_CLOEXEC);
    if (spiFd < 0) {
        err = spidev + ": " + strerror(errno);
        return false;
    }
    uint8_t mode = SPI_MODE_0, bits = 8;
    spiSpeed = spiHz;
    if (ioctl(spiFd, SPI_IOC_WR_MODE, &mode) < 0 || ioctl(spiFd, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0 ||
        ioctl(spiFd, SPI_IOC_WR_MAX_SPEED_HZ, &spiSpeed) < 0) {
        err = spidev + ": can't set SPI mode: " + strerror(errno);
        close();
        return false;
    }
    chipFd = ::open(gpiochip.c_str(), O_RDWR | O_CLOEXEC);
    if (chipFd < 0) {
        err = gpiochip + ": " + strerror(errno);
        close();
        return false;
    }
    rst.offset = pins.reset;
    busy.offset = pins.busy;
    dio1.offset = pins.dio1;
    // RESET starts high (radio running), BUSY and DIO1 are inputs. Each claimed on its own, so a busy one is named.
    struct {
        Line *l;
        bool out;
        const char *name;
    } want[3] = {{&rst, true, "RESET"}, {&busy, false, "BUSY"}, {&dio1, false, "DIO1"}};
    for (auto &w : want)
        if (!request(*w.l, w.out, false, w.out)) {
            int e = errno;
            err = gpiochip + ": can't claim GPIO" + std::to_string(w.l->offset) + " (the cap's " + w.name + "): " + strerror(e) +
                  (e == EBUSY ? " (another program or a kernel driver has it: sudo cat /sys/kernel/debug/gpio)" : "");
            close();
            return false;
        }
    return true;
}

void LinuxHal::close()
{
    for (Line *l : {&rst, &busy, &dio1})
        if (l->fd >= 0) {
            ::close(l->fd);
            l->fd = -1;
        }
    if (chipFd >= 0)
        ::close(chipFd);
    if (spiFd >= 0)
        ::close(spiFd);
    chipFd = spiFd = -1;
    irqCb = nullptr;
}

LinuxHal::Line *LinuxHal::lineFor(uint32_t pin)
{
    if (pin == RADIOLIB_NC)
        return nullptr;
    if (rst.fd >= 0 && pin == rst.offset)
        return &rst;
    if (busy.fd >= 0 && pin == busy.offset)
        return &busy;
    if (dio1.fd >= 0 && pin == dio1.offset)
        return &dio1;
    return nullptr; // not one of the radio's pins: never touched
}

bool LinuxHal::request(Line &l, bool output, bool edge, bool high)
{
    if (chipFd < 0)
        return false;
    if (l.fd >= 0) { // already ours: change its settings in place, so the pin is never let go
        struct gpio_v2_line_config cfg;
        memset(&cfg, 0, sizeof cfg);
        cfg.flags = output ? GPIO_V2_LINE_FLAG_OUTPUT : (GPIO_V2_LINE_FLAG_INPUT | (edge ? GPIO_V2_LINE_FLAG_EDGE_RISING : 0));
        if (output) {
            cfg.num_attrs = 1;
            cfg.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
            cfg.attrs[0].attr.values = high ? 1 : 0;
            cfg.attrs[0].mask = 1;
        }
        if (ioctl(l.fd, GPIO_V2_LINE_SET_CONFIG_IOCTL, &cfg) < 0)
            return false;
        l.output = output;
        l.edge = edge;
        return true;
    }
    struct gpio_v2_line_request req;
    memset(&req, 0, sizeof req);
    req.offsets[0] = l.offset;
    req.num_lines = 1;
    strncpy(req.consumer, "hoptics-radio", sizeof req.consumer - 1);
    req.config.flags = output ? GPIO_V2_LINE_FLAG_OUTPUT : (GPIO_V2_LINE_FLAG_INPUT | (edge ? GPIO_V2_LINE_FLAG_EDGE_RISING : 0));
    if (output) {
        req.config.num_attrs = 1;
        req.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
        req.config.attrs[0].attr.values = high ? 1 : 0;
        req.config.attrs[0].mask = 1;
    }
    req.event_buffer_size = edge ? 16 : 0;
    if (ioctl(chipFd, GPIO_V2_GET_LINE_IOCTL, &req) < 0 || req.fd < 0)
        return false;
    int fl = fcntl(req.fd, F_GETFD);
    if (fl >= 0)
        fcntl(req.fd, F_SETFD, fl | FD_CLOEXEC);
    l.fd = req.fd;
    l.output = output;
    l.edge = edge;
    return true;
}

void LinuxHal::pinMode(uint32_t pin, uint32_t mode)
{
    Line *l = lineFor(pin);
    if (!l)
        return;
    bool out = mode == GpioModeOutput;
    if (out != l->output)
        request(*l, out, l->edge && !out, true);
}

void LinuxHal::digitalWrite(uint32_t pin, uint32_t value)
{
    Line *l = lineFor(pin);
    if (!l || !l->output)
        return;
    struct gpio_v2_line_values v;
    v.mask = 1;
    v.bits = value ? 1 : 0;
    ioctl(l->fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &v);
}

uint32_t LinuxHal::digitalRead(uint32_t pin)
{
    Line *l = lineFor(pin);
    if (!l)
        return 0;
    struct gpio_v2_line_values v;
    v.mask = 1;
    v.bits = 0;
    if (ioctl(l->fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &v) < 0)
        return 0;
    return (v.bits & 1) ? 1 : 0;
}

void LinuxHal::attachInterrupt(uint32_t num, void (*cb)(void), uint32_t mode)
{
    (void)mode; // the SX1262's DIO1 only ever rises for an interrupt
    Line *l = lineFor(num);
    if (l != &dio1 || !cb)
        return;
    if (!dio1.edge && !request(dio1, false, true, false))
        return;
    irqCb = cb;
}

void LinuxHal::detachInterrupt(uint32_t num)
{
    if (lineFor(num) == &dio1)
        irqCb = nullptr;
}

int LinuxHal::irqFd() const { return dio1.edge ? dio1.fd : -1; }

void LinuxHal::pump()
{
    if (!dio1.edge || dio1.fd < 0)
        return;
    bool fired = false;
    for (int guard = 0; guard < 16; guard++) { // drain what's queued, never spin forever
        struct pollfd p = {dio1.fd, POLLIN, 0};
        if (poll(&p, 1, 0) <= 0 || !(p.revents & POLLIN))
            break;
        struct gpio_v2_line_event ev;
        ssize_t n = read(dio1.fd, &ev, sizeof ev);
        if (n != (ssize_t)sizeof ev)
            break;
        if (ev.id == GPIO_V2_LINE_EVENT_RISING_EDGE)
            fired = true;
    }
    // edges only, as on the boards MeshCore was written for: a DIO1 that simply stays high is not a new interrupt
    if (fired && irqCb)
        irqCb();
}

void LinuxHal::delay(RadioLibTime_t ms)
{
    struct timespec ts = {(time_t)(ms / 1000), (long)((ms % 1000) * 1000000)};
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
}

void LinuxHal::delayMicroseconds(RadioLibTime_t us)
{
    struct timespec ts = {(time_t)(us / 1000000), (long)((us % 1000000) * 1000)};
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
}

RadioLibTime_t LinuxHal::millis() { return (RadioLibTime_t)(nowNs() / 1000000ull); }
RadioLibTime_t LinuxHal::micros() { return (RadioLibTime_t)(nowNs() / 1000ull); }

void LinuxHal::spiTransfer(uint8_t *out, size_t len, uint8_t *in)
{
    if (spiFd < 0 || len == 0 || len > 4096) {
        if (in && len <= 4096)
            memset(in, 0, len);
        return;
    }
    struct spi_ioc_transfer t;
    memset(&t, 0, sizeof t);
    t.tx_buf = (uintptr_t)out;
    t.rx_buf = (uintptr_t)in;
    t.len = (uint32_t)len;
    t.speed_hz = spiSpeed;
    t.bits_per_word = 8;
    if (ioctl(spiFd, SPI_IOC_MESSAGE(1), &t) < 0 && in)
        memset(in, 0, len); // a failed transfer reads as zeros, which RadioLib treats as an error
}

} // namespace hr
