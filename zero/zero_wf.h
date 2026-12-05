// Hoptics Zero: a waterfall picture (an LVGL canvas) that the RTL-SDR's lines scroll down, newest at the top. Used by
// the TV dashboard and the Zero's own screen. MIT licence, see LICENSE.
#pragma once
#include "lvgl.h"
#include <cstdint>
#include <vector>

namespace hz
{
class Waterfall
{
  public:
    void create(lv_obj_t *parent, int w, int h); // a w x h canvas (old one, if any, belongs to a deleted screen)
    lv_obj_t *obj() const { return canvas; }
    // a new line: power per slice (dB), the line's noise floor; mark: 0 none, else an RGB colour for an edge tick
    // (a packet the radio decoded just now)
    void line(const float *db, int n, float floor, uint32_t mark);
    void forget() { canvas = nullptr; } // its screen was deleted

  private:
    lv_obj_t *canvas = nullptr;
    std::vector<uint16_t> buf;
    int w = 0, h = 0;
    uint16_t markC = 0;
    int markLeft = 0;
};
} // namespace hz
