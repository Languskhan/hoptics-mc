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
Guard guard;

size_t outRoom() { return (size_t)(Serial.availableForWrite() > 0 ? Serial.availableForWrite() : 0); }
void outWrite(const uint8_t *p, size_t k) { Serial.write(p, k); }

void pump()
{
    // a second without pump() (a long save on this side) isn't quiet on the cable: bytes that came meanwhile are
    // still in the USB driver, so the frame they belong to must not be cut
    static uint32_t lastPump = 0;
    const uint32_t t0 = millis();
    if ((int32_t)(t0 - lastPump) > (int32_t)Split::LINE_IDLE_MS && Serial.available() > 0)
        split.lastAt = t0;
    lastPump = t0;
    guard.drain(outRoom, outWrite); // the rest of a reply sent in pieces, as the computer reads
    // one cable byte puts at most one byte in app or 4 in cmd ('\n' then "hx "): stop short of full, and the rest
    // waits in the USB driver instead of being lost. After a cut frame nothing is read until resync() (the reader
    // reset) has run, so the next frame can't land in the old one
    while (app.room() >= 1 && cmd.room() >= 4) {
        const uint32_t now = millis();
        split.idle(now, [](uint8_t c) { cmd.put(c); });
        if (split.cut || Serial.available() <= 0)
            break;
        const int v = Serial.read();
        if (v < 0)
            break;
        split.take((uint8_t)v, now, [](uint8_t c) { app.put(c); }, [](uint8_t c) { cmd.put(c); });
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
    size_t write(uint8_t c) override { return write(&c, 1); }
    size_t write(const uint8_t *b, size_t n) override
    {
        return guard.write(b, n, outRoom, outWrite, [] { return (uint32_t)millis(); }, [] { delay(1); });
    }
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

bool owing() { return guard.owing(); }

bool resync()
{
    if (!split.cut)
        return false;
    split.cut = false;
    app.r = app.n = 0; // what's left is the cut frame's: the reader starts afresh
    return true;
}
} // namespace hxusb
#endif
