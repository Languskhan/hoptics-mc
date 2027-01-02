// Hoptics Zero: the start-up splash's pictures, four short animations. Drawing only: no screen, clock or files in here,
// so test/splash_test.cpp runs anywhere. zero_splash_main.cpp shows one, picked at random, while the Zero starts.
// MIT licence, see LICENSE.
#pragma once
#include <cstddef>
#include <cstdint>

namespace hz
{
constexpr int kSplashW = 320, kSplashH = 170, kSplashes = 4;
constexpr float kSplashDone = 8.6f; // seconds: from here on the whole picture is there

// one frame, RGB565, kSplashW x kSplashH. which: 0 Signal, 1 First hop, 2 Waterfall, 3 Ridgeline; t: seconds since the
// first frame; bar: 0 to 1, how far the start-up is. Anything out of range is pulled into it
void splashFrame(int which, float t, float bar, uint16_t *out);

// the still picture for power-on, before Linux: the badge and the name
void splashStill(uint16_t *out);

// puts the still picture in the Pi firmware's own splash file (config.txt's splash_screen=), which sends it to the LCD
// at power-on. Only the 320 rows of pixels change; the LCD's set-up commands stay as they were. False, with nothing
// changed, when the file isn't laid out exactly as the stock one. pic: another picture, kSplashW x kSplashH, in its place
bool splashPowerOn(uint8_t *file, size_t len, const uint16_t *pic = nullptr);
} // namespace hz
