// Hoptics-MC Lite, USB companion builds: see hx_usbport.h. MIT licence.
#if defined(HOPTICS_USB_COMPANION) && defined(ESP32)
#include "hx_usbport.h"
#include "hx_usbframe.h"
#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#if !ARDUINO_USB_CDC_ON_BOOT || !ARDUINO_USB_MODE
#error "HOPTICS_USB_COMPANION is written for the ESP32-S3's own USB port (HWCDC): ARDUINO_USB_CDC_ON_BOOT=1, ARDUINO_USB_MODE=1"
#endif

static_assert(hxusbframe::FRAME_MAX == MAX_FRAME_SIZE, "hx_usbframe.h must match MeshCore's MAX_FRAME_SIZE (MESHCORE_PIN)");

namespace hxusb
{
Port port;

namespace
{
// 4 KB out: a burst of replies (the contact list, a channel list) fits while the computer catches up. 2 KB in: the
// app's commands wait there through a slow moment of the loop (a browser signing in to the web page takes a while)
constexpr size_t TX_BUF = 4096, RX_BUF = 2048;
constexpr size_t ROOM = hxusbframe::FRAME_MAX + 3; // one whole frame and its header
constexpr uint32_t WAIT_MS = 20; // the most a reply waits for room while the app is reading

hxusbframe::Split split;
bool linked = false;  // an app has sent a frame since the cable went in
bool stalled = false; // room ran out with an app linked: drop at once until it drains, never wait again
uint32_t notSent = 0;

bool plugged() { return Serial.isPlugged(); } // a host is there (USB frames arriving)

// keeps 'linked' honest: a pulled cable ends the link, and a computer that stopped reading ends 'stalled' once the
// buffer has drained
void refresh()
{
    if (!plugged()) {
        linked = false;
        stalled = false;
        return;
    }
    if (stalled && Serial.availableForWrite() >= (int)(TX_BUF / 2))
        stalled = false;
}

bool roomFor(size_t n) { return Serial.availableForWrite() >= (int)n; }
} // namespace

void beforeSerial()
{
    Serial.setTxBufferSize(TX_BUF);
    Serial.setRxBufferSize(RX_BUF);
}

void Port::enable()
{
    on = true;
    split.reset();
}
void Port::disable() { on = false; }

bool Port::isConnected() const
{
    refresh();
    return on && linked;
}

bool Port::isWriteBusy() const
{
    refresh();
    // nothing linked: writes are dropped at once, so nothing should wait for them
    return on && linked && (stalled || !roomFor(ROOM));
}

size_t Port::writeFrame(const uint8_t src[], size_t len)
{
    refresh();
    if (!on || !linked || !src || len == 0 || len > hxusbframe::FRAME_MAX)
        return 0;
    if (!Serial.isConnected()) { // the core would otherwise make room by throwing away the oldest bytes: half frames
        linked = false;
        notSent++;
        return 0;
    }
    if (!roomFor(len + 3)) {
        if (stalled) {
            notSent++;
            return 0;
        }
        // the app is reading: room comes back within a few milliseconds. Not reading: give up once, then drop
        const uint32_t t0 = millis();
        while (!roomFor(len + 3) && millis() - t0 < WAIT_MS)
            delay(1);
        if (!roomFor(len + 3)) {
            stalled = true;
            notSent++;
            return 0;
        }
    }
    uint8_t b[ROOM];
    b[0] = '>';
    b[1] = (uint8_t)(len & 0xFF);
    b[2] = (uint8_t)(len >> 8);
    memcpy(b + 3, src, len);
    // one write, with room for all of it: the core copies it into its buffer without waiting
    if (Serial.write(b, len + 3) != len + 3) {
        notSent++;
        return 0;
    }
    return len;
}

size_t Port::checkRecvFrame(uint8_t dest[])
{
    refresh();
    if (!on)
        return 0;
    // at most what fits in the receive buffer per call: the loop gets its turn back
    for (size_t i = 0; i < RX_BUF; i++) {
        const int c = Serial.available() > 0 ? Serial.read() : -1;
        if (c < 0) {
            split.idle(millis()); // nothing waiting: a frame or line that stopped part way is dropped
            return 0;
        }
        switch (split.feed((uint8_t)c, millis())) {
        case hxusbframe::Got::FRAME: {
            const size_t n = split.frameLen();
            if (!n)
                break;
            memcpy(dest, split.frame, n); // dest is MeshCore's cmd_frame, MAX_FRAME_SIZE + 1 bytes
            linked = true;
            stalled = false;
            return n;
        }
        case hxusbframe::Got::LINE:
            linked = false; // someone typing in a terminal: no app is on the port now
            stalled = false;
            return 0;       // hx_lite.cpp takes the line on its next pass
        default:
            break;
        }
    }
    return 0;
}

bool appSeen()
{
    refresh();
    return port.isEnabled() && linked;
}

bool takeLine(char *out, size_t cap) { return split.takeLine(out, cap); }

void say(const char *fmt, ...)
{
    char b[200];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof(b) - 1, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if ((size_t)n > sizeof(b) - 1)
        n = sizeof(b) - 1; // cut short (the caller's lines are far shorter)
    // only to someone typing (an app would read it as a broken frame), and only if it fits: never waits
    if (!n || linked || !plugged() || !Serial.isConnected() || !roomFor((size_t)n))
        return;
    Serial.write((const uint8_t *)b, (size_t)n);
}

uint32_t dropped() { return split.dropped + notSent; }
} // namespace hxusb
#endif
