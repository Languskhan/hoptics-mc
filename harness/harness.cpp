// Hoptics-MC PC harness: renders every screen with demo data into PPM files, no radio needed.
//   harness <W> <H> <outdir>
// MIT licence, see LICENSE.
#include "hx_ui.h"
#include "hx_themes.h"
#include "reach_demo.h"
#include "lvgl.h"
#include "map/hx_tiles.h"
#include <thread>
#include <cmath>
#include <sys/stat.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <array>
#include <functional>
#include <chrono>
#include <map>
#include <string>
#include <vector>

static int WD = 320, HT = 240;
static uint16_t *fb;
static uint32_t fakeMs = 0;
static const uint32_t NOW = 1795640000; // a fixed "now" so screenshots are repeatable

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const uint16_t *s = (const uint16_t *)px;
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++)
            fb[y * WD + x] = *s++;
    lv_display_flush_ready(d);
}
static uint32_t tick_cb(void) { return fakeMs; }
static hx::App *gApp = nullptr;

class Fake : public hx::Model
{
  public:
    std::vector<hx::Contact> contacts;
    std::vector<hx::Channel> channels;
    std::map<std::string, int> prefs;
    bool bt = true, rep = false;
    hx::Radio rad;
    uint32_t ver = 1, nextId = 100;
    char name[32] = "Bluffs T-Deck";

    Fake()
    {
        struct D {
            const char *n;
            hx::NodeType t;
            int hops;
            int agoS;
            double la, lo;
        } d[] = {{"Folsom Ridge Rptr", hx::NodeType::Repeater, 0, 40, 38.69, -121.17},
                 {"Citrus Ridge Rptr", hx::NodeType::Repeater, 1, 300, 38.62, -121.30},
                 {"Hilltop Base", hx::NodeType::Chat, 0, 90, 38.58, -121.44},
                 {"Auburn W6EK", hx::NodeType::Repeater, 2, 1200, 38.90, -121.07},
                 {"SacMesh Room", hx::NodeType::Room, 1, 2400, 0, 0},
                 {"Trail Tracker", hx::NodeType::Chat, 3, 600, 38.75, -121.10},
                 {"Weather Stn", hx::NodeType::Sensor, 1, 5000, 38.66, -121.20},
                 {"Dennis Mobile", hx::NodeType::Chat, -1, 9000, 0, 0},
                 {"Rocklin Hill", hx::NodeType::Repeater, 2, 700, 38.79, -121.24}};
        for (auto &x : d) {
            hx::Contact c;
            strncpy(c.name, x.n, sizeof(c.name) - 1);
            c.type = x.t;
            c.pathLen = x.hops;
            c.lastHeard = NOW - x.agoS;
            c.lastAdvert = NOW - x.agoS - 30;
            for (int i = 0; i < 6; i++)
                c.key[i] = (uint8_t)(x.n[i] * 31 + i * 17);
            if (x.la != 0) {
                c.hasPos = true;
                c.lat = (int32_t)(x.la * 1e6);
                c.lon = (int32_t)(x.lo * 1e6);
            }
            contacts.push_back(c);
        }
        const char *ch[] = {"Public", "smf", "alerts", "#test"}; // #test: a #hashtag channel, named with its "#"
        for (int i = 0; i < 4; i++) {
            hx::Channel c;
            c.index = i;
            strcpy(c.name, ch[i]);
            channels.push_back(c);
        }
    }
    std::map<std::string, int32_t> settings = {{"hash_mode", 1}, {"multi_acks", 1}, {"rx_boost", 1}, {"cad", 0}, {"add_mode", 1},
                                               {"add_chat", 1}, {"add_rep", 1}, {"add_room", 0}, {"add_sensor", 0}, {"add_hops", 0},
                                               {"add_full", 1}, {"gps", 1}, {"gps_int", 60}, {"adv_loc", 1}, {"tel_base", 1},
                                               {"tel_loc", 0}, {"tel_env", 1}, {"tz", -8}, {"ble_pin", 0}, {"reboot", 0}, {"agc_int", 0}};
    std::string scope;
    // the site check, as on a hilltop near a cell site: a high floor, an overloaded front end, cellular just below the band
    int noiseHistory(int16_t *out, int max) const override
    {
        const int n = std::min(max, 288);
        for (int i = 0; i < n; i++)
            out[i] = (int16_t)(-101 + (i % 7) - 3);
        return n;
    }
    bool siteGainStep(int16_t &boosted, int16_t &saving) override
    {
        boosted = -101, saving = -107;
        return true;
    }
    int siteScan(float start, float step, int16_t *out, int max) override
    {
        for (int i = 0; i < max; i++) {
            const float f = start + step * i;
            // a cell site close by: about -48 dBm in every slice of 869-894 MHz, and a weaker pager
            out[i] = (int16_t)(f >= 869 && f <= 894 ? -48 : f >= 929 && f <= 931 ? -70 : -108);
        }
        return max;
    }
    bool getSetting(const char *k, int32_t &v) const override
    {
        auto it = settings.find(k);
        if (it == settings.end())
            return false;
        v = it->second;
        return true;
    }
    bool setSetting(const char *k, int32_t v) override
    {
        if (!settings.count(k))
            return false;
        settings[k] = v;
        return true;
    }
    bool getSettingText(const char *k, char *out, size_t n) const override
    {
        if (strcmp(k, "scope"))
            return false;
        snprintf(out, n, "%s", scope.c_str());
        return true;
    }
    bool setSettingText(const char *k, const char *t) override
    {
        if (strcmp(k, "scope"))
            return false;
        scope = t;
        return true;
    }
    hx::Role role() const override { return hx::Role::Companion; }
    const char *nodeName() const override { return name; }
    void pubKey(uint8_t out[32]) const override
    {
        for (int i = 0; i < 32; i++)
            out[i] = (uint8_t)(i * 37 + 11);
    }
    const char *firmwareVersion() const override { return "0.3.0-beta (MeshCore v1.19.0)"; }
    const char *boardName() const override { return WD > HT ? "LilyGO T-Deck Plus" : "Heltec V4 + touch kit"; }
    uint32_t now() const override { return NOW; }
    int batteryPercent() const override { return 82; }
    uint16_t batteryMv() const override { return 3950; }
    bool appConnected() const override { return true; }
    bool pinOn = false, pinFail = false;
    int32_t pinLa = 0, pinLo = 0;
    bool canPinPosition() const override { return true; }
    bool pinnedPosition(int32_t &la, int32_t &lo) const override { return la = pinLa, lo = pinLo, pinOn; }
    bool pinPosition(int32_t la, int32_t lo) override
    {
        if (pinFail)
            return false;
        pinLa = la, pinLo = lo, pinOn = true;
        return true;
    }
    void unpinPosition() override { pinOn = false; }
    bool gpsFix(int32_t &la, int32_t &lo) const override
    {
        la = 38691000, lo = -121234000;
        return true;
    }
    const char *cityName() const override { return "Orangevale"; } // the city locator, as on a T-Deck with cities.bin
    bool cityInfo(char *out, size_t n) const override
    {
        snprintf(out, n, "%s", cityName());
        return true;
    }
    hx::Radio radio() const override { return rad; }
    hx::Stats stats() const override
    {
        hx::Stats s;
        s.rx = 1834, s.tx = 211, s.uptimeS = 3 * 3600 + 25 * 60, s.noiseFloor = -112;
        return s;
    }
    size_t contactCount() const override { return contacts.size(); }
    bool contactAt(size_t i, hx::Contact &o) const override
    {
        if (i >= contacts.size())
            return false;
        o = contacts[i];
        return true;
    }
    bool findContact(const uint8_t k[6], hx::Contact &o) const override
    {
        for (auto &c : contacts)
            if (!memcmp(c.key, k, 6)) {
                o = c;
                return true;
            }
        return false;
    }
    size_t channelCount() const override { return channels.size(); }
    bool channelAt(size_t i, hx::Channel &o) const override
    {
        if (i >= channels.size())
            return false;
        o = channels[i];
        return true;
    }
    uint32_t contactsVersion() const override { return ver; }
    uint32_t sendText(const hx::ConvKey &, const char *) override { return nextId++; }
    // Reach: a made-up server
    ReachDemo rx;
    bool reachSupported() const override { return true; }
    bool reachPacket(const uint8_t h[8]) override { return rx.ask(hxr::Result::PACKET, h); }
    bool reachLinks() override { return rx.ask(hxr::Result::LINKS, nullptr); }
    const hxr::Result *reach() const override { return const_cast<ReachDemo &>(rx).get(); }
    void reachDrop() override { rx.drop(); }
    bool sendTrace(const uint8_t *, int n) override { rx.traceN = n, rx.traceAt = lv_tick_get(); return true; }
    Trace trace() const override { return rx.trace(); }
    bool sendAdvert(bool) override { return true; }
    int chasquiLevel() const override { return WD > HT ? 2 : 1; } // the T-Deck's full page in landscape
    int addPrivateChannel(const char *n, const uint8_t k[16]) override
    {
        for (auto &c : channels)
            if (!strcmp(c.name, n))
                return -2;
        hx::Channel c;
        c.index = (uint8_t)channels.size();
        snprintf(c.name, sizeof(c.name), "%s", n);
        channels.push_back(c);
        memcpy(teamKey, k, 16);
        return c.index;
    }
    int joinHashChannel(const char *n) override
    {
        hx::Channel c;
        c.index = (uint8_t)channels.size();
        snprintf(c.name, sizeof(c.name), "%s%s", n[0] == '#' ? "" : "#", n);
        for (const char *p = c.name + 1; *p; p++)
            if (!(isdigit((unsigned char)*p) || islower((unsigned char)*p) || *p == '-'))
                return -1;
        for (auto &o : channels)
            if (!strcmp(o.name, c.name))
                return o.index;
        channels.push_back(c);
        return c.index;
    }
    bool removeChannel(uint8_t i) override { if (i >= channels.size()) return false; channels.erase(channels.begin() + i); return true; }
    bool channelTeamCode(uint8_t, char out[34]) const override { chq_code_make(teamKey, out); return true; }
    bool channelPrint(uint8_t i, uint8_t out[4]) const override { if (i >= channels.size()) return false; memcpy(out, teamKey, 4); return true; }
    uint8_t teamKey[16] = {};
    void randomBytes(uint8_t *o, size_t n) override { for (size_t i = 0; i < n; i++) o[i] = (uint8_t)rand(); }
    bool resetPath(const uint8_t *) override { return true; }
    bool canFavourite(const uint8_t k[6]) const override { hx::Contact c; return findContact(k, c); }
    bool setFavourite(const uint8_t k[6], bool on) override
    {
        for (auto &c : contacts)
            if (!memcmp(c.key, k, 6))
                return c.favourite = on, true;
        return false;
    }
    bool setNodeName(const char *n) override
    {
        strncpy(name, n, 31);
        return true;
    }
    bool setRadio(const hx::Radio &r) override
    {
        rad = r;
        return true;
    }
    int updateAns = -1; // the last answer to the update question: 1 install, 0 keep this build
    void updateAnswer(bool install) override { updateAns = install; }
    bool bluetoothEnabled() const override { return bt; }
    uint32_t bluetoothPin() const override { return 482913; }
    bool setBluetooth(bool on) override
    {
        bt = on;
        return true;
    }
    bool repeatEnabled() const override { return rep; }
    bool setRepeat(bool on) override
    {
        rep = on;
        return true;
    }
    int uiPref(const char *k, int d) const override
    {
        auto it = prefs.find(k);
        if (it == prefs.end() && !strcmp(k, hx::THEME_KEY) && getenv("HX_THEME")) // the whole run in one theme
            return atoi(getenv("HX_THEME"));
        return it == prefs.end() ? d : it->second;
    }
    void setUiPref(const char *k, int v) override { prefs[k] = v; }
    void setBacklight(uint8_t) override {}
    bool hasKeyboard() const override { return WD > HT; } // portrait = the Heltec kits: on-screen keyboard
    bool hasKeyLight() const override { return WD > HT; }  // the T-Deck's keyboard light
    bool hasSound() const override { return true; }        // the More > Sound card
    int keyLightLevel = -1;
    void setKeyLight(uint8_t v) override { keyLightLevel = v; }
    // Wi-Fi: connected, with a few networks around
    bool wifiSupported() const override { return true; }
    hx::WifiStatus wifi() const override
    {
        hx::WifiStatus w;
        w.state = hx::WifiStatus::CONNECTED;
        strcpy(w.ssid, "Home-WiFi");
        strcpy(w.ip, "192.168.1.50");
        w.rssi = -58;
        w.clockFromInternet = true;
        return w;
    }
    // the live feed: on, connected
    bool feedOn = true;
    std::string feedSrv = "scope.sacmesh.org", feedReg = "SMF";
    bool feedSupported() const override { return true; }
    hx::FeedStatus feed() const override
    {
        hx::FeedStatus f;
        f.state = feedOn ? hx::FeedStatus::LIVE : hx::FeedStatus::OFF;
        snprintf(f.server, sizeof(f.server), "%s", feedSrv.c_str());
        snprintf(f.region, sizeof(f.region), "%s", feedReg.c_str());
        f.observers = 25;
        f.packets = 1834;
        f.messages = 2;
        return f;
    }
    void setFeed(bool on) override { feedOn = on; }
    bool setFeedServer(const char *u) override
    {
        feedSrv = u;
        return true;
    }
    bool setFeedRegion(const char *r) override
    {
        feedReg = r;
        return true;
    }
    int wifiScanResults(hx::WifiNet *out, int max) override
    {
        const char *n[4] = {"Home-WiFi", "Garage-AP", "xfinitywifi", "Neighbors 2.4"};
        const int8_t r[4] = {-58, -66, -79, -86};
        int c = std::min(4, max);
        for (int i = 0; i < c; i++) {
            strcpy(out[i].ssid, n[i]);
            out[i].rssi = r[i];
            out[i].open = i == 2;
        }
        return c;
    }

