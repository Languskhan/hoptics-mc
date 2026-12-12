// Hoptics-MC Lite hardware layer: the bare Heltec V4 and V4-R8 (the board on its own, with or without its 0.96"
// screen), the Heltec RC32 (with or without its 1.08" TFT) and the B&Q Station G2 (its 1.3" OLED). There is no touch panel, so LVGL gets a display that is
// never drawn: the screens (hx_ui.cpp) still keep the packets, messages and contacts the web page shows, and none of
// the time goes on drawing. The small screen, the button and the LED are hx_lite.cpp's. MIT licence.
#if defined(HOPTICS_LITE) && defined(HOPTICS_UI)
#include "hx_hal.h"
#include "hx_log.h"
#include "lvgl.h"
#include <Arduino.h>
#include <esp_heap_caps.h>

namespace hxhal
{
namespace
{
uint32_t tick(void) { return millis(); }
void flush(lv_display_t *d, const lv_area_t *, uint8_t *) { lv_display_flush_ready(d); }
} // namespace

const char *boardName(void)
{
#if defined(HELTEC_RC32)
    return "Heltec RC32";
#elif defined(STATION_G2)
    return "Station G2";
#elif defined(HELTEC_V4_R8)
    return "Heltec V4-R8";
#else
    return "Heltec V4";
#endif
}
bool hasTouch(void) { return false; }
bool hasKeyboard(void) { return false; }
bool hasKeyLight(void) { return false; }
void setKeyLight(uint8_t) {}
void setBacklight(uint8_t) {}
bool takeTouched(void) { return false; }
uint32_t readKey(void) { return 0; }
void splash(void) {}
void splashError(const char *what, const char *todo)
{
#ifdef HOPTICS_USB_COMPANION // only app frames on this port (hx_usbport.h): kept in the log instead
    hxlog::line("%s %s", what ? what : "", todo ? todo : "");
#else
    Serial.printf("hoptics: %s %s\n", what ? what : "", todo ? todo : "");
#endif
}

bool begin(void)
{
    static bool up = false;
    if (up)
        return true;
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t *d = lv_display_create(240, 320); // the kits' portrait layout: nothing is laid out differently
    if (!d)
        return false;
    constexpr size_t BYTES = 240 * 10 * 2; // LVGL wants a buffer; nothing is ever drawn into it
    void *buf = heap_caps_malloc_prefer(BYTES, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_DEFAULT);
    if (!buf)
        return false;
    lv_display_set_buffers(d, buf, nullptr, BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    lv_display_delete_refr_timer(d); // never redrawn
    up = true;
    return true;
}
} // namespace hxhal
#endif
