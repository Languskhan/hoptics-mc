// Hoptics-MC Lite: what a bare Heltec V4 / V4-R8 has in place of the touch screens. The 0.96" screen (when the board
// has one) shows a few pages, the button turns the web page on and off and answers a firmware update, the LED says
// what happened on boards with no screen, and the USB port takes the Wi-Fi name and password. MIT licence.
#pragma once
#include "hx_model.h"

namespace hxlite
{
void begin(hx::Model &m);
void loop(hx::Model &m, uint32_t ms);
void lowBattery(bool low);                          // the Home page says so; the LED too, on a board with no screen
void goodbye(const char *line1, const char *line2); // a last word before the board powers down
} // namespace hxlite