    // a repeater being managed: answers a moment later, as one would over the air
    std::vector<std::pair<uint32_t, std::function<void()>>> later;
    std::map<std::string, std::string> rset = {{"name", "Folsom Ridge Rptr"}, {"lat", "38.69"}, {"lon", "-121.17"},
                                               {"radio", "909.875,62.5,9,5"}, {"tx", "22"}, {"radio.rxgain", "on"},
                                               {"cad", "off"}, {"repeat", "on"}, {"flood.max", "64"},
                                               {"flood.max.advert", "8"}, {"loop.detect", "minimal"}, {"path.hash.mode", "1"},
                                               {"advert.interval", "120"}, {"flood.advert.interval", "12"}, {"af", "1.0"},
                                               {"rxdelay", "0.0"}, {"txdelay", "0.5"}, {"direct.txdelay", "0.3"},
                                               {"guest.password", "guest"}, {"allow.read.only", "off"}};
    std::map<std::string, std::string> kept, files;
    bool saveData(const char *n, const std::string &d) override
    {
        files[n] = d;
        return true;
    }
    bool loadData(const char *n, std::string &o) const override
    {
        auto it = files.find(n);
        if (it == files.end())
            return false;
        o = it->second;
        return true;
    }
    static std::array<uint8_t, 6> K(const uint8_t *k)
    {
        std::array<uint8_t, 6> a;
        memcpy(a.data(), k, 6);
        return a;
    }
    uint32_t remoteLogin(const uint8_t k[6], const char *pw) override
    {
        auto key = K(k);
        bool ok = strcmp(pw, "wrong") != 0;
        if (ok)
            later.push_back({fakeMs + 700, [=] { gApp->onRemoteLogin(key.data(), true, 3); }});
        return 6000;
    }
    uint32_t remoteStatus(const uint8_t k[6]) override
    {
        auto key = K(k);
        later.push_back({fakeMs + 900, [=] {
                             hx::RemoteStatus s;
                             s.battMv = 4120, s.txQueue = 0, s.noiseFloor = -116, s.lastRssi = -97, s.lastSnr4 = 26;
                             s.rx = 48210, s.tx = 12904, s.airtimeS = 3100, s.uptimeS = 9 * 86400 + 4 * 3600 + 1200;
                             s.sentFlood = 11020, s.sentDirect = 1884, s.recvFlood = 40211, s.recvDirect = 7999;
                             s.dupFlood = 18230, s.dupDirect = 412, s.hasRx = true, s.rxAirtimeS = 21400, s.rxErrors = 311;
                             gApp->onRemoteStatus(key.data(), s);
                         }});
        return 6000;
    }
    uint32_t remoteNeighbours(const uint8_t k[6]) override
    {
        auto key = K(k);
        later.push_back({fakeMs + 900, [=] {
                             hx::RemoteNeighbour n[5];
                             const int idx[5] = {1, 3, 8, -1, 5};
                             const int8_t snr[5] = {38, 21, 6, -14, -31};
                             const uint32_t ago[5] = {95, 640, 1800, 7300, 26000};
                             for (int i = 0; i < 5; i++) {
                                 if (idx[i] >= 0)
                                     memcpy(n[i].key, contacts[idx[i]].key, 6);
                                 else
                                     memcpy(n[i].key, "\xa1\x07\x5c\x33\x90\x12", 6);
                                 n[i].snr4 = snr[i], n[i].heardAgoS = ago[i];
                             }
                             gApp->onRemoteNeighbours(key.data(), 5, n, 5);
                         }});
        return 6000;
    }
    // a BME280 on the I2C bus: temperature 21.4 C, humidity 48.5 %, pressure 1013.2 hPa (Cayenne LPP, channel 2)
    int localTelemetry(uint8_t *out, int max) override
    {
        static const uint8_t lpp[] = {2, 103, 0x00, 0xD6, 2, 104, 97, 2, 115, 0x27, 0x94};
        if (max < (int)sizeof(lpp))
            return 0;
        memcpy(out, lpp, sizeof(lpp));
        return (int)sizeof(lpp);
    }
    uint32_t remoteTelemetry(const uint8_t k[6]) override
    {
        auto key = K(k);
        later.push_back({fakeMs + 900, [=] {
                             const uint8_t lpp[] = {1, 116, 0x01, 0x9C, 1, 103, 0x01, 0x3B, 2, 104, 90, 2, 115, 0x27, 0x94};
                             gApp->onRemoteTelemetry(key.data(), lpp, sizeof(lpp));
                         }});
        return 6000;
    }
    uint32_t remoteAccessList(const uint8_t k[6]) override
    {
        auto key = K(k);
        later.push_back({fakeMs + 900, [=] {
                             hx::RemoteClient c[2];
                             memcpy(c[0].key, contacts[2].key, 6);
                             c[0].perms = 3;
                             memcpy(c[1].key, "\x5e\x11\x02\xc8\x7a\x44", 6);
                             c[1].perms = 2;
                             gApp->onRemoteAccessList(key.data(), c, 2);
                         }});
        return 6000;
    }
    uint32_t remoteCommand(const uint8_t k[6], const char *cmd) override
    {
        auto key = K(k);
        std::string c = cmd, r;
        if (c.rfind("get ", 0) == 0) {
            auto it = rset.find(c.substr(4));
            r = it != rset.end() ? "> " + it->second : (c == "get owner.info" ? "> " : "??: " + c.substr(4));
        } else if (c.rfind("set ", 0) == 0) {
            size_t sp = c.find(' ', 4);
            rset[c.substr(4, sp - 4)] = c.substr(sp + 1);
            r = "OK";
        } else if (c == "ver")
            r = "v1.11.0 (Build: 12-Nov-2026)";
        else if (c == "clock")
            r = "02:13 - 26/11/2026 UTC";
        else if (c == "neighbors")
            r = "5ad3e1:120:38\n7c0b2a:640:21";
        else
            r = "OK";
        later.push_back({fakeMs + 500, [=] { gApp->onRemoteReply(key.data(), r.c_str()); }});
        return 5000;
    }
    bool savedPassword(const uint8_t k[6], char *out, size_t n) const override
    {
        auto it = kept.find(std::string((const char *)k, 6));
        if (it == kept.end())
            return false;
        snprintf(out, n, "%s", it->second.c_str());
        return true;
    }
    void savePassword(const uint8_t k[6], const char *pw) override
    {
        if (pw && *pw)
            kept[std::string((const char *)k, 6)] = pw;
        else
            kept.erase(std::string((const char *)k, 6));
    }
};

static std::string outDir = "shots";
static Fake *gFake = nullptr;
static void pump(int ms)
{
    for (int i = 0; i < ms; i += 10) {
        fakeMs += 10;
        if (gFake) // answers that are due
            for (size_t j = 0; j < gFake->later.size(); j++)
                if (gFake->later[j].first <= fakeMs) {
                    auto f = gFake->later[j].second;
                    gFake->later.erase(gFake->later.begin() + j--);
                    f();
                }
        if (gApp)
            gApp->loop(fakeMs);
        lv_timer_handler();
    }
    lv_refr_now(nullptr);
}
namespace hx {
struct HarnessAccess {
    static lv_obj_t *cust(App &a, int i) { return i == 0 ? a.custFreq : i == 1 ? a.custBw : i == 2 ? a.custSf : a.custCr; }
    static lv_obj_t *preset(App &a) { return a.setPreset; }
    static void apply(App &a) { a.applyCustom(); }
    static void stat(App &a, int i) { a.openStat(i); }
    static void remotePage(App &a, int p) { a.rmShowPage(p); }
    static void saveChats(App &a) { a.saveChats(); }
    static std::string lastLine(App &a, const ConvKey &k, bool from) // the newest line in a conversation
    {
        const App::Line &l = a.conv(k).lines.back();
        return from ? l.from : l.text;
    }
    static void lock(App &a) { a.lock(); }
    static lv_obj_t *volume(App &a) { return a.setVol; }
    static void more(App &a, int s) { a.openMore(s); }
    static lv_obj_t *siteBtn(App &a) { return a.siteBtn; }
    static lv_obj_t *siteOut(App &a) { return a.siteOut; }
    static int tab(App &a) { return a.tab; }
    static double mapX(App &a) { return a.mapCX; }
    static double mapY(App &a) { return a.mapCY; }
    static int mapZ(App &a) { return a.mapZ; }
    static void mapView(App &a, int z, double x, double y) { a.mapZ = z, mapTo(a, x, y); }
    static void mapFit(App &a) { a.mapFit(); }
    static void mapTo(App &a, double x, double y) { a.mapCX = x, a.mapCY = y, a.mapScaleChanged(); }
    static int sec(App &a) { return a.moreOpen; }
    static void askApply(App &a) { a.askApply(); }
    static bool asking(App &a) { return a.askBox && !lv_obj_has_flag(a.askBox, LV_OBJ_FLAG_HIDDEN); }
    static lv_obj_t *quick(App &a, int i) { return a.quickTile[i]; }
    static void unlock(App &a) { a.unlock(); }
    static bool locked(App &a) { return a.lockObj != nullptr; }
    static bool awake(App &a) { return a.awake; }
    static bool finding(App &a) { return a.finding(); }
    static bool nodeOpen(App &a) { return a.topOverlay() == a.nodeOv; }
    static uint32_t rows(App &a) { return lv_obj_get_child_count(a.nodeList); }
    static std::string rowName(lv_obj_t *r) { return lv_label_get_text(lv_obj_get_child(r, 1)); }
    static std::string firstRow(App &a) { return rowName(lv_obj_get_child(a.nodeList, 0)); }
    static std::string focusRow(App &a) // the name on the node row the keys are on
    {
        lv_obj_t *f = lv_group_get_focused(a.group);
        return f && lv_obj_get_parent(f) == a.nodeList ? rowName(f) : std::string();
    }
    static std::string more(App &a) { return lv_obj_has_flag(a.nodeMore, LV_OBJ_FLAG_HIDDEN) ? "" : lv_label_get_text(lv_obj_get_child(a.nodeMore, 0)); }
    static void tapMore(App &a) { lv_obj_send_event(a.nodeMore, LV_EVENT_CLICKED, nullptr); }
    static bool chipsOneRow(App &a) { return lv_obj_get_y(a.nodeChips[0]) == lv_obj_get_y(a.nodeChips[5]); }
    static bool onColour(App &a, int i) // a quick switch that is on shows it: its icon in the accent colour
    {
        lv_obj_t *ic = lv_obj_get_child(a.quickTile[i], 0);
        return lv_obj_has_state(a.quickTile[i], LV_STATE_CHECKED) == lv_obj_has_state(ic, LV_STATE_CHECKED);
    }
    static lv_obj_t *feedField(App &a) { return a.feedUrl; }
    static void tapChatInput(App &a) { lv_obj_send_event(a.chatInput, LV_EVENT_CLICKED, nullptr); }
    // the bubble of the newest message (mine or someone else's) in the open chat
    static lv_obj_t *bubble(App &a, bool mine)
    {
        const auto &ls = a.conv(a.chatKey).lines;
        for (auto it = ls.rbegin(); it != ls.rend(); ++it)
            if (it->mine == mine)
                for (uint32_t i = 0; i < lv_obj_get_child_count(a.chatMsgs); i++) {
                    lv_obj_t *b = lv_obj_get_child(lv_obj_get_child(a.chatMsgs, i), 0);
                    if (b && (uint32_t)(uintptr_t)lv_obj_get_user_data(b) == it->seq)
                        return b;
                }
        return nullptr;
    }
    static bool msgOpen(App &a) { return a.msgBox && !lv_obj_has_flag(a.msgBox, LV_OBJ_FLAG_HIDDEN); }
    static bool chatIsOpen(App &a) { return a.chatOpen; }
    static void msgAction(App &a, int act) { a.msgAction(act); }
    static std::string input(App &a) { return lv_textarea_get_text(a.chatInput); }
    static size_t lines(App &a) { return a.conv(a.chatKey).lines.size(); }
    static void refreshNodes(App &a) { a.refreshNodes(); }
    static void refreshChats(App &a) { a.refreshChats(); }
    static void renderChat(App &a) { a.renderChat(); }
    static void clearInput(App &a) { lv_textarea_set_text(a.chatInput, ""); }
    static void sendText(App &a, const char *t) { lv_textarea_set_text(a.chatInput, t); a.sendFromInput(); }
    static void keyOk(App &a, lv_obj_t *o)
    {
        a.keyClick = true;
        lv_obj_send_event(o, LV_EVENT_CLICKED, nullptr);
        a.keyClick = false;
    }
    static void tapRemoteField(App &a) { lv_obj_send_event(a.rmTypingTarget(), LV_EVENT_CLICKED, nullptr); }
    static void node(App &a, const uint8_t *k) { a.openNode(k); }
    static void remote(App &a, const uint8_t *k) { a.openRemote(k); }
    static void remoteAsk(App &a, int what) { a.rmAsk(what); }
    static void remoteScroll(App &a, int dy) { lv_obj_scroll_by_bounded(a.rmBody, 0, -dy, LV_ANIM_OFF); }
    static lv_obj_t *envCard(App &a) { return a.hEnvCard; }
    static std::string chanTitle(App &a, uint8_t ch)
    {
        ConvKey k;
        k.channel = ch;
        return a.convTitle(k);
    }
    static size_t envCount(App &a) { return a.envLines.size(); }
    static void channel(App &a, uint8_t ch)
    {
        ConvKey k;
        k.channel = ch;
        a.selectTab(App::T_CHATS);
        a.openChat(k);
    }
    // channels: the card in More > Messages
    static void chanJoin(App &a, const char *name, const char *key)
    {
        lv_textarea_set_text(a.chanName, name);
        lv_textarea_set_text(a.chanKeyIn, key);
        lv_obj_send_event(a.chanJoin, LV_EVENT_CLICKED, nullptr);
    }
    static bool chanKeyShown(App &a) { return !lv_obj_has_flag(a.chanKeyRow, LV_OBJ_FLAG_HIDDEN); }
    static void chanKeyPress(App &a) { lv_obj_send_event(a.chanKeyBtn, LV_EVENT_CLICKED, nullptr); }
    static std::string pinSays(App &a) { return lv_label_get_text(a.pinInfo); }
    static std::string chanKeyField(App &a) { return lv_textarea_get_text(a.chanKeyIn); }
    static std::string toastText(App &a) { return lv_label_get_text(a.toastLbl); }
    static lv_obj_t *chanRow(App &a, const char *has) // the row that says so, or null
    {
        for (uint32_t i = 0; i < lv_obj_get_child_count(a.chanList); i++) {
            lv_obj_t *r = lv_obj_get_child(a.chanList, (int32_t)i);
            lv_obj_t *l = lv_obj_check_type(r, &lv_label_class) ? r : lv_obj_get_child(r, 0);
            if (l && strstr(lv_label_get_text(l), has))
                return r;
        }
        return nullptr;
    }
    static size_t convLines(App &a, uint8_t ch)
    {
        for (const auto &c : a.convs)
            if (!c.key.dm && c.key.channel == ch)
                return c.lines.size();
        return 0;
    }
    static lv_obj_t *chatRow(App &a, const char *has) // the button on the Chats page that says so, or null
    {
        for (uint32_t i = 0; i < lv_obj_get_child_count(a.chatList); i++) {
            lv_obj_t *r = lv_obj_get_child(a.chatList, (int32_t)i), *l = lv_obj_get_child(r, 0);
            if (l && lv_obj_check_type(l, &lv_label_class) && strstr(lv_label_get_text(l), has))
                return r;
        }
        return nullptr;
    }
    static size_t dmCount(App &a)
    {
        size_t n = 0;
        for (const auto &c : a.convs)
            n += c.key.dm;
        return n;
    }
    static bool hasDm(App &a, const uint8_t *key)
    {
        for (const auto &c : a.convs)
            if (c.key.dm && !memcmp(c.key.key, key, 6))
                return true;
        return false;
    }
    static void pinType(App &a, const char *t) { lv_textarea_set_text(a.pinText, t), a.pinTyped(); }
    static void pinOnMap(App &a) { a.pinOnMap(); }
    static bool picking(App &a) { return a.mapPick; }
    static void openLocation(App &a) { a.selectTab(App::T_MORE), a.openMore(App::M_LOCATION); }
    static void pinShow(App &a) { lv_obj_scroll_to_view_recursive(a.pinText, LV_ANIM_OFF); }
    static unsigned unreadOf(App &a, uint8_t ch)
    {
        for (const auto &c : a.convs)
            if (!c.key.dm && c.key.channel == ch)
                return c.unread;
        return 0;
    }
    static int nodeFilter(App &a) { return a.nodeFilter; }
    static lv_obj_t *chatsLast(App &a) { return lv_obj_get_child(a.chatList, -1); }
    static void focusChat(App &a, int i) { lv_group_focus_obj(lv_obj_get_child(a.chatList, i)); }
    static bool chatFocused(App &a, int i) { return lv_group_get_focused(a.group) == lv_obj_get_child(a.chatList, i); }
    static void chanShow(App &a) { lv_obj_scroll_to_view_recursive(a.chanList, LV_ANIM_OFF); }
    // Chasqui
    static Chasqui &chq(App &a) { return *a.chq; }
    static void chqOpen(App &a) { a.openChq(); }
    static void reach(App &a) { a.openReach(); }
    static bool reachOpen(App &a) { return a.rc != nullptr; }
    static bool reachView(App &a) { return a.rcView(); }
    static void reachShow(App &a, int p) { a.rcShow(p); }
    static void reachRow(App &a, int i) { a.rcOpen(a.rcSent[(a.rcSentAt + App::kRcSent - i) % App::kRcSent].hash, PktType::GroupText, NOW - 130); }
    static void reachPick(App &a, int by) { a.rcPick(by); }
    static void reachTest(App &a) { a.rcTestStart(); }
    static std::string reachTitle(App &a) { return a.rcVerdict(); }
    static void reachScroll(App &a, int dy) { lv_obj_scroll_by_bounded(a.rcBody, 0, -dy, LV_ANIM_OFF); }
    static void reachWay(App &a, int i) { a.rcWay(i); }
    static void reachTrace(App &a) { a.rcTraceSend(); }
    static void chqClose(App &a) { a.closeChq(); }
    static void chqAsk(App &a, int k) { a.chqAskBox(k); }
    static void chqAnswer(App &a, bool y) { a.chqAnswer(y); }
    static void chqWhere(App &a, int i) { lv_dropdown_set_selected(a.chqBoxWhere, i); }
    static bool underCross(App &a, double la, double lo) // is this place at the middle of the map, where the cross is?
    {
        int32_t x, y;
        return a.mapXY((int32_t)lround(la * 1e6), (int32_t)lround(lo * 1e6), x, y) && abs(x - lv_obj_get_width(a.mapObj) / 2) <= 1 &&
               abs(y - lv_obj_get_height(a.mapObj) / 2) <= 1;
    }
    static int chqWhereNow(App &a) { return (int)lv_dropdown_get_selected(a.chqBoxWhere); }
    static bool chqAsking(App &a) { return a.chqBox && !lv_obj_has_flag(a.chqBox, LV_OBJ_FLAG_HIDDEN); }
    static int chqAskKind(App &a) { return a.chqAsk; }
    static lv_obj_t *focusedObj(App &a) { return lv_group_get_focused(a.group); }
    static bool panMode(App &a) { return a.mapPanMode; }
    static void tapChip(App &a, int i) { lv_obj_send_event(a.nodeChips[i], LV_EVENT_CLICKED, nullptr); }
    static bool toastUp(App &a) { return !lv_obj_has_flag(a.toastBox, LV_OBJ_FLAG_HIDDEN); }
    static void toastDown(App &a) { lv_obj_add_flag(a.toastBox, LV_OBJ_FLAG_HIDDEN); }
    static uint32_t unread(App &a, const ConvKey &k) { return (uint32_t)a.conv(k).unread; }
    static bool tapText(lv_obj_t *o, const char *has) // the button under o whose words have this
    {
        for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
            lv_obj_t *c = lv_obj_get_child(o, (int32_t)i);
            if (lv_obj_check_type(c, &lv_label_class) && strstr(lv_label_get_text(c), has))
                return lv_obj_send_event(o, LV_EVENT_CLICKED, nullptr), true;
            if (tapText(c, has))
                return true;
        }
        return false;
    }
    static bool tapNode(App &a, const char *has) { return tapText(a.nodeOvBody, has); }
    static void toPopUps(App &a) { lv_obj_scroll_to_view_recursive(a.notifList, LV_ANIM_OFF); }
    static void shutNode(App &a) { a.closeNode(); }
    static void mapCentreAt(App &a, double &x, double &y) { x = a.mapCX, y = a.mapCY; }
    static void chqFields(App &a, const char *name, const char *code)
    {
        lv_textarea_set_text(a.chqName, name);
        lv_textarea_set_text(a.chqCode, code);
    }
    static lv_obj_t *chqJoinBtn(App &a) { return lv_obj_get_child(a.chqOut, -1); }
    static void chqShowMore(App &a) { lv_obj_scroll_to_view_recursive(a.chqRepSw, LV_ANIM_OFF); }
    static void chqScroll(App &a, int dy) { lv_obj_scroll_by_bounded(a.chqBody, 0, -dy, LV_ANIM_OFF); }
    static void history(App &a)
    {
        static const uint16_t pm[30] = {3, 5, 4, 8, 6, 2, 3, 9, 12, 7, 5, 4, 6, 3, 2, 5, 8, 11, 6, 4, 3, 7, 5, 6, 9, 4, 3, 5, 6, 4};
        for (int i = 0; i < 30; i++) {
            a.perMin[i] = pm[i];
            a.noiseHist[i] = (int16_t)(-114 + (i % 5) - (i > 20 ? 0 : 2) + (i == 17 ? 9 : 0));
        }
    }
};
} // namespace hx

