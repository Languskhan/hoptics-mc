// Hoptics-MC: who wants the processor fast, kept in one place. The lit screen asks for the board's start-up speed (240
// MHz on the kits and handhelds); a burst of heavy maths (a TLS handshake for the web page) asks for 240 MHz while it
// runs; otherwise 80 MHz, MeshCore's own speed and plenty for the radio, Wi-Fi and Bluetooth. With one owner, the
// screen going dark during a handshake can't leave it slow, nor a handshake ending leave it fast. The rule is free of
// the Arduino core so the PC tests run it (harness/parse). MIT licence.
#pragma once
#include <stdint.h>

namespace hxcpu
{
constexpr uint32_t BOOST_MHZ = 240;
constexpr uint32_t IDLE_MHZ = 80;

// the clock for: the board's start-up speed, whether the screen is lit, how many bursts are running now
inline uint32_t wanted(uint32_t baseMhz, bool lit, uint32_t boosts)
{
    if (boosts)
        return BOOST_MHZ;
    if (lit)
        return baseMhz;
    return baseMhz < IDLE_MHZ ? baseMhz : IDLE_MHZ;
}

void begin();         // once, before any other task can call the two below
void screen(bool on); // the screen task: lit or dark
void boost(bool on);  // any task: a burst starts (true) or ends (false); the calls pair up
} // namespace hxcpu
