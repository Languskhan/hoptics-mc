// Hoptics-MC USB companion: the cable shared between the MeshCore app and the hx setup lines (see hx_usbtap.h).
// MIT licence.
#ifdef HOPTICS_USB
#if defined(BLE_PIN_CODE) || !defined(ENABLE_USB_INTERFACE)
#error "a Hoptics USB companion has the USB app link and no Bluetooth (see [hoptics_usb] in platformio.local.ini)"
#endif
#include "hx_usbtap.h"

namespace hxusb {
namespace {
// small rings in internal RAM: an app frame is at most ~172 bytes, an hx line at most 301
template <uint16_t N> struct Ring {
    uint8_t b[N];
    uint16_t r = 0, n = 0;
    uint16_t room() const { return N - n; }
    void put(uint8_t c)
    {
        if (n < N) // pump() makes room first; never overwrite
            b[(r + n++) % N] = c;
    }
    int get()
    {
        if (!n)
            return -1;
        const uint8_t c = b[r];
        r = (r + 1) % N, n--;
        return c;
    }
    int peek() const { return n ? b[r] : -1; }
};

Ring<2048> app;
Ring<512> cmd;
Split split;

void pump()
{
    // one cable byte puts at most one byte in app or 4 in cmd ('\n' then "hx "): stop short of full, and the rest
    // waits in the USB driver instead of being lost
    while (app.room() >= 1 && cmd.room() >= 4 && Serial.available() > 0) {
        const int v = Serial.read();
        if (v < 0)
            break;
        split.take((uint8_t)v, millis(), [](uint8_t c) { app.put(c); }, [](uint8_t c) { cmd.put(c); });
    }
}

class Tap : public Stream {
  public:
    int available() override
    {
        pump();
        return app.n;
    }
    int read() override
    {
        pump();
        return app.get();
    }
    int peek() override
    {
        pump();
        return app.peek();
    }
    size_t write(uint8_t c) override { return Serial.write(c); }
    size_t write(const uint8_t *b, size_t n) override { return Serial.write(b, n); }
    void flush() override { Serial.flush(); }
};
Tap theTap;
} // namespace

Stream &tap() { return theTap; }

int cmdRead()
{
    pump();
    return cmd.get();
}
} // namespace hxusb
#endif
