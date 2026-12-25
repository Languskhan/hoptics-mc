// Hoptics Zero: what its own full-screen pages (the team, Reach) are built from. MIT licence, see LICENSE.
#pragma once
#include "lvgl.h"
#include <string>
#include <vector>

LV_FONT_DECLARE(hx_emoji_12)
LV_FONT_DECLARE(hx_emoji_14)

namespace hz
{
namespace page
{
const lv_color_t BG = lv_color_hex(0x0A0F14), BAR = lv_color_hex(0x0E151C), CARD = lv_color_hex(0x131B24), LINE = lv_color_hex(0x243141),
                 TEXT = lv_color_hex(0xE6EDF3), MUTED = lv_color_hex(0x9AA8B6), CYAN = lv_color_hex(0x22D3EE), RED = lv_color_hex(0xF87171),
                 AMBER = lv_color_hex(0xFBBF24), GREEN = lv_color_hex(0x34D399), VIOLET = lv_color_hex(0xA78BFA), MINT = lv_color_hex(0x6EE7B7);
extern const lv_font_t *const F10, *const F12, *const F14;
constexpr int kTop = 22, kFoot = 44;

lv_obj_t *box(lv_obj_t *p, int x, int y, int w, int h, lv_color_t c);
// a line of text, cut with "..." where it doesn't fit; text a font can't draw becomes a plain look-alike
lv_obj_t *words(lv_obj_t *p, const lv_font_t *f, lv_color_t c, int x, int y, int w, const std::string &t, bool right = false);
void put(lv_obj_t *l, const std::string &t, lv_color_t c);
int width(const lv_font_t *f, const std::string &t);

struct Item {
    std::string text, right;
    lv_color_t c;
    int id;
};
// a list under a title, the chosen line always in view; empty: what to say when there is nothing
void list(lv_obj_t *panel, int W, int H, const char *title, lv_color_t c, const std::vector<Item> &items, int at, int cols, bool numbers, const char *empty);
} // namespace page
} // namespace hz
