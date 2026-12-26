// Hoptics-MC: the "hx ..." commands every companion build takes over its USB port, so the Download page can put the
// Wi-Fi name and password on a radio down the cable (nothing goes over the air) and read back its address and PIN.
// Hoptics-MC Lite (bare boards) and the touch-screen kits share it. The parsing is hx_litecmd.h. MIT licence.
#pragma once
#include "hx_model.h"

namespace hxusb
{
// how this build turns the web page on or off (Lite also blinks its LED and lets Wi-Fi go when the page goes off)
using WebFn = void (*)(hx::Model &m, bool on);
// reads what has come in on the port (a few dozen bytes a pass, never blocking) and answers each whole line
void poll(hx::Model &m, WebFn setWeb);
// a word or two on where Wi-Fi is at, for the USB status and the small screen
const char *wifiSays(const hx::WifiStatus &w);
} // namespace hxusb
