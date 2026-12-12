// Hoptics-MC Lite, USB companion builds (HOPTICS_USB_COMPANION): the MeshCore apps over the USB cable, with the
// Hoptics web page over Wi-Fi beside them, and no Bluetooth. Stands in for MeshCore's ArduinoSerialInterface, which
// is written for a port that is always read: on the ESP32-S3's own USB port (the bare Heltec V4 and V4-R8) a computer
// that is plugged in but has no app open never reads, and each write then holds the radio's loop for up to 100 ms
// (the core's timeout), and bytes left behind come out as half a frame when an app next opens the port. So here:
//   - a frame is written whole or not at all, and only when there is room for all of it: nothing ever waits on USB
//   - nothing is sent until an app has spoken, and only while the cable is in: a computer that is just charging the
//     board gets nothing to pile up
//   - the setup lines ("hx ssid ...") share the port, kept apart by hx_usbframe.h; nothing else is ever printed on it
//     (the log stays on the board for the web page), since stray text in the app's stream can stall the app
// MIT licence.
#pragma once
#if defined(HOPTICS_USB_COMPANION)
#include <helpers/BaseSerialInterface.h>
#include <stddef.h>
#include <stdint.h>

namespace hxusb
{
// before Serial.begin(): the core only takes bigger buffers then (setting them later frees the ones in use)
void beforeSerial();

class Port : public BaseSerialInterface
{
  public:
    void enable() override;
    void disable() override;
    bool isEnabled() const override { return on; }
    bool isConnected() const override; // an app has spoken since the cable went in
    bool isWriteBusy() const override;
    size_t writeFrame(const uint8_t src[], size_t len) override;
    size_t checkRecvFrame(uint8_t dest[]) override;

  private:
    bool on = false;
};
extern Port port;

bool appSeen();                         // for the screens: an app is talking over USB
bool takeLine(char *out, size_t cap);   // a setup line, if one came (wiped here once taken)
void say(const char *fmt, ...) __attribute__((format(printf, 1, 2))); // a reply to a setup line, as given; dropped if no room
uint32_t dropped();                     // frames or lines given up on, and frames not sent for want of room
} // namespace hxusb
#endif
