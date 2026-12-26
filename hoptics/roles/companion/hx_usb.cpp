// Hoptics-MC: the USB commands (see hx_usb.h). MIT licence.
#ifdef HOPTICS_UI
#include "hx_usb.h"
#include "hx_litecmd.h"
#include <Arduino.h>

namespace hxusb
{
namespace
{
hxlitecmd::Line usb;
char ssid[33] = ""; // typed over USB, waiting for its password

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
    Serial.printf("hx: web pin %s\n", w.pin);
    Serial.printf("hx: bluetooth pin %06lu\n", (unsigned long)m.bluetoothPin());
}

void command(hx::Model &m, const char *line, WebFn setWeb)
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
    case hxlitecmd::HELP:
        Serial.println("hx: commands: hx status | hx ssid <name> | hx pass <password> | hx web on | hx web off | hx newpin | hx tz <minutes from UTC>"
                       " | hx feed on | hx feed off | hx feed server <address>");
        break;
    default:
        Serial.println("hx: error, no such command ('hx help' lists them)");
    }
}
} // namespace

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

void poll(hx::Model &m, WebFn setWeb)
{
    for (int i = 0; i < 64 && Serial.available(); i++)
        if (usb.feed((char)Serial.read())) {
            command(m, usb.buf, setWeb);
            usb.clear();
        }
}
} // namespace hxusb
#endif
