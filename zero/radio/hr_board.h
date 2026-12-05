// Hoptics Radio: the Cardputer Zero as a MeshCore "board": the clock, random numbers, battery and restart.
// MIT licence, see LICENSE.
#pragma once
#include "shim/Arduino.h"
#include <Mesh.h>
#include <helpers/SensorManager.h>

class KeyValueStore;
#include <string>

namespace hr
{

// random bytes from the kernel (getrandom): the radio's identity and every nonce come from here
class KernelRNG : public mesh::RNG
{
  public:
    void random(uint8_t *dest, size_t sz) override { hr_random_bytes(dest, sz); }
};

// the system clock, which NTP keeps right on Wi-Fi. When the app sets the time (off-grid, no NTP), the difference
// is kept here: the radio never changes the Zero's own clock.
class SystemClock : public mesh::RTCClock
{
  public:
    uint32_t getCurrentTime() override;
    void setCurrentTime(uint32_t t) override;

  private:
    int64_t offset = 0;
};

class ZeroBoard : public mesh::MainBoard
{
  public:
    uint16_t getBattMilliVolts() override; // from the battery gauge, if Linux shows one; 0 if not
    const char *getManufacturerName() const override { return "Cardputer Zero (Hoptics)"; }
    // the app's "reboot": the radio program exits and systemd starts it again. The Zero itself keeps running.
    void reboot() override { restartRequested = true; }
    uint8_t getStartupReason() const override { return 0; }
    float getMCUTemperature() override; // the CPU's temperature from Linux, NAN if it can't be read
    void attachDynamicPrefs(KeyValueStore *) {} // no board settings on the Zero
    bool restartRequested = false;

  private:
    uint16_t lastMv = 0;
    unsigned long lastRead = 0;
    bool readOnce = false;
};

} // namespace hr
