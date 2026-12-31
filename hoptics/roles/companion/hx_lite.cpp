// Hoptics-MC Lite (see hx_lite.h). One button: click = next page, hold = this page's action, three clicks = a new
// sign-in PIN. With no screen the button always acts on the web page. While a firmware update from the web page is
// waiting: two clicks install it, a hold turns it down. MIT licence.
#if defined(HOPTICS_LITE) && defined(HOPTICS_UI)
#include "hx_lite.h"
#include "hx_litecmd.h"
#include "hx_ota.h"
#include "hx_sitecheck.h"
#include "hx_tls.h"
#include "hx_web.h"
#include <Arduino.h>
#ifdef HELTEC_RC32
#include <helpers/ui/NV3001BDisplay.h>
#elif defined(STATION_G2)
#include <helpers/ui/SH1106Display.h>
#else
#include <helpers/ui/SSD1306Display.h>
#endif
#include <target.h>

namespace hxlite
{
#if defined(HELTEC_RC32) // the optional 1.08" 128x220 TFT: the same 128x64 pages, drawn larger and in colour
NV3001BDisplay oled(&board.periph_power);
#elif defined(STATION_G2) // the built-in 1.3" SH1106
SH1106Display oled;
#elif defined(HELTEC_V4_R8)
SSD1306Display oled(&board.periph_power);
#else
SSD1306Display oled;
#endif
namespace
{
bool hasOled = false, oledOn = false;
enum Page : uint8_t { HOME, WEB, RADIO, SITE, ADVERT, PAGES };
uint8_t page = HOME;
uint32_t pressedAt = 0, drawnAt = 0, advertAt = 0, easedAt = 0, lowAt = 0;
bool lowBatt = false;
constexpr uint32_t SCREEN_MS = 60000; // the screen rests after a minute (these OLEDs burn in)
hxlitecmd::Line usb;
char ssid[33] = ""; // typed over USB, waiting for its password
bool siteSaid = false; // a hold on the Site check page came too soon after the last check
uint32_t siteSaidAt = 0, siteWait = 0;

// ---- the LED: a count of flashes (each on, then off for as long), without holding up the radio
// (the Station G2 has no LED for us: its screen says everything, and the flashes are skipped)
void led(bool on)
{
#ifdef P_LORA_TX_LED
    digitalWrite(P_LORA_TX_LED, on ? HIGH : LOW);
#else
    (void)on;
#endif
}
uint8_t ledLeft = 0;
uint16_t ledMs = 0;
uint32_t ledAt = 0;
void blink(uint8_t times, uint16_t ms)
{
    ledLeft = times * 2;
    ledMs = ms;
    ledAt = millis();
    led(true);
}
void ledTick(uint32_t ms)
{
    if (!ledLeft || ms - ledAt < ledMs)
        return;
    ledAt = ms;
    ledLeft--;
    led(ledLeft && !(ledLeft & 1));
}

void setWeb(hx::Model &m, bool on)
{
    if (on)
        m.setWifi(true);
    m.setWeb(on);
    if (!on)
        m.setWifi(false); // nothing else here uses Wi-Fi: off saves the battery
    blink(on ? 2 : 1, on ? 250 : 800);
}

const char *wifiSays(const hx::WifiStatus &w)
{
    switch (w.state) {
    case hx::WifiStatus::CONNECTING: return "Joining...";
    case hx::WifiStatus::CONNECTED: return "Starting the page...";
    case hx::WifiStatus::NO_NETWORK: return "Network not found";
    case hx::WifiStatus::FAILED: return "Couldn't join";
    default: return "Wi-Fi is off";
    }
}

// ---- the 128x64 screen: 8 rows of 21 characters
void row(int r, const char *s)
{
    char t[22]; // names can be UTF-8: the screen's font can't show it
    oled.translateUTF8ToBlocks(t, s, sizeof(t));
    oled.setCursor(0, r * 8);
    oled.print(t);
}
void title(const char *left, const char *right)
{
    row(0, left);
    oled.drawTextRightAlign(127, 0, right);
}
void big(int r, const char *s)
{
    oled.setTextSize(2);
    oled.drawTextCentered(64, r * 8, s);
    oled.setTextSize(1);
}

void draw(hx::Model &m)
{
    char b[40];
    oled.startFrame();
    oled.setColor(UIColor::primary_txt);
    oled.setTextSize(1);
    if (hxota::waiting()) {
        row(0, "FIRMWARE UPDATE");
        row(1, "From the web page");
        snprintf(b, sizeof(b), "%u KB", hxota::waitingKB());
        row(2, b);
        big(4, "Install?");
        row(6, "2 clicks: install");
        row(7, "Hold: no");
    } else if (page == HOME) {
        const int bp = m.batteryPercent();
        if (bp < 0)
            snprintf(b, sizeof(b), "DC"); // no battery reading (the Station G2 runs from USB-C PD or DC in)
        else
            snprintf(b, sizeof(b), "%d%%", bp);
        snprintf(b + 8, 17, "%s", m.nodeName());
        title(b + 8, b);
        const uint32_t now = m.now();
        int32_t tz = 0;
        m.getSetting("tz", tz); // whole hours, as the apps set it, plus Hoptics' extra minutes
        const int extra = m.uiPref("tz_min", 0);
        if (now > 1600000000) {
            const uint32_t t = (uint32_t)(now + tz * 3600 + (tz < 0 ? -extra : extra) * 60) % 86400;
            snprintf(b, sizeof(b), "%02u:%02u", (unsigned)(t / 3600), (unsigned)(t / 60 % 60));
            big(2, b);
        }
        if (lowBatt)
            row(6, "LOW BATTERY: charge it");
        if (m.appConnected())
            row(5, "  < App connected >");
        else if (m.bluetoothPin()) {
            snprintf(b, sizeof(b), "Bluetooth PIN %06lu", (unsigned long)m.bluetoothPin());
            row(5, b);
        }
        row(7, "Click: next page");
    } else if (page == WEB) {
        const hx::WebStatus w = m.web();
        const hx::WifiStatus wf = m.wifi();
        const uint32_t locked = w.running ? hxweb::lockedS() : 0;
        title("WEB PAGE", !w.on ? "OFF" : !w.running ? "STARTING" : locked ? "LOCKED" : "ON");
        if (locked) {
            row(2, "Too many wrong PINs");
            snprintf(b, sizeof(b), "Unlocks in %lu:%02lu", (unsigned long)(locked / 60), (unsigned long)(locked % 60));
            row(3, b);
            row(6, "3 clicks: new PIN");
            row(7, "Hold: turn off");
        } else if (w.running) {
            const char *a = strstr(w.addr, "://"); // "https://" is shown when the address leaves room for it
            row(1, strlen(w.addr) <= 21 || !a ? w.addr : a + 3);
            snprintf(b, sizeof(b), "PIN %s", w.pin);
            big(3, b);
            snprintf(b, sizeof(b), "Browsers signed in: %u", w.sessions);
            row(5, b);
            row(6, "Hold: off");
            row(7, "3 clicks: new PIN");
        } else {
            if (wf.ssid[0]) {
                snprintf(b, sizeof(b), "Wi-Fi: %s", wf.ssid);
                row(2, b);
                row(3, w.on ? wifiSays(wf) : "Bluetooth stays on.");
            } else {
                row(2, "No Wi-Fi saved yet.");
                row(3, "Set it over USB from");
                row(4, "the Hoptics flasher.");
            }
            row(7, w.on ? "Hold: turn off" : "Hold: turn on");
        }
    } else if (page == RADIO) {
        const hx::Radio r = m.radio();
        const hx::Stats st = m.stats();
        row(0, "RADIO");
        snprintf(b, sizeof(b), "%.3f MHz", r.freq);
        row(2, b);
        snprintf(b, sizeof(b), "BW %.1f  SF%u  CR%u", r.bw, r.sf, r.cr);
        row(3, b);
#ifdef STATION_G2 // the setting feeds the amplifier: say what B&Q measured coming out (their table, settings 6 to 19)
        static const uint16_t US[] = {260, 270, 280, 290, 300, 310, 320, 330, 340, 345, 350, 355, 360, 365};
        static const uint16_t EU[] = {270, 280, 290, 300, 310, 320, 330, 340, 345, 350, 355, 360, 365, 370}; // tenths of a dBm
        if (r.txPower >= 6 && r.txPower <= 19) {
            const uint16_t d = (r.freq < 880 ? EU : US)[r.txPower - 6];
            snprintf(b, sizeof(b), "Power %d = %u.%u dBm", r.txPower, (unsigned)(d / 10), (unsigned)(d % 10));
        } else
            snprintf(b, sizeof(b), "Power %d (amp input)", r.txPower);
#else
        snprintf(b, sizeof(b), "Power %d dBm", r.txPower);
#endif
        row(4, b);
        if (st.noiseFloor) {
            snprintf(b, sizeof(b), "Noise %d dBm", st.noiseFloor);
            row(5, b);
        }
        snprintf(b, sizeof(b), "Heard %lu  Sent %lu", (unsigned long)st.rx, (unsigned long)st.tx);
        row(7, b);
    } else if (page == SITE) { // the site check (hx_sitecheck.h): the verdict here, the full report on the web page
        char rows[8][22];
        hxsite::oledRows(rows);
        for (int i = 0; i < 8; i++)
            if (rows[i][0])
                row(i, rows[i]);
        if (siteSaid && millis() - siteSaidAt < 3000) { // why a hold didn't start one
            snprintf(b, sizeof(b), "Wait %lus, then hold", (unsigned long)siteWait);
            row(7, b);
        }
    } else {
        row(0, "ADVERT");
        row(2, "Tells the whole mesh");
        row(3, "this node is here.");
        row(7, advertAt && (int32_t)(millis() - advertAt) < 3000 ? "Sent." : "Hold: send");
    }
    oled.endFrame();
}

// ---- the USB port
void status(hx::Model &m)
{
    const hx::WebStatus w = m.web();
    const hx::WifiStatus wf = m.wifi();
    Serial.printf("hx: web page %s\n", !w.on ? "off" : w.running ? "on" : "starting");
    Serial.printf("hx: wifi %s%s%s\n", wf.ssid[0] ? wf.ssid : "(none saved)", wf.ssid[0] ? ": " : "", wf.ssid[0] ? wifiSays(wf) : "");
    if (w.running) {
        Serial.printf("hx: address %s  or  https://%s\n", w.addr, w.host);
        Serial.printf("hx: certificate %s\n", w.fp);
    }
    // straight to the port, never into the kept log (the page can download that)
    const hx::FeedStatus f = m.feed();
    static const char *const says[] = {"off", "on, waiting for Wi-Fi", "on, connecting", "on, live", "on, not connected"};
    const unsigned st = (unsigned)f.state < sizeof(says) / sizeof(says[0]) ? (unsigned)f.state : 0;
    Serial.printf("hx: internet feed %s (%s)%s%s\n", says[st], f.server[0] ? f.server : "no server set", f.state == hx::FeedStatus::FAILED && f.error[0] ? ": " : "",
                  f.state == hx::FeedStatus::FAILED ? f.error : "");
    if (f.region[0])
        Serial.printf("hx: feed region %s (%d observers)\n", f.region, f.observers);
    Serial.printf("hx: web pin %s\n", w.pin);
    Serial.printf("hx: bluetooth pin %06lu\n", (unsigned long)m.bluetoothPin());
}

void command(hx::Model &m, const char *line)
{
    const char *arg;
    const hxlitecmd::Cmd cmd = hxlitecmd::parse(line, arg);
    switch (cmd) {
    case hxlitecmd::NONE:
        return;
    case hxlitecmd::STATUS:
        status(m);
        break;
    case hxlitecmd::SSID:
        if (!hxlitecmd::okSsid(arg)) {
            Serial.println("hx: error, a Wi-Fi name is 1 to 32 characters");
            break;
        }
        snprintf(ssid, sizeof(ssid), "%s", arg);
        Serial.println("hx: ok, now 'hx pass <password>' ('hx pass' alone for an open network)");
        break;
    case hxlitecmd::PASS:
        if (!ssid[0])
            Serial.println("hx: error, send 'hx ssid <name>' first");
        else if (!hxlitecmd::okPass(arg))
            Serial.println("hx: error, a Wi-Fi password is 8 to 63 characters");
        else if (!m.wifiJoin(ssid, arg))
            Serial.println("hx: error, couldn't save it");
        else {
            setWeb(m, true);
            Serial.println("hx: ok, saved and joining; 'hx status' shows the address and PIN");
        }
        ssid[0] = 0;
        break;
    case hxlitecmd::WEB_ON:
    case hxlitecmd::WEB_OFF:
        setWeb(m, cmd == hxlitecmd::WEB_ON);
        status(m);
        break;
    case hxlitecmd::NEWPIN:
        m.newWebPin();
        status(m);
        break;
    case hxlitecmd::TZ: { // the screen's clock: whole hours go to MeshCore's setting, the rest to Hoptics' minutes
        int min = 0;
        if (!hxlitecmd::tzMinutes(arg, min) || !m.setSetting("tz", min / 60))
            Serial.println("hx: error, the time zone is minutes from UTC, like -480 or 330");
        else {
            m.setUiPref("tz_min", (min < 0 ? -min : min) % 60);
            Serial.println("hx: ok, time zone set");
        }
        break;
    }
    case hxlitecmd::FEED_ON:
    case hxlitecmd::FEED_OFF: // the radio's own connection to the live feed, as on the kits (More > Connect > Live feed)
        if (cmd == hxlitecmd::FEED_ON && !m.feed().server[0]) {
            Serial.println("hx: error, set your region's CoreScope server first: hx feed server <address>");
            break;
        }
        m.setFeed(cmd == hxlitecmd::FEED_ON);
        Serial.println(cmd == hxlitecmd::FEED_ON ? "hx: ok, internet feed on (it starts once Wi-Fi is up; receive only)"
                                                 : "hx: ok, internet feed off");
        break;
    case hxlitecmd::FEED_SERVER:
        if (!hxlitecmd::okFeedServer(arg) || !m.setFeedServer(arg))
            Serial.println("hx: error, give a CoreScope address like scope.sacmesh.org or wss://host/ws");
        else
            Serial.println("hx: ok, feed server saved");
        break;
    case hxlitecmd::FEED_REGION: {
        char r[hxregion::TEXT_MAX];
        if (!hxlitecmd::feedRegion(arg, r) || !m.setFeedRegion(r))
            Serial.println("hx: error, give 3-letter region codes like SMF or SMF,RNO, or all");
        else if (r[0])
            Serial.printf("hx: ok, feed only from %s observers\n", r);
        else
            Serial.println("hx: ok, feed from every region the server has");
        break;
    }
    case hxlitecmd::GPS: { // how it is doing, never where it is
        bool on = false, fix = false;
        char how[150];
        const bool found = m.gpsFound(how, sizeof(how));
        const int sats = m.gpsSatellites(on, fix);
        if (!found)
            Serial.println("hx: gps not found when the node started; attach it with the power off, then start the node");
        else if (!on)
            Serial.println("hx: gps found, off");
        else
            Serial.printf("hx: gps found, on, %s, %d satellites\n", fix ? "fix" : "searching", sats);
        if (how[0])
            Serial.printf("hx: gps %s\n", how);
        break;
    }
    case hxlitecmd::HELP:
        Serial.println("hx: commands: hx status | hx gps | hx ssid <name> | hx pass <password> | hx web on | hx web off | hx newpin | hx tz <minutes from UTC>"
                       " | hx feed on | hx feed off | hx feed server <address> | hx feed region <SMF or SMF,RNO, or all>");
        break;
    default:
        Serial.println("hx: error, no such command ('hx help' lists them)");
    }
}
} // namespace

void begin(hx::Model &)
{
    user_btn.begin();
#ifdef P_LORA_TX_LED
    pinMode(P_LORA_TX_LED, OUTPUT);
#endif
    hasOled = oledOn = hxhal::smallScreen();
    pressedAt = millis();
}

void loop(hx::Model &m, uint32_t ms)
{
    ledTick(ms);
    // nothing to draw means nothing to draw it for: the processor eases off to 80 MHz, which still carries the radio,
    // Wi-Fi and Bluetooth. Re-stated every few seconds, since the screens set it for their own reasons too
    if (ms - easedAt > 5000) {
        easedAt = ms;
        m.setBacklight(hasOled && oledOn ? 1 : 0);
    }
    const hx::WebStatus w = m.web();
    if (!ledLeft && !hasOled && lowBatt && ms - lowAt > 30000) { // the only way a board with no screen can say it
        lowAt = ms;
        blink(2, 120);
    }
    if (!ledLeft && hxota::waiting())
        blink(1, 100); // fast: an update is waiting for the button
    else if (!ledLeft && !hasOled && w.on && !w.running)
        blink(1, 500); // slow: joining Wi-Fi

    for (int i = 0; i < 64 && Serial.available(); i++)
        if (usb.feed((char)Serial.read())) {
            command(m, usb.buf);
            usb.clear();
        }

    const int ev = user_btn.check();
    bool redraw = false;
    if (hxota::waiting() && hasOled && !oledOn)
        redraw = true; // the question is worth waking the screen for
    if (ev != BUTTON_EVENT_NONE) {
        pressedAt = ms;
        redraw = true;
        const uint8_t on = hasOled ? page : (uint8_t)WEB;
        if (hasOled && !oledOn)
            ; // the press that wakes the screen only wakes it
        else if (hxota::waiting()) {
            // an update is installed by two clicks, a press nothing else here uses: a hold (the everyday press, which
            // turns the web page on and off) only ever turns it down, so someone signed in to the page can't leave an
            // update waiting for the owner's next ordinary press to install
            if (ev == BUTTON_EVENT_DOUBLE_CLICK)
                m.updateAnswer(true);
            else if (ev == BUTTON_EVENT_LONG_PRESS)
                m.updateAnswer(false);
        } else if (ev == BUTTON_EVENT_CLICK)
            page = (page + 1) % PAGES;
        else if (ev == BUTTON_EVENT_DOUBLE_CLICK)
            page = (page + PAGES - 1) % PAGES;
        else if (ev == BUTTON_EVENT_LONG_PRESS && on == WEB)
            setWeb(m, !w.on);
        else if (ev == BUTTON_EVENT_LONG_PRESS && on == ADVERT) {
            if (m.sendAdvert(true))
                advertAt = ms | 1;
            blink(1, 150);
        } else if (ev == BUTTON_EVENT_LONG_PRESS && on == SITE) {
            uint32_t wait = 0;
            siteSaid = hxsite::request(ms, &wait) == hxsite::Ask::TooSoon;
            siteSaidAt = ms;
            siteWait = wait;
            blink(1, 150);
        } else if (ev == BUTTON_EVENT_TRIPLE_CLICK && on == WEB) {
            m.newWebPin(); // signs every browser out and clears every lock
            blink(3, 120);
        }
    }
    if (!hasOled)
        return;
    if (redraw && !oledOn) {
        oled.turnOn();
        oledOn = true;
        pressedAt = ms;
    } else if (oledOn && !hxota::waiting() && ms - pressedAt > SCREEN_MS) {
        oled.turnOff();
        oledOn = false;
    }
    if (oledOn && (redraw || ms - drawnAt > 500)) {
        drawnAt = ms;
        draw(m);
    }
}
void lowBattery(bool low)
{
    if (low != lowBatt)
        drawnAt = 0; // redraw the page with the line on it, or without
    lowBatt = low;
}

// The board is about to go dark. Everything here blocks: there is nothing left to be on time for
void goodbye(const char *line1, const char *line2)
{
    if (hasOled) {
        if (!oledOn)
            oled.turnOn();
        oled.startFrame();
        oled.setColor(UIColor::primary_txt);
        oled.setTextSize(1);
        row(2, line1);
        row(4, line2);
        oled.endFrame();
    }
    for (int i = 0; i < 3; i++) { // and in the dark, a long goodbye on the LED
        led(true);
        delay(400);
        led(false);
        delay(400);
    }
    delay(hasOled ? 2200 : 0); // long enough to read
}
} // namespace hxlite

