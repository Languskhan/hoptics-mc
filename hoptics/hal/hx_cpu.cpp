// Hoptics-MC: the processor's speed (see hx_cpu.h). MIT licence.
#include "hx_cpu.h"

#if defined(ARDUINO_ARCH_ESP32)
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace hxcpu
{
namespace
{
StaticSemaphore_t lockMem;
SemaphoreHandle_t lock = nullptr;
uint32_t base = 0;   // the speed the board started at (taken the first time anything asks)
uint32_t bursts = 0; // handshakes running now
bool lit = true;

void apply()
{
    if (!base)
        base = getCpuFrequencyMhz();
    const uint32_t want = wanted(base, lit, bursts);
    if (getCpuFrequencyMhz() != want)
        setCpuFrequencyMhz(want);
}
} // namespace

void begin()
{
    if (!lock)
        lock = xSemaphoreCreateMutexStatic(&lockMem);
}

void screen(bool on)
{
    if (lock)
        xSemaphoreTake(lock, portMAX_DELAY);
    lit = on;
    apply();
    if (lock)
        xSemaphoreGive(lock);
}

void boost(bool on)
{
    if (!lock) // only the screen task runs before begin(): nothing else to speed up
        return;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (on)
        bursts++;
    else if (bursts)
        bursts--;
    apply();
    xSemaphoreGive(lock);
}
} // namespace hxcpu

#else // a PC: nothing to set

namespace hxcpu
{
void begin() {}
void screen(bool) {}
void boost(bool) {}
} // namespace hxcpu
#endif
