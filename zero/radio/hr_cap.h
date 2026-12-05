// Hoptics Radio: powers up the Cap LoRa-1262 and switches its antenna path on, and puts both back on exit.
// Facts from public hardware docs: the cap's 5 V comes from the Zero's EXT header rail, a LED-class switch at
// /sys/class/leds/ext_5v_out (on = 1); the antenna switch is P0 of a PI4IOE5V6408 expander at 0x43 on /dev/i2c-1
// (registers: 0x03 direction, 1 = output; 0x05 output level; 0x07 high-Z, 0 = driven). Only bit 0 (P0) of the
// expander is ever changed. MIT licence, see LICENSE.
#pragma once
#include <string>

namespace hr
{

class Cap
{
  public:
    struct Config {
        std::string powerPath = "/sys/class/leds/ext_5v_out/brightness";
        std::string i2cDev = "/dev/i2c-1";
        int expanderAddr = 0x43;
    };
    ~Cap() { restore(); }
    // powers the cap and turns the antenna switch on; false if the power rail can't be switched on.
    // A missing expander is only a warning (note says so): older caps have no antenna switch to turn on.
    bool enable(const Config &cfg, std::string &note);
    void restore(); // puts the rail and P0 back as they were before enable()

  private:
    Config c;
    bool powered = false;      // we switched the rail on
    int prevPower = -1;
    bool expanderSet = false;  // we changed P0
    unsigned char saved[3] = {0, 0, 0}; // direction, output, high-Z as they were
};

} // namespace hr
