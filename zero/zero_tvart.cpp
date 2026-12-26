// Hoptics Zero: the themes' TV pictures, as PNGs (zero/themes/tv, drawn by tools/make_theme_art.py). MIT licence, see LICENSE.
#include "zero_theme.h"
#include "hx_tvthemes.h" // made by build.sh

namespace hz
{
const uint8_t *tvArt(int i, size_t &len)
{
    if (i < 0 || i >= kThemePackN)
        return nullptr;
    len = kTvArtLen[i];
    return kTvArt[i];
}
} // namespace hz
