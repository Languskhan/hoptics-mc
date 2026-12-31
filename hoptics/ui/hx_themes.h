// Hoptics: the one list of themes, the same on every device with a colour screen. MIT licence, see LICENSE.
#pragma once
#include <cstddef>
#include <cstdint>

namespace hx
{
enum Theme : int {
    TH_HOPTICS,
    TH_PLAIN, // Hoptics' colours with no picture anywhere
    TH_8BIT,
    TH_CONTAINMENT,
    TH_TERMINAL,
    TH_RAINBOW,
    TH_WAIFU,
    TH_FIELDOPS,
    TH_BUNKER,
    TH_BLUFFMAN,
    TH_NIGHTRED,
    TH_AMBER,
    TH_DRACULA,
    TH_WATERFALL,
    TH_EPAPER,
    TH_COUNT
};
inline constexpr const char *THEME_NAMES[TH_COUNT] = {"Hoptics",  "Plain",    "8-Bit",     "Containment", "Terminal",
                                                      "Rainbow",  "Waifu",    "Field Ops", "Bunker",      "Bluffman",
                                                      "Night red", "Amber CRT", "Dracula",  "Waterfall",   "E-paper"};

// The pick is kept as "theme2". "theme" is the older list's number, where the same numbers meant other themes: it is read
// once, for people who picked one there, and never written again.
constexpr const char *THEME_KEY = "theme2", *THEME_KEY_OLD = "theme";
constexpr int themeFromOld(int old)
{
    return old >= 10 && old <= 17 ? old - 10 + TH_8BIT // the Cardputer Zero's own eight
           : old == 1             ? TH_EPAPER          // Daylight: the light one
           : old == 2             ? TH_NIGHTRED
           : old == 3             ? TH_AMBER
                                  : TH_HOPTICS;
}
// saved: what THEME_KEY holds, or -1 when it was never written. Anything out of range is Hoptics.
constexpr int themeFrom(int saved, int old)
{
    return saved == -1 ? themeFromOld(old) : saved >= 0 && saved < TH_COUNT ? saved : TH_HOPTICS;
}
template <class M> int themeOf(const M &m) { return themeFrom(m.uiPref(THEME_KEY, -1), m.uiPref(THEME_KEY_OLD, 0)); }

// a theme's own picture, decoded: RGB565 (little endian), w x h, from malloc (the caller frees it). Null: it has none, or
// there was no memory for it (hx_themeart.cpp)
uint16_t *themeArt(int theme, int32_t &w, int32_t &h);
} // namespace hx
