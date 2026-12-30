// Hoptics Zero: what the start-up splash shows: the four animations or a picture of your own. The picture is turned into
// a plain 320x170 file when it's picked, so nothing at start-up reads a PNG. MIT licence, see LICENSE.
#pragma once
#include "zero_splash.h"
#include <string>

namespace hz
{
constexpr int kPickAny = 0, kPickMine = 5, kPickMixed = 6; // 1 to 4: always that animation. Mixed: any of them, or yours
constexpr const char *kPickFile = "/splash", *kPictureFile = "/splash.565";

// w x h pixels (RGB565, little-endian) made to fit kSplashW x kSplashH, whole and centred, on black
void splashFit(const uint8_t *px, int32_t w, int32_t h, uint16_t *out);
// keeps the pick in dir, and the picture with it when there is one. Each file is replaced whole
bool splashSave(const std::string &dir, int pick, const uint16_t *picture);
int splashPick(const std::string &dir);                       // kPickAny when none is kept, or it's no good
bool splashPicture(const std::string &file, uint16_t *out);   // false: not a plain file of just the right size
} // namespace hz
