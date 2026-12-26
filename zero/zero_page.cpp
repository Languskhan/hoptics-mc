// Hoptics Zero: the parts its full-screen pages share (zero_page.h). MIT licence, see LICENSE.
#include "zero_page.h"
#include "zero_insights.h"
#include <algorithm>

namespace hz
{
namespace page
{
const lv_font_t *const F10 = &lv_font_montserrat_10, *const F12 = &hx_emoji_12, *const F14 = &hx_emoji_14;

lv_obj_t *box(lv_obj_t *p, int x, int y, int w, int h, lv_color_t c)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}
// a line of text, cut with "..." where it doesn't fit; text a font can't draw becomes a plain look-alike
lv_obj_t *words(lv_obj_t *p, const lv_font_t *f, lv_color_t c, int x, int y, int w, const std::string &t, bool right)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_size(l, w, lv_font_get_line_height(f));
    if (right)
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text(l, ins::tvText(t.c_str(), f).c_str());
    return l;
}
void put(lv_obj_t *l, const std::string &t, lv_color_t c)
{
    const std::string v = ins::tvText(t.c_str(), lv_obj_get_style_text_font(l, LV_PART_MAIN));
    if (v != lv_label_get_text(l))
        lv_label_set_text(l, v.c_str());
    lv_obj_set_style_text_color(l, c, 0);
}
int width(const lv_font_t *f, const std::string &t)
{
    lv_point_t s;
    lv_text_get_size(&s, t.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return s.x;
}

void list(lv_obj_t *panel, int W, int H, const char *t, lv_color_t c, const std::vector<Item> &items, int at, int cols, bool numbers, const char *empty)
{
    words(panel, F12, c, 8, 4, W - 16, t);
    const int y0 = 23, room = H - kTop - y0 - 3;
    if (items.empty()) {
        lv_obj_t *l = words(panel, F12, MUTED, 8, y0 + 8, W - 16, empty);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_height(l, H - kTop - y0 - 12);
        return;
    }
    const int lines = ((int)items.size() + cols - 1) / cols, rh = cols > 1 ? std::max(24, std::min(30, room / lines)) : 24, fit = std::max(1, room / rh);
    const int first = std::max(0, std::min(at / cols - fit / 2, lines - fit));
    const int cw = (W - 12 - (cols - 1) * 4) / cols;
    for (int i = first * cols; i < (int)items.size() && i / cols < first + fit; i++) {
        const Item &it = items[(size_t)i];
        const bool on = i == at;
        lv_obj_t *r = box(panel, 6 + i % cols * (cw + 4), y0 + (i / cols - first) * rh, cw, rh - 3, on ? lv_color_mix(it.c, CARD, 60) : CARD);
        lv_obj_set_style_radius(r, 5, 0);
        lv_obj_set_style_border_width(r, on ? 2 : 1, 0);
        lv_obj_set_style_border_color(r, on ? it.c : LINE, 0);
        const int bw = on ? 2 : 1, ty = (rh - 3 - lv_font_get_line_height(F12)) / 2 - bw;
        int x = 8 - bw;
        if (numbers && i < 9) {
            words(r, F12, MUTED, x, ty, 12, std::to_string(i + 1));
            x += 14;
        }
        lv_point_t s = {0, 0};
        if (!it.right.empty()) {
            const std::string rt = ins::tvText(it.right.c_str(), F12);
            lv_text_get_size(&s, rt.c_str(), F12, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            s.x = std::min(s.x + 2, (cw - x) * 3 / 5);
            words(r, F12, MUTED, cw - 8 - s.x - bw, ty, s.x, it.right, true);
            s.x += 6;
        }
        words(r, F12, it.c, x, ty, cw - x - 8 - s.x - bw, it.text);
    }
    if (lines > fit) { // more above or below
        words(panel, F10, MUTED, W - 60, 5, 52, std::to_string(at + 1) + "/" + std::to_string(items.size()), true);
    }
}

} // namespace page
} // namespace hz
