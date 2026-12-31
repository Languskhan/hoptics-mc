// Hoptics Zero: the theme's colours, fonts and picture outside the shared screens: the TV dashboard and the Zero's own
// full-screen pages (team, Reach, maps, tools). MIT licence, see LICENSE.
#pragma once
#include "hx_themes.h"
#include "lvgl.h"
#include <cstdint>
#include <string>
#include <vector>

namespace hz
{
// the themes with a look of their own here: every one after Hoptics and Plain (hx_themes.h)
constexpr int kThemePack = hx::TH_8BIT, kThemePackN = hx::TH_COUNT - kThemePack;

struct Palette {
    lv_color_t bg, bar, card, card2, line, text, muted;
    lv_color_t cyan, green, amber, red, blue, violet, lilac, mint, pink; // by what they are in the standard look
    lv_color_t panel;             // a card over a map
    lv_color_t hover, press, note; // a control under the pointer, one pressed or chosen, a passing message
    lv_color_t dim;               // small words on the Zero's own pages
    lv_color_t helpRow;           // a teammate's row while they call for help
    int radius;                   // a card's corner, in design units
    lv_opa_t cardOpa;             // how much of a card covers the picture behind
    bool light;                   // dark words on a light ground
};
// the colours now. Every file's CYAN, CARD and so on are references into this, so a change shows at the next build
extern Palette pal;
int paletteTheme();     // the theme pal holds; -1: none set yet (it starts as the standard look)
bool setPalette(int t); // true: it changed. A number no theme has: the standard look

// a colour that means the same in every theme (a map's marker, the logo): only a shade of red in Night red
struct Fixed {
    uint32_t hex;
    operator lv_color_t() const;
};
// a fixed colour (a map's: a status, a hop) as words on this theme's cards: darkened on a light one until it reads
lv_color_t ink(lv_color_t c);
// a line of words with the theme's picture straight behind it: a card-coloured ground, so it reads anywhere
void onPicture(lv_obj_t *label);
// recoloured help text ("#22D3EE Tab#"), its standard colours swapped for the theme's
std::string hintText(const std::string &s);

// the TV's fonts at this screen height: the 8-Bit theme's square pixels, a terminal's fixed width, else the usual ones
struct TvFonts {
    const lv_font_t *small, *body, *head, *value, *valueS;
};
TvFonts tvFonts(int theme, int H);

// what is behind the TV's cards, w x h RGB565, dithered: the theme's own picture, the aurora for Hoptics, else a plain ground
void tvBackground(int theme, int w, int h, std::vector<uint8_t> &px);
// a theme's TV picture, as the PNG it is kept in (assets/themes/tv); null: it has none
const uint8_t *tvArt(int i, size_t &len);
} // namespace hz