static void shot(const char *name)
{
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(nullptr);
    std::string p = outDir + "/" + name + ".ppm";
    FILE *f = fopen(p.c_str(), "wb");
    fprintf(f, "P6\n%d %d\n255\n", WD, HT);
    for (int i = 0; i < WD * HT; i++) {
        uint16_t c = fb[i];
        uint8_t rgb[3] = {(uint8_t)(((c >> 11) & 0x1f) * 255 / 31), (uint8_t)(((c >> 5) & 0x3f) * 255 / 63), (uint8_t)((c & 0x1f) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    printf("wrote %s\n", p.c_str());
}

#ifndef HX_HARNESS_NO_MAIN // the browser demo (demo/) reuses the fake model above and has its own main
// random taps, holds, drags, keys and traffic: looks for crashes only (build it with ASan/UBSan).
// HX_MONKEY=<seed> harness_land 320 240 dir; HX_MONKEY_S = seconds (45)
static lv_point_t mkAt;
static bool mkDown = false;
static int monkey(hx::App &app, uint32_t seed)
{
    using HA = hx::HarnessAccess;
    uint32_t x = seed * 2654435761u | 1;
    auto rnd = [&](uint32_t n) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x % n; };
    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, [](lv_indev_t *, lv_indev_data_t *d) { d->point = mkAt; d->state = mkDown ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED; });
    const uint32_t keys[] = {hx::K_UP, hx::K_DOWN, hx::K_LEFT, hx::K_RIGHT, hx::K_ENTER, hx::K_ENTER, hx::K_BACK, hx::K_HOME, hx::K_BKSP, hx::K_TAB, hx::K_QUICK};
    uint8_t key[16];
    for (int i = 0; i < 16; i++)
        key[i] = (uint8_t)(i * 7 + 3);
    char code[34], err[96];
    chq_code_make(key, code);
    const time_t end = time(nullptr) + (getenv("HX_MONKEY_S") ? atoi(getenv("HX_MONKEY_S")) : 45);
    unsigned long n = 0, joins = 0, leaves = 0;
    for (; time(nullptr) < end; n++) {
        const uint32_t what = rnd(100);
        app.touched();
        if (what < 45) { // a tap, a hold or a drag
            mkAt.x = (int)rnd(WD), mkAt.y = (int)rnd(HT);
            mkDown = true;
            pump(rnd(8) ? 40 : 700);
            if (!rnd(4))
                for (int i = 0; i < 4; i++) {
                    mkAt.y = LV_CLAMP(0, mkAt.y + (int)rnd(81) - 40, HT - 1);
                    mkAt.x = LV_CLAMP(0, mkAt.x + (int)rnd(41) - 20, WD - 1);
                    pump(20);
                }
            mkDown = false;
            pump(40);
        } else if (what < 75)
            app.key(rnd(5) ? keys[rnd(sizeof(keys) / sizeof(keys[0]))] : rnd(2) ? hx::K_GOTO + rnd(6) : 32 + rnd(95));
        else if (what < 85) {
            hx::Packet k;
            k.type = (hx::PktType)rnd(8), k.direct = rnd(2), k.pathLen = (uint8_t)rnd(6), k.rssi = -60 - (int)rnd(70), k.snr4 = (int)rnd(80) - 40, k.time = NOW, k.len = 60;
            for (int h = 0; h < k.pathLen; h++)
                k.path[h] = (uint8_t)rnd(256);
            strncpy(k.from, rnd(2) ? "Auburn W6EK" : "Nobody", sizeof(k.from) - 1);
            app.onPacket(k);
        } else if (what < 92) {
            hx::Message mm;
            mm.conv.channel = (int)rnd(3);
            mm.time = NOW;
            strncpy(mm.from, "Trail Tracker", sizeof(mm.from) - 1);
            mm.text = rnd(2) ? "Radio check @[Me] https://example.com/a.jpg" : "\xF0\x9F\x98\x80 hi";
            app.onMessage(mm);
        } else if (what < 95) {
            if (HA::chq(app).on()) { // out through the question box, as a finger does
                HA::chqAsk(app, 4);
                pump(30);
                if (HA::chqAsking(app) && HA::chqAskKind(app) == 4)
                    HA::chqAnswer(app, true), leaves++;
            } else if (rnd(2) ? HA::chq(app).join("Ridge Team", code, err, sizeof(err)) : HA::chq(app).create("Ridge Team", err, sizeof(err)))
                joins++;
        } else if (what < 98) { // straight to a page blind taps seldom find, or an answer from a repeater (its bytes are anyone's)
            hx::Contact ct;
            if (gFake->contactCount())
                gFake->contactAt(rnd((uint32_t)gFake->contactCount()), ct);
            uint8_t lpp[64];
            for (auto &b : lpp)
                b = (uint8_t)rnd(256);
            switch (rnd(9)) {
            case 0: HA::chqOpen(app); break;
            case 1: HA::reach(app); break;
            case 2: HA::remote(app, ct.key); break;
            case 3: HA::node(app, ct.key); break;
            case 4: HA::more(app, (int)rnd(6)); break;
            case 5: HA::stat(app, (int)rnd(4)); break;
            case 6: app.onRemoteLogin(ct.key, rnd(4) != 0, (uint8_t)rnd(4)); break;
            case 7: app.onRemoteTelemetry(ct.key, lpp, (int)rnd(sizeof(lpp) + 1)); break;
            default: app.onRemoteReply(ct.key, rnd(2) ? "> 910.525,62.5,7,5" : "Unknown command"); break;
            }
        }
        else
            fakeMs += rnd(120000); // the screen locks, timers run out
        pump(20);
    }
    printf("monkey %lu: %lu steps, %lu teams joined, %lu left, no crash\n", (unsigned long)seed, n, joins, leaves);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        WD = atoi(argv[1]);
        HT = atoi(argv[2]);
    }
    if (argc > 3)
        outDir = argv[3];
    setenv("TZ", "PST8PDT", 1);
    fb = (uint16_t *)calloc(WD * HT, 2);
    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_display_t *d = lv_display_create(WD, HT);
    static uint16_t buf[480 * 40];
    lv_display_set_buffers(d, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush_cb);

    // the start-up screen: each picture, a step part-way, and how a stop looks
    {
        const char *board = WD > HT ? "LilyGO T-Deck Plus" : "Heltec V4 Expansion Kit";
        const int steps[3] = {0, 2, 5};
        for (int a = 0; a < 3; a++) {
            hx::bootShow(board, "Hoptics-MC v0.1.0-alpha", a);
            hx::bootStep(steps[a]);
            char nm[32];
            snprintf(nm, sizeof(nm), "00_boot_%d", a);
            shot(nm);
            lv_screen_load(lv_obj_create(nullptr));
            hx::bootDone();
        }
        hx::bootShow(board, "Hoptics-MC v0.1.0-alpha", 1);
        hx::bootStep(1);
        hx::bootError("The radio chip didn't start.", "Unplug the radio, wait 10 seconds and plug it back in.");
        shot("00_boot_error"); // App::begin() below replaces it
    }
    // the street map reads the made-up test tiles (make_test_tiles.py) as if they came over Wi-Fi
    hoptics::TileMap::hostSetup((std::string("build/tc_") + (WD > HT ? "land" : "port")).c_str(), "build/tiles");
    hoptics::TileMap::hostSetOnline(true);
    Fake model;
    gFake = &model;
    hx::App app(model);
    gApp = &app;
    app.begin();
    pump(100);
    shot("01_home");
    if (const char *seed = getenv("HX_MONKEY"))
        return monkey(app, (uint32_t)atoi(seed));

    // traffic
    struct P {
        hx::PktType t;
        bool direct;
        int hops;
        const char *from;
        int rssi, snr4, ago;
        bool mine;
    } ps[] = {{hx::PktType::Advert, false, 2, "Auburn W6EK", -101, -18, 600, false},
              {hx::PktType::GroupText, false, 1, "Trail Tracker", -96, 14, 300, false},
              {hx::PktType::Ack, true, 0, "", -88, 30, 250, false},
              {hx::PktType::Text, true, 1, "", 0, 0, 200, true},
              {hx::PktType::Path, true, 2, "", -109, -30, 150, false},
              {hx::PktType::Advert, false, 0, "Folsom Ridge Rptr", -79, 36, 40, false},
              {hx::PktType::GroupText, false, 3, "Dennis Mobile", -112, -44, 20, false},
              {hx::PktType::Req, true, 1, "", -94, 10, 8, false}};
    for (auto &p : ps) {
        hx::Packet k;
        k.type = p.t, k.direct = p.direct, k.pathLen = p.hops, k.rssi = p.rssi, k.snr4 = p.snr4, k.time = NOW - p.ago, k.mine = p.mine;
        strncpy(k.from, p.from, sizeof(k.from) - 1);
        for (int h = 0; h < p.hops; h++)
            k.path[h] = (uint8_t)(0x3a + h * 0x41);
        k.len = 60;
        app.onPacket(k);
    }
    // messages
    auto msg = [&](bool dm, int ch, const char *from, const char *text, int ago, int hops) {
        hx::Message mm;
        mm.conv.dm = dm;
        mm.conv.channel = ch;
        if (dm)
            memcpy(mm.conv.key, model.contacts[2].key, 6);
        strncpy(mm.from, from, sizeof(mm.from) - 1);
        mm.text = text;
        mm.time = NOW - ago;
        mm.pathLen = hops;
        app.onMessage(mm);
    };
    msg(false, 1, "Trail Tracker", "Heading up the Folsom trail, anyone on?", 1500, 2);
    msg(false, 1, "Dennis Mobile", "Copy, hearing you through Rocklin Hill", 1300, 3);
    msg(false, 0, "Auburn W6EK", "Net tonight at 8 on #smf", 4000, 2);
    msg(true, 0, "Hilltop Base", "Did the new repeater come up?", 200, 0);
    msg(false, 0, "José Müller", "Ça va? Zażółć gęślą jaźń, Ærø, Straße — 5 € „ok“", 150, 1);
    msg(false, 0, "Олена Київ", "Привіт! Як справи? Сәлем, Қазақстан", 120, 2);
    msg(false, 1, "Hilltop Base", (std::string("@[") + model.nodeName() + "] can you hear the ridge repeater?").c_str(), 940, 1); // a mention: amber edge
    msg(false, 1, "Relay Bot \xE2\x88\x86", "Path \xE2\x86\x92 3 hops \xE2\x86\x92 SNR \xE2\x89\x88 6 dB \xE2\x9C\x93 \xCE\xA9 \xC2\xB5W \xE2\x98\x85", 950, 1);
    msg(false, 1, "Trail Tracker", "Summit! \xF0\x9F\x8F\x94\xEF\xB8\x8F Signal is great up here \xF0\x9F\x93\xA1\xF0\x9F\x91\x8D\xF0\x9F\x98\x84 \xE2\x9D\xA4\xEF\xB8\x8F\xF0\x9F\x94\xA5", 900, 2);
    pump(4000); // let the message toast go
    app.selectTab(hx::App::T_HOME);
    pump(300);
    shot("01_home");
    if (fakeMs < 6000) // the radio's own sensors are first read 5 s after start
        pump(6000 - fakeMs);
    if (hx::HarnessAccess::chanTitle(app, 3) != "#test" || hx::HarnessAccess::chanTitle(app, 0) != "#Public") {
        fprintf(stderr, "FAIL: channel titles: '%s', '%s' (want #test, #Public)\n", hx::HarnessAccess::chanTitle(app, 3).c_str(),
                hx::HarnessAccess::chanTitle(app, 0).c_str());
        return 1;
    }
    if (hx::HarnessAccess::envCount(app) != 3 || lv_obj_has_flag(hx::HarnessAccess::envCard(app), LV_OBJ_FLAG_HIDDEN)) {
        fprintf(stderr, "FAIL: the sensor card didn't show the three readings\n");
        return 1;
    }
    { // the web page's Manage tab: every setting it lists is asked for, sent and answered
        const uint8_t *rk = nullptr;
        for (const auto &c : model.contacts)
            if (c.type == hx::NodeType::Repeater && !rk)
                rk = c.key;
        auto sent = [&](const char *cmd) { return app.webRemote(hx::App::WR_CMD, rk, cmd).find("\"ok\"") != std::string::npos; };
        auto has = [&](const std::string &t) {
            std::string o;
            app.webRemoteJson(o);
            return o.find(t) != std::string::npos;
        };
        int bad = rk ? 0 : 1, asked = 0;
        if (rk) {
            app.webRemote(hx::App::WR_LOGIN, rk, "password");
            pump(1000);
            std::string o;
            app.webRemoteJson(o);
            for (size_t at = o.find("\"sets\":["); (at = o.find("\"k\":\"", at)) != std::string::npos; asked++) {
                const std::string cmd = "get " + o.substr(at + 5, o.find('"', at + 5) - at - 5);
                at += 5;
                if (!sent(cmd.c_str())) {
                    fprintf(stderr, "FAIL: the web page couldn't send '%s'\n", cmd.c_str());
                    bad++;
                }
                pump(700);
                bad += has("\"busy\":true"); // answered by now
            }
            for (const char *c : {"ver", "clock sync", "discover.neighbors", "set name Folsom Ridge Rptr"}) {
                bad += !sent(c);
                pump(700);
            }
            bad += !sent(std::string(150, 'x').c_str()); // the longest it takes
            pump(700);
            bad += sent(std::string(151, 'x').c_str()) || sent("") || sent("get na\nme"); // and what it must refuse
            app.webRemote(hx::App::WR_CLOSE, rk, "");
        }
        if (bad || asked < 20) {
            fprintf(stderr, "FAIL: web page commands: %d bad, %d settings asked\n", bad, asked);
            return 1;
        }
    }
    lv_obj_scroll_to_view_recursive(hx::HarnessAccess::envCard(app), LV_ANIM_OFF);
    pump(100);
    shot("01c_home_sensors");
    { // the web page's data (checked by the run script)
        std::string js;
        app.webJson(js, 0, 0, 0, 0);
        if (FILE *f = fopen("shots/web.json", "w")) {
            fwrite(js.data(), 1, js.size(), f);
            fclose(f);
        }
        std::string again;
        app.webJson(again, model.contactsVersion(), 1u << 30, 1u << 30, 0); // the page already has everything
        if (FILE *f = fopen("shots/web_again.json", "w")) {
            fwrite(again.data(), 1, again.size(), f);
            fclose(f);
        }
    }
    app.selectTab(hx::App::T_LIVE);
    pump(300);
    shot("02_live");
    app.selectTab(hx::App::T_NODES);
    pump(300);
    shot("03_nodes");
    app.key(hx::K_DOWN);
    app.key(hx::K_DOWN);
    app.key(hx::K_DOWN);
    app.key(hx::K_DOWN);
    app.key(hx::K_DOWN);
    app.key(hx::K_DOWN);
    pump(100);
    shot("03b_nodes_keys");
    app.key(hx::K_ENTER);
    pump(300);
    shot("04_node_detail");
    app.key(hx::K_BACK);
    app.touched();
    app.selectTab(hx::App::T_CHATS);
    pump(300);
    shot("05_chats");
    app.key(hx::K_DOWN);
    app.key(hx::K_ENTER); // opens #smf
    pump(300);
    for (const char *c = "On my way"; *c; c++)
        app.key((uint8_t)*c);
    pump(200);
    shot("06_chat_typing");
    app.key(hx::K_ENTER);
    pump(200);
    app.onDelivered(100, true);
    pump(200);
    shot("06b_chat_sent");
    // the keys: Up from the empty message box steps onto the newest message, OK opens its menu, Back closes
    // just the menu
    app.key(hx::K_UP);
    pump(200);
    shot("06c_chat_pick_msg");
    app.key(hx::K_ENTER);
    pump(200);
    if (!hx::HarnessAccess::msgOpen(app)) {
        printf("FAIL OK on a message with the keys\n");
        return 1;
    }
    shot("06d_chat_msg_menu_keys");
    app.key(hx::K_BACK);
    pump(200);
    if (hx::HarnessAccess::msgOpen(app) || hx::HarnessAccess::tab(app) != hx::App::T_CHATS || !hx::HarnessAccess::chatIsOpen(app)) {
        printf("FAIL Back on the message menu must close only the menu\n");
        return 1;
    }
    app.key(hx::K_BACK);
    app.selectTab(hx::App::T_HOME);
    app.key('r'); // R: the conversation the last message came in on
    pump(300);
    shot("06f_chat_r_key");
    app.key(hx::K_BACK);
    app.selectTab(hx::App::T_MORE);
    pump(300);
    shot("07_settings");
    hx::HarnessAccess::more(app, hx::App::M_RADIO);
    pump(100);
    shot("07b_settings_radio");
    { // the site check: its button, then the answer (the demo radio sits near a cell site)
        lv_obj_send_event(hx::HarnessAccess::siteBtn(app), LV_EVENT_CLICKED, nullptr);
        pump(400);
        const char *t = lv_label_get_text(hx::HarnessAccess::siteOut(app));
        if (!strstr(t, "cavity")) {
            printf("FAIL site check said: %s\n", t);
            return 1;
        }
        lv_obj_scroll_to_view_recursive(hx::HarnessAccess::siteOut(app), LV_ANIM_OFF);
        pump(200);
        shot("07i_site_check");
        lv_obj_scroll_to_view_recursive(lv_obj_get_child(lv_obj_get_parent(hx::HarnessAccess::siteOut(app)), 0), LV_ANIM_OFF);
        pump(200);
        shot("07j_site_check_top"); // the card's title (marked experimental) and the verdict
        std::string js; // the web page's copy (checked by the run script, and the page's demo)
        app.webSite(js);
        if (FILE *f = fopen("shots/site.json", "w")) {
            fwrite(js.data(), 1, js.size(), f);
            fclose(f);
        }
        const std::string again = app.webSiteRun(); // straight away: refused, with the seconds to wait
        if (again.find("\"wait\"") == std::string::npos) {
            printf("FAIL site check ran again at once: %s\n", again.c_str());
            return 1;
        }
    }
    // keys: Back returns to the six categories, with the cursor on the one just left
    app.key(hx::K_BACK);
    pump(100);
    if (hx::HarnessAccess::tab(app) != hx::App::T_MORE || hx::HarnessAccess::sec(app) != -1) {
        printf("FAIL Back from a settings page\n");
        return 1;
    }
    // the Sound quick switch: off, then back to the tone it had
    {
        const int before = model.uiPref("snd", 1);
        lv_obj_send_event(hx::HarnessAccess::quick(app, 3), LV_EVENT_CLICKED, nullptr);
        const int off = model.uiPref("snd", 1);
        lv_obj_send_event(hx::HarnessAccess::quick(app, 3), LV_EVENT_CLICKED, nullptr);
        printf("sound quick switch %d -> %d -> %d\n", before, off, model.uiPref("snd", 1));
        if (before < 1 || off != 0 || model.uiPref("snd", 1) != before) {
            printf("FAIL sound quick switch\n");
            return 1;
        }
    }
    pump(4500); // the toasts go
    for (int s = 1; s < hx::App::M_COUNT; s++) {
        hx::HarnessAccess::more(app, s);
        pump(100);
        char nm[32];
        snprintf(nm, sizeof(nm), "07s%d_settings_page", s);
        shot(nm);
    }
    hx::HarnessAccess::more(app, hx::App::M_SCREEN);
    pump(100);
    lv_obj_scroll_to_view_recursive(hx::HarnessAccess::volume(app), LV_ANIM_OFF);
    pump(200);
    shot("07e_settings_sound");
    {
        lv_obj_t *more = lv_obj_get_child(lv_obj_get_child(lv_screen_active(), 2), hx::App::T_MORE);
        hx::HarnessAccess::more(app, hx::App::M_RADIO);
        lv_obj_scroll_to_view_recursive(hx::HarnessAccess::cust(app, 0), LV_ANIM_OFF);
        (void)more;
        pump(100);
        shot("07c_settings_custom");
        // custom entry: type a frequency, pick BW 125 / SF9 / CR6, apply, and check the model got it
        lv_textarea_set_text(hx::HarnessAccess::cust(app, 0), "906.875");
        lv_dropdown_set_selected(hx::HarnessAccess::cust(app, 1), 7);
        lv_dropdown_set_selected(hx::HarnessAccess::cust(app, 2), 4);
        lv_dropdown_set_selected(hx::HarnessAccess::cust(app, 3), 1);
        hx::HarnessAccess::apply(app);
        pump(100);
        hx::Radio r = model.radio();
        printf("custom apply -> %.3f MHz BW %.1f SF%u CR%u\n", r.freq, r.bw, r.sf, r.cr);
        if (fabsf(r.freq - 906.875f) > 0.001f || r.bw != 125.0f || r.sf != 9 || r.cr != 6) {
            printf("FAIL custom radio apply\n");
            return 1;
        }
        // Left/Right step on the frequency box
        lv_group_focus_obj(hx::HarnessAccess::cust(app, 0));
        app.key(hx::K_RIGHT);
        app.key(hx::K_RIGHT);
        printf("stepped -> %s\n", lv_textarea_get_text(hx::HarnessAccess::cust(app, 0)));
        shot("07d_settings_custom_applied");
        // back to the US preset via the dropdown list
        lv_dropdown_set_selected(hx::HarnessAccess::preset(app), 0);
        lv_obj_send_event(hx::HarnessAccess::preset(app), LV_EVENT_VALUE_CHANGED, nullptr);
        pump(100);
        if (!hx::HarnessAccess::asking(app) || model.radio().freq != 906.875f) {
            printf("FAIL a preset must ask before it changes the radio\n");
            return 1;
        }
        shot("07f_settings_ask_radio");
        hx::HarnessAccess::askApply(app);
        pump(100);
        r = model.radio();
        printf("preset 0 -> %.3f MHz BW %.1f SF%u CR%u\n", r.freq, r.bw, r.sf, r.cr);
        if (fabsf(r.freq - 910.525f) > 0.001f || r.sf != 7) {
            printf("FAIL preset apply\n");
            return 1;
        }
        // Cancel leaves the radio alone
        lv_dropdown_set_selected(hx::HarnessAccess::preset(app), 6);
        lv_obj_send_event(hx::HarnessAccess::preset(app), LV_EVENT_VALUE_CHANGED, nullptr);
        app.key(hx::K_BACK);
        pump(100);
        if (hx::HarnessAccess::asking(app) || fabsf(model.radio().freq - 910.525f) > 0.001f ||
            lv_dropdown_get_selected(hx::HarnessAccess::preset(app)) != 0) {
            printf("FAIL Cancel on the radio question\n");
            return 1;
        }
    }
    // a firmware update from the web page asks on the screen: Install and Back answer it, a timeout only closes it
    {
        app.askUpdate(1536);
        pump(100);
        if (!hx::HarnessAccess::asking(app)) {
            printf("FAIL the update question must show\n");
            return 1;
        }
        shot("07g_ask_update");
        hx::HarnessAccess::askApply(app);
        pump(100);
        if (hx::HarnessAccess::asking(app) || model.updateAns != 1) {
            printf("FAIL Install on the update question\n");
            return 1;
        }
        app.askUpdate(1536);
        pump(100);
        app.key(hx::K_BACK);
        pump(100);
        if (hx::HarnessAccess::asking(app) || model.updateAns != 0) {
            printf("FAIL Back on the update question\n");
            return 1;
        }
        model.updateAns = -1;
        app.askUpdate(1536);
        pump(100);
        app.askUpdateGone();
        pump(100);
        if (hx::HarnessAccess::asking(app) || model.updateAns != -1) {
            printf("FAIL the update question going unanswered\n");
            return 1;
        }
        // the radio question afterwards is the radio question again
        hx::HarnessAccess::more(app, hx::App::M_RADIO);
        lv_dropdown_set_selected(hx::HarnessAccess::preset(app), 6);
        lv_obj_send_event(hx::HarnessAccess::preset(app), LV_EVENT_VALUE_CHANGED, nullptr);
        pump(100);
        shot("07h_settings_ask_radio_again");
        app.key(hx::K_BACK);
        pump(4500); // the toasts go
        printf("update question: install, back and no answer all right\n");
    }
    // every text size draws the symbols people put in mesh messages (a bot's arrows, a "∆" in a name, Greek, check
    // marks) from a real glyph, not LVGL's empty box: through the emoji fonts and the plain text fonts alike
    {
        LV_FONT_DECLARE(hx_emoji_12)
        LV_FONT_DECLARE(hx_emoji_14)
        LV_FONT_DECLARE(hx_emoji_16)
        LV_FONT_DECLARE(hx_text_10)
        LV_FONT_DECLARE(hx_text_20)
        LV_FONT_DECLARE(hx_text_28)
        const lv_font_t *all[] = {&hx_text_10, &hx_emoji_12, &hx_emoji_14, &hx_emoji_16, &hx_text_20, &hx_text_28};
        const uint32_t common[] = {0x2192, 0x2190, 0x2206, 0x03A9, 0x03BC, 0x2248, 0x2264, 0x2713, 0x2605, 'A', 0x00E9, 0x2019};
        const uint32_t chat[] = {0x221E, 0x2500, 0x25B2, 0x2122, 0x2794, 0x00B2, 0x2082};
        for (const lv_font_t *f : all)
            for (uint32_t cp : common) {
                lv_font_glyph_dsc_t g;
                if (!lv_font_get_glyph_dsc(f, &g, cp, 0)) {
                    printf("FAIL no glyph for U+%04X at %d px\n", (unsigned)cp, (int)lv_font_get_line_height(f));
                    return 1;
                }
            }
        for (const lv_font_t *f : {&hx_emoji_12, &hx_emoji_14, &hx_emoji_16})
            for (uint32_t cp : chat) {
                lv_font_glyph_dsc_t g;
                if (!lv_font_get_glyph_dsc(f, &g, cp, 0)) {
                    printf("FAIL no glyph for U+%04X in the chat fonts\n", (unsigned)cp);
                    return 1;
                }
            }
        printf("symbols: arrows, Greek, maths and marks have glyphs at every size\n");
    }
    // emoji in a channel chat
    hx::HarnessAccess::channel(app, 1);
    pump(300);
    shot("20_chat_emoji");
    // hold a message: its details and actions. A tap doesn't open it; OK on it with the keys does.
    {
        using HA = hx::HarnessAccess;
        lv_obj_t *b = HA::bubble(app, false);
        if (!b) {
            printf("FAIL no received message to hold\n");
            return 1;
        }
        lv_obj_send_event(b, LV_EVENT_CLICKED, nullptr); // (a touch's CLICKED alone, as after a hold: not again)
        if (HA::msgOpen(app)) {
            printf("FAIL a plain CLICKED opened the message menu\n");
            return 1;
        }
        lv_obj_send_event(b, LV_EVENT_SHORT_CLICKED, nullptr); // a tap
        pump(100);
        if (!HA::msgOpen(app)) {
            printf("FAIL a tap on a message\n");
            return 1;
        }
        HA::msgAction(app, 5); // Close
        lv_obj_send_event(b, LV_EVENT_LONG_PRESSED, nullptr);
        pump(100);
        if (!HA::msgOpen(app)) {
            printf("FAIL holding a message\n");
            return 1;
        }
        shot("20b_message_menu");
        HA::msgAction(app, 0); // Reply on the channel
        pump(100);
        printf("reply puts: [%s]\n", HA::input(app).c_str());
        if (HA::msgOpen(app) || HA::input(app).rfind("@[", 0) != 0) {
            printf("FAIL reply on the channel\n");
            return 1;
        }
        if (HT > WD) {
            app.key(hx::K_BACK); // the keyboard the reply opened
            pump(100);
        }
        HA::clearInput(app);
        // one of mine, opened with the OK key: Send again, then Delete
        HA::sendText(app, "Testing the message menu");
        pump(100);
        const size_t n = HA::lines(app);
        HA::keyOk(app, HA::bubble(app, true));
        pump(100);
        if (!HA::msgOpen(app)) {
            printf("FAIL OK on my message\n");
            return 1;
        }
        shot("20c_message_menu_mine");
        HA::msgAction(app, 3); // Send again
        pump(100);
        if (HA::lines(app) != n + 1) {
            printf("FAIL send again\n");
            return 1;
        }
        HA::keyOk(app, HA::bubble(app, true));
        HA::msgAction(app, 4); // Delete
        pump(100);
        if (HA::lines(app) != n || HA::msgOpen(app)) {
            printf("FAIL delete\n");
            return 1;
        }
        pump(4500); // the toasts go
    }
    if (HT > WD) {
        hx::HarnessAccess::tapChatInput(app);
        pump(100);
        shot("23_keyboard_chat");
        app.key(hx::K_BACK); // closes the keyboard first
        pump(100);
    }
    app.key(hx::K_BACK);
    pump(100);
    // my position chosen by hand: typed (and typed wrong), on the map with the keys, cancelled, refused by the radio
    {
        using HA = hx::HarnessAccess;
#define PIN(c) do { if (!(c)) { printf("FAIL position: %s (toast: %s)\n", #c, HA::toastText(app).c_str()); return 1; } } while (0)
        HA::openLocation(app);
        PIN(HA::pinSays(app).find("from the GPS") != std::string::npos);
        for (const char *bad : {"", "38.5", "91, 10", "10, 181", "0, 0", "38.5, -121.4, 7", "--1, 2", "1..2, 3", ",", "-"})
            HA::pinType(app, bad);
        PIN(!model.pinOn);
        HA::pinType(app, "38.58160, -121.49440");
        PIN(model.pinOn && model.pinLa == 38581600 && model.pinLo == -121494400);
        HA::pinType(app, "-33.5 151.25"); // a space will do
        PIN(model.pinLa == -33500000 && model.pinLo == 151250000);
        HA::pinType(app, "38.58160, -121.49440");
        PIN(HA::pinSays(app).find("you chose\n38.58160") != std::string::npos);
        pump(4500);
        HA::openLocation(app);
        shot("20i1_position_top");
        HA::pinShow(app);
        shot("20i_position");
        HA::pinOnMap(app);
        PIN(HA::picking(app) && HA::tab(app) == hx::App::T_MAP);
        app.key('c'), app.key('f'); // right and up
        pump(200);
        shot("20j_position_map");
        model.pinFail = true;
        app.key(hx::K_ENTER);
        PIN(HA::picking(app) && model.pinLo == -121494400); // refused: still choosing
        model.pinFail = false;
        app.key(hx::K_ENTER);
        PIN(!HA::picking(app) && model.pinLo > -121494400 && model.pinLa > 38581600 && model.pinLo < -121000000 && model.pinLa < 39000000);
        const int32_t la = model.pinLa;
        HA::pinOnMap(app);
        app.key('f');
        app.key(hx::K_BACK); // cancelled: as it was, and back where it came from
        PIN(!HA::picking(app) && model.pinLa == la && HA::tab(app) == hx::App::T_MORE);
        HA::pinOnMap(app);
        app.selectTab(hx::App::T_HOME); // left half way
        PIN(!HA::picking(app) && model.pinLa == la);
        // answered from the phone app: that chat's badge goes, no other's
        hx::Message rm;
        snprintf(rm.from, sizeof(rm.from), "Someone");
        rm.text = "hello";
        rm.conv.channel = 0, app.onMessage(rm);
        rm.conv.channel = 1, app.onMessage(rm);
        hx::ConvKey rk;
        rk.channel = 1;
        app.onAnsweredElsewhere(rk);
        PIN(HA::unreadOf(app, 1) == 0 && HA::unreadOf(app, 0) > 0);
        pump(4500);
#undef PIN
    }
    // direct chats: a new one starts from Nodes showing people; deleting takes two presses on the same one
    {
        using HA = hx::HarnessAccess;
#define DMC(c) do { if (!(c)) { printf("FAIL direct chats: %s (toast: %s)\n", #c, HA::toastText(app).c_str()); return 1; } } while (0)
        auto press = [&](const char *t) {
            lv_obj_t *b = HA::chatRow(app, t);
            if (b)
                lv_obj_send_event(b, LV_EVENT_CLICKED, nullptr);
            HA::refreshChats(app); // the next tick
            return b != nullptr;
        };
        const size_t had = HA::dmCount(app);
        uint8_t ka[6] = {0xD1, 1, 2, 3, 4, 5}, kb[6] = {0xD2, 1, 2, 3, 4, 5};
        auto from = [&](const uint8_t *key, const char *text) {
            hx::Message dm;
            dm.conv.dm = true;
            memcpy(dm.conv.key, key, 6);
            snprintf(dm.from, sizeof(dm.from), "Tester");
            dm.text = text;
            app.onMessage(dm);
        };
        app.selectTab(hx::App::T_CHATS);
        from(ka, "first"), from(kb, "second");
        HA::refreshChats(app);
        DMC(HA::dmCount(app) == had + 2);
        DMC(press("Delete direct chats"));
        DMC(HA::chatRow(app, "Delete d10102") && !HA::chatRow(app, "New direct chat"));
        DMC(press("Delete d10102") && HA::dmCount(app) == had + 2); // asked first
        shot("20f_chat_delete");
        DMC(press("Delete d20102") && HA::dmCount(app) == had + 2 && HA::chatRow(app, "Delete d10102")); // another one: asked again
        from(ka, "a message moves it to the top"); // the one being asked about stays the one that goes
        HA::refreshChats(app);
        DMC(press("Press again to delete") && HA::dmCount(app) == had + 1 && HA::hasDm(app, ka) && !HA::hasDm(app, kb));
        app.key(hx::K_BACK); // Back leaves the deleting, not the page
        HA::refreshChats(app);
        DMC(HA::tab(app) == hx::App::T_CHATS && HA::chatRow(app, "New direct chat"));
        DMC(press("Delete direct chats") && press("Delete d10102"));
        app.selectTab(hx::App::T_HOME); // left half way: nothing is deleted, and it isn't still asking
        app.selectTab(hx::App::T_CHATS);
        HA::refreshChats(app);
        DMC(HA::hasDm(app, ka) && HA::chatRow(app, "New direct chat"));
        DMC(press("Delete direct chats") && press("Delete d10102") && press("Press again to delete") && !HA::hasDm(app, ka));
        from(ka, "back again"); // a new message opens it again, with only that line
        DMC(HA::hasDm(app, ka));
        DMC(press("Delete direct chats") || press("Done"));
        while (HA::dmCount(app) > 0 && press("Delete ")) // down to the last: the page is the usual one again
            press("Press again to delete");
        DMC(HA::dmCount(app) == 0 && HA::chatRow(app, "New direct chat") && !HA::chatRow(app, "Delete direct chats"));
        DMC(press("New direct chat") && HA::tab(app) == hx::App::T_NODES && HA::nodeFilter(app) == 1);
        pump(300);
        shot("20g_new_direct");
        app.selectTab(hx::App::T_CHATS);
        HA::refreshChats(app);
        shot("20h_chats_buttons");
#undef DMC
    }
    // channels: from Chats to the card, join, wrong names and keys, leave (pressed twice), and no old lines in a reused slot
    {
        using HA = hx::HarnessAccess;
#define CHAN(c) do { if (!(c)) { printf("FAIL channels: %s (toast: %s)\n", #c, HA::toastText(app).c_str()); return 1; } } while (0)
        app.selectTab(hx::App::T_CHATS);
        // a message arriving builds the list again: the keys stay on the row they were on
        for (int at : {1, -1}) {
            HA::focusChat(app, at);
            hx::Message nm;
            nm.conv.channel = 0;
            snprintf(nm.from, sizeof(nm.from), "Someone");
            nm.text = "keep the row";
            app.onMessage(nm);
            HA::refreshChats(app);
            CHAN(HA::chatFocused(app, at));
        }
        lv_obj_send_event(HA::chatsLast(app), LV_EVENT_CLICKED, nullptr);
        pump(4500);
        CHAN(HA::tab(app) == hx::App::T_MORE && HA::sec(app) == hx::App::M_MESSAGES);
        shot("20d_channels");
        const size_t n = model.channels.size();
        CHAN(!HA::chanKeyShown(app)); // the key's field only when asked for
        HA::chanKeyPress(app);
        CHAN(HA::chanKeyShown(app));
        shot("20d2_channel_key");
        HA::chanKeyPress(app);
        CHAN(!HA::chanKeyShown(app));
        HA::chanJoin(app, "", "");
        HA::chanJoin(app, "Bad Name", "");
        HA::chanJoin(app, "camp", "12ab"); // a key cut short
        CHAN(model.channels.size() == n);
        HA::chanJoin(app, "campsite", "");
        CHAN(model.channels.size() == n + 1 && HA::chanRow(app, "Leave #campsite"));
        const uint8_t slot = model.channels.back().index;
        hx::Message mm;
        mm.conv.channel = slot;
        snprintf(mm.from, sizeof(mm.from), "Someone");
        mm.text = "for the old channel";
        app.onMessage(mm);
        CHAN(HA::convLines(app, slot) == 1);
        CHAN(!lv_obj_has_flag(HA::chanRow(app, "Public"), LV_OBJ_FLAG_CLICKABLE)); // Public stays
        lv_obj_send_event(HA::chanRow(app, "Leave #campsite"), LV_EVENT_CLICKED, nullptr);
        CHAN(model.channels.size() == n + 1 && HA::chanRow(app, "Press again to leave")); // asked first
        HA::chanShow(app);
        pump(4500);
        shot("20e_channel_leave");
        lv_obj_send_event(HA::chanRow(app, "Press again to leave"), LV_EVENT_CLICKED, nullptr);
        CHAN(model.channels.size() == n && !HA::chanRow(app, "campsite") && HA::convLines(app, slot) == 0);
        app.onMessage(mm); // a late one for the empty slot
        HA::chanJoin(app, "camp", "00112233445566778899AABBccddeeff");
        CHAN(model.channels.size() == n + 1 && model.channels.back().index == slot && HA::convLines(app, slot) == 0);
        CHAN(!HA::chanKeyShown(app) && HA::chanKeyField(app).empty() && model.teamKey[10] == 0xAA && model.teamKey[15] == 0xFF);
        lv_obj_send_event(HA::chanRow(app, "Leave #camp"), LV_EVENT_CLICKED, nullptr);
        lv_obj_send_event(HA::chanRow(app, "Press again to leave"), LV_EVENT_CLICKED, nullptr);
        CHAN(model.channels.size() == n);
        pump(4500);
#undef CHAN
    }
    // managing a repeater: its node page, Manage, log in, then each page
    {
        using HA = hx::HarnessAccess;
        app.selectTab(hx::App::T_NODES);
        pump(4000); // the last toast goes
        HA::node(app, model.contacts[0].key);
        pump(200);
        shot("21_node_repeater");
        HA::remote(app, model.contacts[0].key);
        pump(200);
        for (const char *c = "hunter2"; *c; c++)
            app.key((uint32_t)*c);
        pump(100);
        shot("21a_manage_login");
        if (HT > WD) { // no keyboard on the Heltec kits: tap the field, the on-screen one comes up
            HA::tapRemoteField(app);
            pump(100);
            shot("23b_keyboard_password");
        }
        app.key(hx::K_ENTER);
        pump(300);
        shot("21b_manage_logging_in");
        pump(1600);
        shot("21c_manage_status");
        {   // the d-pad on Manage > Status moves the selection on each press (it used to scroll the whole page first)
            lv_obj_t *start = HA::focusedObj(app);
            int moved = 0;
            for (int i = 0; i < 12 && moved < 3; i++) { // (a card taller than the screen is read a part at a time on the way)
                lv_obj_t *was = HA::focusedObj(app);
                app.key(hx::K_DOWN);
                pump(120);
                if (HA::focusedObj(app) != was)
                    moved++;
            }
            if (moved < 3 || HA::focusedObj(app) == start) { printf("manage: Down didn't move through the buttons (%d of 12)\n", moved); return 1; }
            for (int i = 0; i < 6; i++)
                app.key(hx::K_UP);
            pump(120);
        }
        HA::remoteAsk(app, 4); // telemetry
        pump(1200);
        HA::remoteScroll(app, 170);
        pump(50);
        shot("21d_manage_status_more");
        HA::remoteScroll(app, 400);
        pump(50);
        shot("21e_manage_actions");
        HA::remotePage(app, 1);
        pump(1200);
        shot("21f_manage_heard");
        HA::remotePage(app, 2);
        pump(16000); // 21 settings, one at a time
        shot("21g_manage_settings");
        for (int i = 1; i < 12; i++) {
            HA::remoteScroll(app, 160);
            pump(50);
            char nm[40];
            snprintf(nm, sizeof(nm), "21h_manage_settings_%02d", i);
            shot(nm);
        }
        HA::remoteAsk(app, 5); // access list
        pump(1200);
        HA::remoteScroll(app, 2000);
        pump(50);
        shot("21i_manage_access");
        HA::remotePage(app, 3);
        pump(200);
        for (const char *c = "ver"; *c; c++)
            app.key((uint32_t)*c);
        app.key(hx::K_ENTER);
        pump(800);
        for (const char *c = "clock"; *c; c++)
            app.key((uint32_t)*c);
        app.key(hx::K_ENTER);
        pump(800);
        for (const char *c = "get flood.max"; *c; c++)
            app.key((uint32_t)*c);
        pump(100);
        shot("21j_manage_console");
        app.key(hx::K_BACK);
        pump(100);
        app.key(hx::K_BACK);
        pump(100);
        app.touched();
    }
    // the fuller settings page, top to bottom
    app.selectTab(hx::App::T_MORE);
    pump(300);
    {
        lv_obj_t *more = lv_obj_get_child(lv_obj_get_child(lv_screen_active(), 2), hx::App::T_MORE);
        for (int s = 0; s < hx::App::M_COUNT; s++) {
            hx::HarnessAccess::more(app, s);
            lv_obj_update_layout(more);
            int32_t total = lv_obj_get_scroll_bottom(more) + lv_obj_get_height(more);
            printf("settings page %d height %d\n", s, (int)total);
            for (int i = 0; i < 12; i++) {
                lv_obj_scroll_to_y(more, i * (lv_obj_get_height(more) - 20), LV_ANIM_OFF);
                pump(50);
                char nm[32];
                snprintf(nm, sizeof(nm), "19_settings_%d_%02d", s, i);
                shot(nm);
                if (lv_obj_get_scroll_bottom(more) <= 0)
                    break;
            }
        }
        hx::HarnessAccess::more(app, -1);
    }
    // stat details from the Home tiles, and the keys' cursor on the menu rail
    app.touched();
    app.selectTab(hx::App::T_HOME);
    hx::HarnessAccess::history(app);
    pump(4500); // let the settings toast go
    static const char *sn[5] = {"11_stat_heard", "12_stat_repeaters", "13_stat_packets", "14_stat_noise", "15_stat_radio"};
    for (int i = 0; i < 5; i++) {
        hx::HarnessAccess::stat(app, i);
        pump(300);
        shot(sn[i]);
        app.key(hx::K_BACK);
        pump(100);
    }
    app.key(hx::K_DOWN);
    app.key(hx::K_DOWN);
    pump(100);
    shot("16_home_tile_focus");
    app.key(hx::K_ENTER);
    pump(300);
    shot("16b_tile_opened_by_keys");
    app.key(hx::K_BACK);
    // the d-pad goes where it points: across the tiles, down, back
    app.key(hx::K_DOWN); // from the top card onto the first tile
    pump(100);
    shot("16c_dpad_start");
    app.key(hx::K_RIGHT);
    pump(100);
    shot("16d_dpad_right");
    app.key(hx::K_DOWN);
    pump(100);
    shot("16e_dpad_down");
    app.key(hx::K_LEFT);
    pump(100);
    shot("16f_dpad_left");
    app.key(hx::K_UP);
    app.key(hx::K_UP);
    pump(100);
    shot("16g_dpad_up_up");
    app.key(hx::K_LEFT); // nothing to the left of the top card: onto the menu
    pump(100);
    shot("17_rail_focus");
    app.key(hx::K_DOWN);
    app.key(hx::K_DOWN);
    pump(300);
    shot("17b_rail_moved");
    app.key(hx::K_RIGHT);
    pump(300);
    shot("17c_rail_entered");
    app.touched();

    // the map: packets flying in along their real routes (2-byte path hashes, as SMF runs)
    auto contactKey = [&](const char *name) -> const uint8_t * {
        for (auto &c : model.contacts)
            if (!strcmp(c.name, name))
                return c.key;
        return nullptr;
    };
    auto fly = [&](hx::PktType t, const char *from, std::vector<const char *> hops, int rssi, int snr4) {
        hx::Packet k;
        k.type = t, k.hashSize = 2, k.pathLen = (uint8_t)hops.size(), k.rssi = rssi, k.snr4 = snr4, k.time = NOW, k.len = 80;
        for (size_t i = 0; i < hops.size(); i++)
            memcpy(k.path + i * 2, contactKey(hops[i]), 2);
        if (const uint8_t *fk = contactKey(from)) {
            k.hasFromKey = true;
            memcpy(k.fromKey, fk, 6);
        }
        strncpy(k.from, from, sizeof(k.from) - 1);
        app.onPacket(k);
    };
    app.selectTab(hx::App::T_MAP);
    pump(300);
    for (int i = 0; i < 400 && !hoptics::TileMap::get().idle(); i++)
        pump(10); // the tiles for this view
    pump(50);
    shot("18_map");
    { // More > Location > Distance rings: off takes them away, on brings them back (the map's own pulse moves a little)
        using HA = hx::HarnessAccess;
        const int z0 = HA::mapZ(app);
        const double x0 = HA::mapX(app), y0 = HA::mapY(app);
        HA::mapFit(app); // around this radio, where the rings are
        auto view = [&](int on) {
            model.setUiPref("maprings", on);
            lv_obj_invalidate(lv_screen_active()); // as opening the map does: it is asked for while it is drawn
            pump(50);
            for (int i = 0; i < 400 && (i < 20 || !hoptics::TileMap::get().idle() || hoptics::TileMap::get().status().pending); i++) {
                pump(10);
                std::this_thread::sleep_for(std::chrono::milliseconds(5)); // the tiles load in real time
            }
            shot(on ? "18_map" : "18_map_no_rings");
            return std::vector<uint16_t>(fb, fb + WD * HT);
        };
        auto differ = [](const std::vector<uint16_t> &a, const std::vector<uint16_t> &b) {
            int n = 0;
            for (size_t i = 0; i < a.size(); i++)
                n += a[i] != b[i];
            return n;
        };
        auto topo = [&](int kind) {
            model.setUiPref("maptopo", kind);
            auto p = view(1);
            shot(kind ? "18_map_topo" : "18_map");
            return p;
        };
        auto setKept = [](int set) { // tiles kept in a set of their own: topo ones are 32 zooms up
            struct stat st;
            return stat((std::string("build/tc_") + (WD > HT ? "land" : "port") + "/hmap/" + std::to_string(set)).c_str(), &st) == 0;
        };
        const auto on = view(1), off = view(0), again = view(1);
        const int gone = differ(on, off), back = differ(on, again);
        printf("distance rings: %d pixels change when off, %d once back on\n", gone, back);
        if (gone < 500 || back > gone / 2) {
            printf("FAIL distance rings: the switch didn't change the map, or didn't bring it back\n");
            return 1;
        }
        // More > Location > Map type: Topo shows its own tiles and keeps them apart, and Street comes back as it was
        auto &tm = hoptics::TileMap::get();
        const int z = hx::HarnessAccess::mapZ(app);
        const bool early = setKept(z + 32); // nothing may be asked of the topo server before it is picked
        const auto t1 = topo(1);
        const hoptics::MapStatus ts = tm.status();
        const bool kept = setKept(z + 32) && setKept(z);
        const auto street = topo(0);
        const uint32_t d0 = tm.decodes();
        hoptics::TileMap::hostSetOnline(false); // saved and decoded already: no Wi-Fi needed
        const auto t2 = topo(1);
        const uint32_t again2 = tm.decodes() - d0;
        hoptics::TileMap::hostSetOnline(true);
        topo(0);
        printf("topo map: %u of %u tiles, %d pixels from the street map, %u decodes the second time\n", (unsigned)ts.shown, (unsigned)ts.need,
               differ(street, t1), (unsigned)again2);
        if (early || !kept || ts.shown != ts.need || ts.need == 0 || differ(street, t1) < WD * HT / 4 || differ(street, on) > 500 ||
            differ(t1, t2) > 500 || again2) {
            printf("FAIL topo map: early %d kept %d street back %d again %d\n", early, kept, differ(street, on), differ(t1, t2));
            return 1;
        }
        HA::mapView(app, z0, x0, y0);
        pump(50);
    }
    for (int r = 0; r < 6; r++) { // some history, so the links show
        fly(hx::PktType::Advert, "Auburn W6EK", {"Rocklin Hill", "Citrus Ridge Rptr"}, -104, -12);
        fly(hx::PktType::GroupText, "Trail Tracker", {"Folsom Ridge Rptr"}, -92, 22);
        pump(1600);
    }
    pump(3000);
    fly(hx::PktType::Advert, "Auburn W6EK", {"Rocklin Hill", "Citrus Ridge Rptr"}, -104, -12);
    fly(hx::PktType::GroupText, "Trail Tracker", {"Folsom Ridge Rptr"}, -92, 22);
    pump(450);
    shot("18b_map_flight");
    pump(560);
    shot("18c_map_landing");
    { // F X Z C (the Zero's arrow legends) move the map without fn: up, down, left, right, and it stays on the world
        using HA = hx::HarnessAccess;
#define PAN(c) do { if (!(c)) { printf("FAIL map pan: %s\n", #c); return 1; } } while (0)
        const double x = HA::mapX(app), y = HA::mapY(app);
        app.key('f');
        PAN(HA::mapY(app) < y && HA::mapX(app) == x);
        app.key('x');
        PAN(HA::mapY(app) == y);
        app.key('z');
        PAN(HA::mapX(app) < x && HA::mapY(app) == y);
        app.key('C'); // caps lock on
        PAN(HA::mapX(app) == x && HA::tab(app) == hx::App::T_MAP);
        for (int i = 0; i < 3; i++)
            app.key('c');
        pump(200);
        for (int i = 0; i < 400 && !hoptics::TileMap::get().idle(); i++)
            pump(10);
        pump(50);
        shot("18f_map_panned");
        for (int i = 0; i < 3; i++)
            app.key('z');
        PAN(fabs(HA::mapX(app) - x) < 1e-6);
        const double world = 256.0 * (1u << HA::mapZ(app));
        for (int i = 0; i < 200000 && HA::mapX(app) > 0; i++)
            app.key('z');
        PAN(HA::mapX(app) == 0); // the edge of the world
        for (int i = 0; i < 200000 && HA::mapY(app) < world; i++)
            app.key('x');
        PAN(HA::mapY(app) == world);
        HA::mapTo(app, x, y);
        app.selectTab(hx::App::T_HOME); // only on the map
        app.key('f');
        PAN(HA::mapY(app) == y);
        app.selectTab(hx::App::T_MAP);
#undef PAN
    }
    // the arrows move freely on the map too: the zoom buttons are reached like any control, OK presses one
    app.key(hx::K_DOWN); // the first key only shows where the focus is: the + button
    app.key(hx::K_ENTER);
    pump(100);
    shot("18d_map_zoomed_in");
    app.key(hx::K_DOWN); // onto -
    app.key(hx::K_ENTER);
    app.key(hx::K_ENTER);
    pump(100);
    shot("18e_map_zoomed_out");
    // the live feed: a packet only the observers heard, its route ending at the observer, not here
    app.key(hx::K_UP); // back onto +
    app.key(hx::K_ENTER);
    app.key(hx::K_ENTER);
    app.key(hx::K_ENTER);
    pump(100);
    {
        hx::Packet k;
        k.type = hx::PktType::GroupText, k.hashSize = 2, k.pathLen = 2, k.time = NOW, k.len = 72, k.snr4 = 30;
        memcpy(k.path, contactKey("Auburn W6EK"), 2);
        memcpy(k.path + 2, contactKey("Rocklin Hill"), 2);
        strcpy(k.from, "#smf");
        k.viaNet = true;
        memcpy(k.obsKey, contactKey("Folsom Ridge Rptr"), 6);
        strcpy(k.via, "Folsom Ridge Rptr");
        app.onPacket(k);
        pump(500);
        shot("19a_map_feed_flight");
        pump(1200);
        shot("19b_map_feed_landed");
    }
    app.key(hx::K_ENTER);
    app.touched();
    // ... and its message in the chat, marked as such; then one we send, heard by three observers
    hx::HarnessAccess::channel(app, 1);
    pump(200);
    {
        hx::Message mm;
        mm.conv.channel = 1;
        strcpy(mm.from, "Dennis Mobile");
        mm.text = "Anyone copy? I can get out but can't hear a thing down here";
        mm.time = NOW;
        mm.pathLen = 2;
        mm.viaNet = true;
        app.onMessage(mm);
    }
    pump(200);
    for (const char *c = "Copy you Dennis, loud and clear"; *c; c++)
        app.key((uint8_t)*c);
    app.key(hx::K_ENTER);
    const uint32_t sentId = model.nextId - 1;
    pump(200);
    if (WD > HT) { // the keyboard light came on with the typing, and goes off 10 s later
        printf("keyboard light while typing: %d\n", model.keyLightLevel);
        if (model.keyLightLevel <= 0)
            return 1;
        pump(10500);
        printf("keyboard light 10 s later: %d\n", model.keyLightLevel);
        if (model.keyLightLevel != 0)
            return 1;
    }
    app.onHeard(sentId, 1);
    app.onHeard(sentId, 3);
    pump(200);
    shot("19c_chat_via_internet");
    { // repeaters heard passing it on: the screen says so, and the web page gets the line again with the counts
        std::string before, after, none;
        app.webJson(before, model.contactsVersion(), 1u << 30, 0, 0);
        const size_t at = before.rfind("{\"s\":");
        const uint32_t had = at == std::string::npos ? 0 : strtoul(before.c_str() + at + 5, nullptr, 10);
        app.onRepeated(sentId, 1, 1);
        app.onRepeated(sentId, 4, 3);
        pump(200);
        shot("19c2_chat_repeats_heard");
        app.webJson(after, model.contactsVersion(), 1u << 30, had, 0);
        printf("sent message again for the page, with counts: %s\n", after.find("\"rp\":4,\"fh\":3,\"ob\":3") != std::string::npos ? "yes" : "NO");
        if (after.find("\"rp\":4,\"fh\":3,\"ob\":3") == std::string::npos)
            return 1;
        app.webJson(none, model.contactsVersion(), 1u << 30, 1u << 30, 0); // a page that has it isn't sent it again
        if (none.find("\"rp\"") != std::string::npos)
            return 1;
    }
    app.key(hx::K_BACK);
    app.selectTab(hx::App::T_MORE);
    hx::HarnessAccess::more(app, hx::App::M_CONNECT);
    pump(200);
    lv_obj_scroll_to_view_recursive(hx::HarnessAccess::feedField(app), LV_ANIM_OFF);
    pump(200);
    shot("19d_settings_feed");
    app.selectTab(hx::App::T_HOME);
    pump(100);
    // every theme: Home, Live, Chats, a chat, More and its lock screen
    for (int t = 0; t < hx::TH_COUNT; t++) {
        model.setUiPref(hx::THEME_KEY, t);
        app.begin();
        char name[40];
        for (int tab : {(int)hx::App::T_HOME, (int)hx::App::T_LIVE, (int)hx::App::T_NODES, (int)hx::App::T_CHATS, (int)hx::App::T_MORE}) {
            app.selectTab(tab);
            pump(200);
            snprintf(name, sizeof(name), "10_theme%02d_tab%d", t, tab);
            shot(name);
        }
        hx::HarnessAccess::channel(app, 0);
        pump(300);
        snprintf(name, sizeof(name), "10_theme%02d_chat", t);
        shot(name);
        app.selectTab(hx::App::T_HOME);
        hx::HarnessAccess::lock(app);
        pump(200);
        snprintf(name, sizeof(name), "10_theme%02d_lock", t);
        shot(name);
        hx::HarnessAccess::unlock(app);
    }
    // a pick from the older lists: carried over once, never out of range, the same when it starts again
    {
        const int OLD[][2] = {{-5, 0}, {0, 0}, {1, hx::TH_EPAPER}, {2, hx::TH_NIGHTRED}, {3, hx::TH_AMBER}, {4, 0}, {5, 0}, {6, 0}, {7, 0}, {8, 0}, {9, 0},
                              {10, 2}, {11, 3}, {12, 4}, {13, 5}, {14, 6}, {15, 7}, {16, 8}, {17, 9}, {18, 0}, {2147483647, 0}};
        for (const auto &o : OLD) {
            model.setUiPref(hx::THEME_KEY_OLD, o[0]);
            model.setUiPref(hx::THEME_KEY, -1);
            for (int again = 0; again < 2; again++) {
                app.begin();
                if (model.uiPref(hx::THEME_KEY, -1) != o[1]) { printf("theme: old %d became %d, not %d\n", o[0], model.uiPref(hx::THEME_KEY, -1), o[1]); return 1; }
            }
        }
        for (int bad : {-2147483647, -2, (int)hx::TH_COUNT, 2147483647}) {
            model.setUiPref(hx::THEME_KEY, bad);
            app.begin();
            if (model.uiPref(hx::THEME_KEY, -1) != 0) { printf("theme: %d wasn't put right\n", bad); return 1; }
        }
        model.setUiPref(hx::THEME_KEY_OLD, 0);
    }
    // wallpapers (Rainbow with Aurora, Hoptics with Ridgelines), the lock screen, large chat text
    model.setUiPref(hx::THEME_KEY, hx::TH_RAINBOW);
    model.setUiPref("wall", 3);
    app.begin();
    app.selectTab(hx::App::T_HOME);
    pump(200);
    shot("24_wallpaper_rainbow");
    app.selectTab(hx::App::T_CHATS);
    pump(200);
    shot("24b_wallpaper_chats");
    model.setUiPref(hx::THEME_KEY, 0);
    model.setUiPref("wall", 1);
    app.begin();
    app.selectTab(hx::App::T_HOME);
    pump(200);
    shot("24c_wallpaper_hoptics");
    hx::HarnessAccess::lock(app);
    pump(200);
    shot("25_lock_screen");
    hx::HarnessAccess::unlock(app);
    model.setUiPref("wall", 0);
    hx::HarnessAccess::lock(app);
    pump(200);
    shot("25b_lock_plain");
    hx::HarnessAccess::unlock(app);
    model.setUiPref("chattext", 1);
    app.begin();
    hx::HarnessAccess::channel(app, 1);
    pump(300);
    shot("26_chat_large_text");
    hx::HarnessAccess::channel(app, 0);
    pump(300);
    shot("27_international_chat");
    model.setUiPref("chattext", 0);
    app.begin();

    { // Reach: what this radio sent, a packet's trip on the map, the test, who hears it, a trace
        using HA = hx::HarnessAccess;
        auto pkt = [&](const char *id, hx::PktType ty, bool mine, uint32_t ago, std::initializer_list<uint8_t> path, const char *from) {
            hx::Packet p;
            p.type = ty, p.mine = mine, p.time = NOW - ago, p.hasHash = true, p.hashSize = 2, p.pathLen = (uint8_t)(path.size() / 2), p.snr4 = 18, p.rssi = -88, p.len = 60;
            memcpy(p.hash, id, 8);
            int k = 0;
            for (uint8_t b : path)
                p.path[k++] = b;
            snprintf(p.from, sizeof(p.from), "%s", from);
            app.onPacket(p);
        };
        pkt("OLDADVRT", hx::PktType::Advert, true, 2400, {}, "me");
        pkt("CHANMSG1", hx::PktType::GroupText, true, 130, {}, "me");
        pkt("CHANMSG1", hx::PktType::GroupText, false, 128, {0xA4, 0x10}, "me");
        pkt("CHANMSG1", hx::PktType::GroupText, false, 127, {0x51, 0xF2}, "me");
        pkt("CHANMSG1", hx::PktType::GroupText, false, 126, {0xA4, 0x10, 0x8B, 0x06}, "me");
        pkt("HEARDPK1", hx::PktType::GroupText, false, 60, {0x3E, 0x7B, 0xA4, 0x10}, "#smf");
        pkt("HEARDPK2", hx::PktType::Advert, false, 20, {}, "Folsom Ridge Rptr");
        app.touched();
        app.selectTab(hx::App::T_MORE);
        HA::more(app, -1);
        pump(400);
        shot("60_reach_in_more");
        HA::reach(app);
        pump(200);
        shot("61_reach_packets");
        HA::reachRow(app, 1);
        pump(300);
        shot("62_reach_asking");
        pump(2300);
        shot("62b_reach_replay");
        pump(4000);
        shot("62c_reach_trip");
        HA::reachPick(app, 1);
        pump(100);
        shot("62d_reach_next_observer");
        app.key(hx::K_BACK);
        pump(100);
        if (HA::reachView(app)) { printf("reach: Back didn't return to the list\n"); return 1; }
        HA::reachShow(app, 1);
        pump(100);
        shot("63_reach_test");
        HA::reachTest(app);
        pump(300);
        pkt("NEWADVRT", hx::PktType::Advert, true, 0, {}, "me");
        pkt("NEWADVRT", hx::PktType::Advert, false, 0, {0xA4, 0x10}, "me");
        pump(9000);
        shot("63b_reach_testing");
        pump(50000);
        shot("63c_reach_answer");
        if (HA::reachTitle(app) != "Working well") { printf("reach: the test said '%s'\n", HA::reachTitle(app).c_str()); return 1; }
        HA::reachScroll(app, 120);
        pump(100);
        shot("63d_reach_answer_more");
        app.touched();
        HA::reachShow(app, 2);
        pump(1500);
        shot("64_reach_hears");
        HA::reachShow(app, 3);
        pump(100);
        shot("65_reach_trace");
        HA::reachWay(app, 0);
        HA::reachWay(app, 1);
        pump(100);
        shot("65b_reach_trace_picked");
        HA::reachTrace(app);
        pump(2500);
        shot("65c_reach_trace_done");
        app.key(hx::K_BACK);
        pump(100);
        if (HA::reachOpen(app)) { printf("reach: Back didn't close it\n"); return 1; }
    }
    // Chasqui: join with the console's code, the team page, a roll call, a teammate's NEED HELP, sending HELP
    {
        using HA = hx::HarnessAccess;
        uint8_t key[16];
        for (int i = 0; i < 16; i++)
            key[i] = (uint8_t)(0x5A ^ (i * 29));
        char code[34];
        chq_code_make(key, code);
        app.selectTab(hx::App::T_MORE);
        HA::more(app, hx::App::M_MESSAGES);
        pump(100);
        HA::chqFields(app, "Ridge Team", "nonsense");
        lv_obj_send_event(HA::chqJoinBtn(app), LV_EVENT_CLICKED, nullptr);
        pump(100);
        if (HA::chq(app).on()) { printf("chasqui: joined with a bad code\n"); return 1; }
        HA::chqFields(app, "Ridge Team", code);
        pump(8000); // the toast goes
        lv_obj_scroll_to_view_recursive(HA::chqJoinBtn(app), LV_ANIM_OFF);
        pump(100);
        shot("40_chasqui_join");
        lv_obj_send_event(HA::chqJoinBtn(app), LV_EVENT_CLICKED, nullptr);
        pump(200);
        if (!HA::chq(app).on() || HA::chq(app).channel() < 0) { printf("chasqui: didn't join\n"); return 1; }
        const int ch = HA::chq(app).channel();
        auto team = [&](const char *from, const char *text, int hops) {
            hx::Message mm;
            mm.conv.channel = (uint8_t)ch;
            strncpy(mm.from, from, sizeof(mm.from) - 1);
            mm.text = text;
            mm.time = NOW;
            mm.pathLen = (int8_t)hops;
            app.onMessage(mm);
        };
        team("Ridge Base", "^S OK at the trailhead", 1);
        pump(1000);
        team("Mara", "^P 38.70120,-121.18050 MOVE", 2);
        pump(1000);
        team("Tomas", "^P 38.66810,-121.26530 RALLY", 3);
        team("Ridge Base", "^M a1z WATER 38.68400,-121.20100 Spring by the oak", 1);
        team("Ridge Base", "^M c7k HAZ 38.69900,-121.25500 Washout", 1);
        pump(300);
        team("Ridge Base", "^L SAFE|EN ROUTE|AT CP|OUT|STAGING|SEARCHING|", 1); // the command post names the buttons
        char err[96];
        HA::chq(app).setStatus(ST_MOVE, err, sizeof err);
        pump(3100);
        HA::chqOpen(app);
        pump(300);
        shot("41_chasqui_team");
        HA::chqScroll(app, 160);
        pump(100);
        shot("41b_chasqui_quick_reports");
        HA::chqScroll(app, -400);
        // the roll call asks in its box, and its answer goes once
        team("Ridge Base", "^R 12", 1);
        pump(300);
        if (!HA::chqAsking(app) || HA::chqAskKind(app) != 2) { printf("chasqui: no roll-call box\n"); return 1; }
        shot("42_chasqui_roll_call");
        HA::chqAnswer(app, true);
        pump(300);
        if (!HA::chq(app).roll().answered) { printf("chasqui: roll call not answered\n"); return 1; }
        // a teammate's NEED HELP: the alarm, then the list with them first
        team("Tomas", "^H 38.66810,-121.26530 twisted ankle", 3);
        pump(300);
        if (!HA::chqAsking(app) || HA::chqAskKind(app) != 3) { printf("chasqui: no HELP alarm\n"); return 1; }
        shot("43_chasqui_help_alarm");
        HA::chqAnswer(app, true);
        pump(300);
        shot("44_chasqui_team_help");
        HA::chqScroll(app, 400);
        pump(100);
        shot("44b_chasqui_team_lower");
        // sending NEED HELP asks first
        pump(3100);
        HA::chqAsk(app, 1);
        pump(100);
        shot("45_chasqui_send_help");
        HA::chqAnswer(app, false);
        if (HA::chq(app).myStatus() == ST_HELP) { printf("chasqui: Cancel sent HELP\n"); return 1; }
        // v2: your call for help answered (the command post, then a teammate on the way)
        HA::chq(app).help("fell at the ford", err, sizeof err);
        pump(300);
        {
            char k[64];
            snprintf(k, sizeof k, "^K ACK %s", model.name);
            team("Ridge Base", k, 1);
            snprintf(k, sizeof k, "^K ENRT %s", model.name);
            team("Mara", k, 2);
        }
        pump(1200);
        if (HA::chq(app).helpAnswers() != 2) { printf("chasqui: help answers not taken\n"); return 1; }
        HA::chqScroll(app, -400);
        pump(300);
        shot("45b_chasqui_help_answered");
        pump(3100);
        HA::chq(app).setStatus(ST_OK, err, sizeof err);
        pump(300);
        if (model.chasquiLevel() >= 2) {
            HA::chqAsk(app, 5);
            pump(100);
            shot("46_chasqui_drop_marker");
            HA::chqAnswer(app, false);
            HA::chqClose(app);
            app.selectTab(hx::App::T_MAP);
            pump(500);
            shot("47_chasqui_map");
            // a marker goes where it was asked to: at the radio, or at the cross on the map
            auto drop = [&](int where, double &la, double &lo) {
                pump(7000); // lines to the team are spaced out
                HA::chqAsk(app, 5);
                if (HA::chqWhereNow(app) != 0) return false; // it starts on the radio's own position
                HA::chqWhere(app, where);
                const int had = HA::chq(app).markCount();
                HA::chqAnswer(app, true);
                if (HA::chq(app).markCount() != had + 1) return false;
                for (int i = 0; i <= had; i++)
                    if (HA::chq(app).markAt(i).mine) la = HA::chq(app).markAt(i).lat, lo = HA::chq(app).markAt(i).lon;
                return true;
            };
            double aLa = 0, aLo = 0, bLa = 0, bLo = 0;
            app.selectTab(hx::App::T_MAP);
            for (int i = 0; i < 5; i++) app.key('c'); // the map moves east, away from the radio
            pump(100);
            if (!drop(0, aLa, aLo) || !drop(1, bLa, bLo)) { printf("chasqui: marker not dropped\n"); return 1; }
            printf("chasqui: marker at the radio %.5f,%.5f, at the cross %.5f,%.5f\n", aLa, aLo, bLa, bLo);
            if (!HA::underCross(app, bLa, bLo) || HA::underCross(app, aLa, aLo)) { printf("chasqui: the cross's marker isn't at the cross\n"); return 1; }
            pump(300);
            shot("47b_chasqui_map_cross");
        }
        HA::chqClose(app);
        app.selectTab(hx::App::T_HOME);
        pump(300);
        shot("48_chasqui_home_card");
        app.selectTab(hx::App::T_CHATS);
        HA::channel(app, (uint8_t)ch);
        pump(300);
        shot("49_chasqui_chat_words");
        app.selectTab(hx::App::T_MORE);
        HA::more(app, hx::App::M_MESSAGES);
        pump(100);
        HA::chqShowMore(app);
        pump(300);
        shot("49b_chasqui_more_card");
        HA::chqAsk(app, 4); // leave
        HA::chqAnswer(app, true);
        pump(100);
        if (HA::chq(app).on() || HA::chq(app).channel() >= 0) { printf("chasqui: didn't leave\n"); return 1; }
        app.selectTab(hx::App::T_HOME);
        pump(100);
    }
    app.selectTab(hx::App::T_HOME);
    pump(100);
    model.setUiPref(hx::THEME_KEY, 0);

    // reused Live rows: after packets that change every row's type, edge and colours, the list must look exactly like a
    // freshly built one (build_and_run.sh compares 30_live_reused with 30_live_fresh). Rainbow, so edges count too.
    model.setUiPref(hx::THEME_KEY, hx::TH_RAINBOW);
    app.begin();
    app.selectTab(hx::App::T_LIVE);
    pump(300);
    for (int i = 0; i < 3; i++) {
        hx::Packet k;
        k.type = i == 1 ? hx::PktType::Text : hx::PktType::Advert, k.direct = i == 2, k.pathLen = i, k.rssi = -90 - i;
        k.snr4 = 30 - 25 * i, k.time = NOW - 2, k.mine = i == 1, k.len = 40;
        if (i != 1)
            snprintf(k.from, sizeof(k.from), "Pool test %d", i);
        app.onPacket(k);
        pump(300);
    }
    shot("30_live_reused");
    app.begin();
    app.selectTab(hx::App::T_LIVE);
    pump(300);
    shot("30_live_fresh");
    model.setUiPref(hx::THEME_KEY, 0);
    app.begin();
    app.selectTab(hx::App::T_HOME);
    pump(100);
    // timings (with HX_PERF set): a full Nodes list, a full chat, each tab; desktop numbers, for comparing
    if (getenv("HX_PERF")) {
        using HA = hx::HarnessAccess;
        auto ms = [](auto t0) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
        for (int i = 0; i < 130; i++) {
            hx::Contact c;
            snprintf(c.name, sizeof(c.name), "Node %03d Somewhere", i);
            c.type = i % 3 ? hx::NodeType::Chat : hx::NodeType::Repeater;
            c.pathLen = i % 4;
            c.lastHeard = NOW - i * 60;
            for (int k = 0; k < 6; k++)
                c.key[k] = (uint8_t)(i * 7 + k * 13 + 1);
            model.contacts.push_back(c);
        }
        model.ver++;
        app.selectTab(hx::App::T_NODES);
        pump(100);
        auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 10; i++)
            HA::refreshNodes(app);
        printf("perf: Nodes list (%zu contacts) %.2f ms\n", model.contacts.size(), ms(t0) / 10);
        t0 = std::chrono::steady_clock::now();
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(nullptr);
        printf("perf: Nodes full redraw %.2f ms\n", ms(t0));
        HA::channel(app, 1);
        for (int i = 0; i < 70; i++)
            HA::sendText(app, "A message long enough to wrap onto a second line on the small screens");
        t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 10; i++)
            HA::renderChat(app);
        printf("perf: chat (%zu lines) %.2f ms\n", HA::lines(app), ms(t0) / 10);
        app.key(hx::K_BACK);
        t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 10; i++)
            HA::refreshChats(app);
        printf("perf: Chats list %.2f ms\n", ms(t0) / 10);
        for (int t = 0; t < hx::App::T_COUNT; t++) {
            t0 = std::chrono::steady_clock::now();
            app.selectTab(t);
            lv_refr_now(nullptr);
            printf("perf: tab %d %.2f ms\n", t, ms(t0));
        }
        return 0;
    }

    { // the keys on the lock screen, the search on Nodes, Backspace as Back, units and the 12-hour clock
        using H = hx::HarnessAccess;
        int bad = 0;
        auto want = [&](bool ok, const char *what) {
            if (!ok)
                printf("FAIL %s\n", what), bad++;
        };
        auto type = [&](const char *t) {
            for (; *t; t++)
                app.key((uint8_t)*t);
            pump(400);
        };
        app.touched();
        app.selectTab(hx::App::T_HOME);
        const int wasTimeout = model.uiPref("timeout", 60);
        model.setUiPref("lock", 1);
        model.setUiPref("timeout", 60);
        pump(61000);
        want(!H::awake(app) && H::locked(app), "the screen goes off and locks");
        for (int i = 0; i < 6; i++)
            app.key(i % 2 ? hx::K_UP : hx::K_RIGHT);
        want(H::awake(app) && H::locked(app), "a roll of the trackball wakes the screen and leaves it locked");
        pump(16000);
        want(!H::awake(app) && H::locked(app), "left locked, it goes dark again after 15 s");
        app.key(hx::K_ENTER);
        want(H::awake(app) && H::locked(app), "the key that wakes it only wakes it");
        app.key(hx::K_ENTER);
        want(!H::locked(app), "the next key unlocks it");
        model.setUiPref("lock", 0);
        model.setUiPref("timeout", wasTimeout);

        app.selectTab(hx::App::T_MORE);
        pump(100);
        for (int i = 0; i < 4; i++)
            want(H::onColour(app, i), "a quick switch's label follows its state");

        const auto keep = model.contacts;
        for (int i = 0; i < 300; i++) { // a busy mesh: far more nodes than the list shows
            hx::Contact c;
            c.key[0] = 0xEE, c.key[1] = (uint8_t)(i >> 8), c.key[2] = (uint8_t)i;
            snprintf(c.name, sizeof(c.name), "Filler %03d", i);
            c.type = hx::NodeType::Chat;
            c.lastHeard = c.lastAdvert = NOW - 100000 - i;
            model.contacts.push_back(c);
        }
        model.ver++;
        app.selectTab(hx::App::T_NODES);
        pump(400);
        shot("31_nodes_one_row_of_chips");
        if (WD > HT)
            want(H::chipsOneRow(app), "the chips fit on one row");
        H::tapMore(app), H::tapMore(app);
        pump(100);
        want(H::rows(app) == 120 && H::more(app).find("Newest 120 of") == 0, "120 rows, and the button says how many there are");
        H::tapMore(app);
        want(H::finding(app) && H::rows(app) == 120, "past 120 the button opens the search");
        app.key(hx::K_BACK);
        if (H::finding(app)) // portrait: Back closed the keyboard first
            app.key(hx::K_BACK);
        want(!H::finding(app), "Back closes the search");

        app.selectTab(hx::App::T_NODES);
        pump(300);
        type("fILLER 299"); // the oldest one: never in the list itself
        want(H::finding(app) && H::rows(app) == 1 && H::firstRow(app) == "Filler 299", "typing finds a node the list doesn't show");
        shot("31b_nodes_find");
        type("zz");
        want(H::finding(app) && H::more(app).empty(), "nothing found: the search stays open");
        shot("31c_nodes_find_none");
        for (int i = 0; i < 12; i++)
            app.key(hx::K_BKSP);
        want(H::finding(app), "Backspace clears what was typed");
        app.key(hx::K_BKSP);
        pump(300);
        if (H::finding(app)) // portrait: the first Back closed the keyboard
            app.key(hx::K_BKSP);
        want(!H::finding(app) && H::rows(app) == 40, "Backspace with nothing typed closes the search");
        type("ee012b"); // the start of a key: node 299
        want(H::rows(app) == 1 && H::firstRow(app) == "Filler 299", "the start of a key finds a node");
        if (model.hasKeyboard()) {
            app.key(hx::K_ENTER);
            want(H::nodeOpen(app), "Enter opens the one found");
            app.key(hx::K_BACK);
            want(H::finding(app), "Back returns to the search");
        }
        app.selectTab(hx::App::T_HOME);
        want(!H::finding(app), "leaving the page ends the search");

        // an advert re-sorts the list: the cursor stays on its node
        app.selectTab(hx::App::T_NODES);
        pump(300);
        for (int i = 0; i < 8 && H::focusRow(app).empty(); i++)
            app.key(hx::K_DOWN);
        app.key(hx::K_DOWN);
        const std::string on = H::focusRow(app);
        model.contacts.back().lastHeard = NOW; // the last one is now the newest
        model.ver++;
        pump(400);
        want(!on.empty() && H::focusRow(app) == on, "the cursor stays on its node when the list changes");
        model.contacts = keep;
        model.ver++;

        H::channel(app, 1);
        pump(300);
        H::clearInput(app);
        app.key('a');
        app.key(hx::K_BKSP);
        want(H::chatIsOpen(app), "Backspace deletes a letter");
        app.key(hx::K_BKSP);
        want(!H::chatIsOpen(app), "Backspace in an empty message box goes back");

        model.setUiPref("units", 1);
        model.setUiPref("clock12", 1);
        app.begin();
        app.selectTab(hx::App::T_MAP);
        pump(300);
        shot("32_map_miles");
    {   // favourites: marked on a node's page, starred and first in Nodes, and a filter of their own
        using HA = hx::HarnessAccess;
        std::vector<hx::Contact> was = model.contacts;
        for (auto &c : model.contacts) c.favourite = false;
        app.selectTab(hx::App::T_NODES);
        HA::tapChip(app, 6);
        pump(200);
        HA::refreshNodes(app);
        shot("nodes_fav_none");
        HA::tapChip(app, 0);
        const hx::Contact pick = model.contacts.back();
        HA::node(app, pick.key);
        pump(200);
        shot("node_favourite");
        if (!HA::tapNode(app, "Favourite") || !model.contacts.back().favourite) { printf("favourites: the button didn't mark it\n"); return 1; }
        if (!HA::tapNode(app, "Unfavourite") || model.contacts.back().favourite) { printf("favourites: it couldn't be undone\n"); return 1; }
        HA::tapNode(app, "Favourite");
        HA::shutNode(app);
        HA::refreshNodes(app);
        const std::string starred = std::string("\xE2\x98\x85 ") + pick.name;
        if (HA::firstRow(app) != starred) { printf("favourites: %s isn't first with a star\n", pick.name); return 1; }
        pump(200);
        shot("nodes_fav");
        if (!HA::chipsOneRow(app) && lv_display_get_horizontal_resolution(nullptr) > 240) { printf("favourites: the chips don't fit on a row\n"); return 1; }
        HA::tapChip(app, 6);
        HA::refreshNodes(app);
        if (HA::rows(app) != 1 || HA::firstRow(app) != starred) { printf("favourites: the filter shows others\n"); return 1; }
        HA::tapChip(app, 0);
        model.contacts = was;
        HA::refreshNodes(app);
    }
    {   // which messages pop up: each kind can be kept off the screen, and is still unread in Chats
        using HA = hx::HarnessAccess;
        app.selectTab(hx::App::T_HOME);
        hx::ConvKey ch, dm;
        ch.channel = model.channels[0].index;
        dm.dm = true;
        memcpy(dm.key, model.contacts[0].key, 6);
        const auto pops = [&](const hx::ConvKey &k, const char *text) {
            HA::toastDown(app);
            const uint32_t n = HA::unread(app, k);
            hx::Message g{};
            g.conv = k;
            snprintf(g.from, sizeof(g.from), "Tester");
            g.text = text;
            app.onMessage(g);
            if (HA::unread(app, k) != n + 1) { printf("pop-ups: a message wasn't counted as unread\n"); exit(1); }
            return HA::toastUp(app);
        };
        const std::string me = std::string("@[") + model.nodeName() + "] hi";
        char one[16];
        snprintf(one, sizeof(one), "notif_%u", (unsigned)ch.channel);
        struct { int all, chan, direct; bool plain, mention, dm; } T[] = {
            {0, 0, 0, true, true, true}, {1, 0, 0, false, true, true}, {2, 0, 0, false, false, true}, {2, 0, 2, false, false, false},
            {2, 1, 2, true, true, false}, {0, 3, 0, false, false, true}, {0, 2, 0, false, true, true}, {99, -7, 55, true, true, true}};
        for (auto &t : T) {
            model.setUiPref("notif", t.all), model.setUiPref(one, t.chan), model.setUiPref("notif_dm", t.direct);
            if (pops(ch, "hello") != t.plain || pops(ch, me.c_str()) != t.mention || pops(dm, "hello") != t.dm) {
                printf("pop-ups: wrong with %d %d %d\n", t.all, t.chan, t.direct);
                return 1;
            }
        }
        model.setUiPref("notif", 0), model.setUiPref(one, 0), model.setUiPref("notif_dm", 0);
        HA::toastDown(app);
        app.selectTab(hx::App::T_MORE);
        HA::more(app, 1);
        HA::toPopUps(app);
        pump(200);
        shot("more_messages_popups");
        app.selectTab(hx::App::T_HOME);
    }
    {   // the map key on the map: the d-pad pans; OK gives the controls back; D pans up
        using HA = hx::HarnessAccess;
        app.selectTab(hx::App::T_MAP);
        pump(200);
        double x0, y0, x1, y1;
        HA::mapCentreAt(app, x0, y0);
        app.key(hx::K_GOTO + hx::App::T_MAP);
        if (!HA::panMode(app)) { printf("map: the map key didn't start panning\n"); return 1; }
        app.key(hx::K_UP);
        app.key(hx::K_LEFT);
        pump(200);
        HA::mapCentreAt(app, x1, y1);
        if (x1 == x0 && y1 == y0) { printf("map: the d-pad didn't pan\n"); return 1; }
        app.key(hx::K_ENTER);
        if (HA::panMode(app)) { printf("map: OK didn't stop panning\n"); return 1; }
        HA::mapCentreAt(app, x0, y0);
        app.key('d');
        pump(200);
        HA::mapCentreAt(app, x1, y1);
        if (y1 >= y0) { printf("map: D didn't pan up\n"); return 1; }
        app.selectTab(hx::App::T_HOME);
        if (HA::panMode(app)) { printf("map: panning outlived the map\n"); return 1; }
    }
        H::node(app, model.contacts[0].key);
        pump(200);
        shot("32b_node_miles");
        H::channel(app, 1);
        pump(300);
        shot("32c_chat_12h");
        H::lock(app);
        pump(100);
        shot("32d_lock_12h");
        H::unlock(app);
        model.setUiPref("units", 0);
        model.setUiPref("clock12", 0);
        app.begin();
        pump(200);
        if (bad)
            return 1;
    }

    // a restart: a new App on the same radio finds the chats where they were
    hx::HarnessAccess::saveChats(app);
    printf("chat history: %zu bytes\n", model.files["chats"].size());
    {
        hx::App again(model);
        gApp = &again;
        again.begin();
        again.selectTab(hx::App::T_CHATS);
        pump(300);
        shot("22_chats_after_restart");
        hx::HarnessAccess::channel(again, 1);
        pump(300);
        shot("22b_chat_after_restart");
    }
    { // panning: a drag over tiles already drawn copies kept tiles, it doesn't read and decode them again
        auto &tm = hoptics::TileMap::get();
        const int16_t w = 320, h = 240;
        tm.buffer(w, h);
        auto waitIdle = [&] {
            for (int i = 0; i < 600 && !tm.idle(); i++)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
        };
        hoptics::MapView a;
        a.z = 12, a.ox = 171267 - w / 2, a.oy = 401865 - h / 2, a.w = w, a.h = h, a.style = hoptics::MapStyle::Dark;
        tm.request(a);
        waitIdle();
        const uint32_t d0 = tm.decodes();
        int pf = 0;
        hoptics::MapView v = a;
        for (int step = 0; step < 20; step++) { // a 200 px drag and back, 20 px at a time
            const int32_t dx = step < 10 ? 20 : -20;
            v.ox += dx;
            tm.shiftAndRequest(-dx, 0, v);
            waitIdle();
        }
        const uint32_t d1 = tm.decodes();
        pf += d1 - d0 > 3; // at most the one new column of tiles the drag uncovered
        tm.request(a);
        waitIdle();
        pf += tm.decodes() != d1; // back where it started: nothing decoded
        printf("map panning: %u decodes for a 200 px drag and back, %d failed checks\n", (unsigned)(d1 - d0), pf);
        if (pf)
            return 1;
    }
    { // a channel message with broken bytes (MeshCore doesn't check a channel's text): kept, but well-formed
        msg(false, 2, "Bad\xFF\xC0Name\x01", "hi\xED\xA0\x80 \xF0\x9F\x93 x\x1b[2J\nok", 100, 1);
        hx::ConvKey k;
        k.dm = false;
        k.channel = 2;
        const std::string f = hx::HarnessAccess::lastLine(app, k, true), t = hx::HarnessAccess::lastLine(app, k, false);
        const std::string R = "\xEF\xBF\xBD";
        if (f != "Bad" + R + R + "Name " || t != "hi" + R + R + R + " " + R + R + R + " x [2J\nok") {
            fprintf(stderr, "FAIL: broken bytes in a channel message: from '%s', text '%s'\n", f.c_str(), t.c_str());
            return 1;
        }
    }
    printf("ok\n");
    return 0;
}
#endif // HX_HARNESS_NO_MAIN
