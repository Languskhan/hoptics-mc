// Hoptics: the themes' own pictures, 320 x 170. They are kept as PNGs (assets/themes, packed by tools/make_theme_c.py),
// a fifth of the flash the plain pixels would take, and decoded when a theme is picked. MIT licence, see LICENSE.
#include "hx_themes.h"
#include "hx_theme_png.h"
#include <PNGdec.h>
#include <cstdlib>
#include <new>

namespace hx
{
namespace
{
struct Out {
    PNG *png;
    uint16_t *px;
    int w, h, rows;
};
int row(PNGDRAW *d)
{
    Out *o = (Out *)d->pUser;
    if (d->y < 0 || d->y >= o->h || d->iWidth != o->w)
        return 0;
    o->png->getLineAsRGB565(d, o->px + (size_t)d->y * (size_t)o->w, PNG_RGB565_LITTLE_ENDIAN, 0xffffffff);
    o->rows++;
    return 1;
}
} // namespace

uint16_t *themeArt(int theme, int32_t &w, int32_t &h)
{
    if (theme < 0 || theme >= TH_COUNT || !kThemePng[theme].data)
        return nullptr;
    void *mem = malloc(sizeof(PNG)); // about 48 KB, only while it decodes
    if (!mem)
        return nullptr;
    PNG *png = new (mem) PNG();
    Out o{png, nullptr, 0, 0, 0};
    bool ok = png->openRAM((uint8_t *)kThemePng[theme].data, (int)kThemePng[theme].len, row) == PNG_SUCCESS;
    if (ok) {
        o.w = png->getWidth(), o.h = png->getHeight();
        ok = o.w > 0 && o.h > 0 && o.w <= 1024 && o.h <= 600 && (o.px = (uint16_t *)malloc((size_t)o.w * (size_t)o.h * 2));
        ok = ok && png->decode(&o, 0) == PNG_SUCCESS && o.rows == o.h;
        png->close();
    }
    png->~PNG();
    free(mem);
    if (!ok) {
        free(o.px);
        return nullptr;
    }
    w = o.w, h = o.h;
    return o.px;
}
} // namespace hx
