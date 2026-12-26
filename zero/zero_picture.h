// Hoptics Zero: your own picture for the wallpaper: a PNG on the SD card. MIT licence, see LICENSE.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace hz
{
// a PNG as RGB565 pixels, little-endian, row by row. False: not a PNG this can use (over 2560x1600, interlaced, not 8 bits
// a channel, broken, cut short). Whatever the file holds, nothing outside out is touched
bool pngPixels(const std::vector<uint8_t> &png, std::vector<uint8_t> &out, int32_t &w, int32_t &h);
// the same, as three bytes a pixel, red first
bool pngRgb(const std::vector<uint8_t> &png, std::vector<uint8_t> &out, int32_t &w, int32_t &h);
// the first of these files that is one: a plain file, at most 8 MB
bool pictureFrom(const std::vector<std::string> &files, std::vector<uint8_t> &out, int32_t &w, int32_t &h);
} // namespace hz
