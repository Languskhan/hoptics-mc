// Hoptics Radio: RadioLib's hardware layer on Linux, for the Cap LoRa-1262 on the Cardputer Zero.
// SPI through spidev (the kernel drives chip select), RESET / BUSY / DIO1 through the GPIO character device (uAPI v2,
// no libraries). Only the three radio pins can ever be touched: any other pin number RadioLib asks for is ignored.
// The DIO1 interrupt is not a signal handler or a thread: pump() reads the line's edge events in the main loop and
// calls RadioLib's callback there, so nothing runs concurrently with MeshCore. MIT licence, see LICENSE.
#pragma once
#include <RadioLib.h>
#include <string>

namespace hr
{

struct CapPins {
    unsigned reset = 26, busy = 22, dio1 = 23; // BCM GPIO offsets on gpiochip0 (the Zero's EXT header)
};

class LinuxHal : public RadioLibHal
{
  public:
    LinuxHal();
    ~LinuxHal() override;
    // opens the SPI device and the GPIO chip; false (and why, in err) if either can't be opened
    bool open(const std::string &spidev, const std::string &gpiochip, const CapPins &pins, uint32_t spiHz, std::string &err);
    void close();
    int irqFd() const; // the DIO1 edge-event fd, for poll() in the main loop (-1 until the interrupt is attached)
    void pump();       // reads pending DIO1 edges and runs the callback once if any arrived

    void pinMode(uint32_t pin, uint32_t mode) override;
    void digitalWrite(uint32_t pin, uint32_t value) override;
    uint32_t digitalRead(uint32_t pin) override;
    void attachInterrupt(uint32_t interruptNum, void (*cb)(void), uint32_t mode) override;
    void detachInterrupt(uint32_t interruptNum) override;
    void delay(RadioLibTime_t ms) override;
    void delayMicroseconds(RadioLibTime_t us) override;
    RadioLibTime_t millis() override;
    RadioLibTime_t micros() override;
    long pulseIn(uint32_t, uint32_t, RadioLibTime_t) override { return 0; }
    void spiBegin() override {}
    void spiBeginTransaction() override {}
    void spiTransfer(uint8_t *out, size_t len, uint8_t *in) override;
    void spiEndTransaction() override {}
    void spiEnd() override {}

  private:
    struct Line {
        unsigned offset = 0;
        int fd = -1;
        bool output = false, edge = false;
    };
    Line *lineFor(uint32_t pin);
    bool request(Line &l, bool output, bool edge, bool high);
    int spiFd = -1, chipFd = -1;
    uint32_t spiSpeed = 1000000;
    Line rst, busy, dio1;
    void (*irqCb)(void) = nullptr;
};

} // namespace hr
