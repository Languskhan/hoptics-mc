// Hoptics Zero: the themes' own pictures, 320 x 170, drawn by tools/make_theme_art.py. MIT licence, see LICENSE.
#include "hx_ui.h"
#include "hx_themes.h"

namespace hx
{
const uint8_t *themeArt(int i, int32_t &w, int32_t &h)
{
    if (i < 0 || i >= HX_THEME_COUNT)
        return nullptr;
    w = HX_THEME_W, h = HX_THEME_H;
    return hx_theme_arts[i];
}
} // namespace hx