// asked once, early in start-up (HopticsDisplay::begin): with no screen MeshCore keeps its fixed Bluetooth PIN, 123456,
// as its own screenless builds do, since a new PIN at each start would have nowhere to show
#ifdef HELTEC_RC32
// The RC32's TFT is an add-on and its driver's begin() can't tell when it isn't there, so ask the panel for its ID
// (command 0x04, read back on the shared data line) before trusting it. Only the NV3001B's own ID counts as a screen:
// a wrong "yes" would show the Bluetooth PIN on a screen nobody has, so anything else means no screen.
namespace
{
uint32_t panelId()
{
    constexpr uint32_t PANEL_ID = 0x300101;
    pinMode(PIN_TFT_EN, OUTPUT);
    digitalWrite(PIN_TFT_EN, PIN_TFT_EN_ACTIVE); // the panel's power
    pinMode(PIN_TFT_CS, OUTPUT);
    digitalWrite(PIN_TFT_CS, HIGH);
    pinMode(PIN_TFT_DC, OUTPUT);
    pinMode(PIN_TFT_SCL, OUTPUT);
    digitalWrite(PIN_TFT_SCL, LOW);
    pinMode(PIN_TFT_RST, OUTPUT);
    digitalWrite(PIN_TFT_RST, HIGH);
    delay(120);
    digitalWrite(PIN_TFT_RST, LOW);
    delay(20);
    digitalWrite(PIN_TFT_RST, HIGH);
    delay(120);

    auto clock = [] {
        delayMicroseconds(5);
        digitalWrite(PIN_TFT_SCL, HIGH);
        delayMicroseconds(5);
        digitalWrite(PIN_TFT_SCL, LOW);
    };
    digitalWrite(PIN_TFT_CS, LOW);
    pinMode(PIN_TFT_SDA, OUTPUT);
    digitalWrite(PIN_TFT_DC, LOW); // a command
    for (uint8_t cmd = 0x04, i = 0; i < 8; i++, cmd <<= 1) {
        digitalWrite(PIN_TFT_SDA, (cmd & 0x80) ? HIGH : LOW);
        clock();
    }
    pinMode(PIN_TFT_SDA, INPUT_PULLUP); // no panel: the line floats high and reads 0xFFFFFF
    digitalWrite(PIN_TFT_DC, HIGH);
    clock(); // one dummy clock before the ID
    uint32_t id = 0;
    for (int i = 0; i < 24; i++) {
        delayMicroseconds(5);
        id = (id << 1) | (digitalRead(PIN_TFT_SDA) ? 1u : 0u);
        digitalWrite(PIN_TFT_SCL, HIGH);
        delayMicroseconds(5);
        digitalWrite(PIN_TFT_SCL, LOW);
    }
    digitalWrite(PIN_TFT_CS, HIGH);
    pinMode(PIN_TFT_SDA, OUTPUT);
    Serial.printf("hoptics: TFT id 0x%06lx\n", (unsigned long)id);
    if (id == PANEL_ID)
        return id;
    digitalWrite(PIN_TFT_EN, !PIN_TFT_EN_ACTIVE); // nothing there: leave it unpowered
    return 0;
}
} // namespace
#endif

bool hxhal::smallScreen(void)
{
    static int8_t found = -1;
    if (found < 0) {
#ifdef HELTEC_RC32
        found = (panelId() && hxlite::oled.begin()) ? 1 : 0;
#else
        found = hxlite::oled.begin() ? 1 : 0;
#endif
    }
    return found == 1;
}
#endif
