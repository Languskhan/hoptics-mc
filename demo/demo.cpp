// Hoptics-MC browser demo: the real screens (hoptics/ui) running in WebAssembly on made-up data, for the website's
// "Try it" pages. No radio, no network: the harness's fake model (harness/harness.cpp) stands in for MeshCore, with a
// live clock and a trickle of made-up traffic. The page (site/demo/hx-demo.js) draws the frame buffer and passes in
// touches and keys. Every node, name and message is invented. MIT licence, see LICENSE.
#define HX_HARNESS_NO_MAIN
#include "../harness/harness.cpp"
#include <ctime>

#define EXPORT(n) extern "C" __attribute__((export_name(n)))

namespace
{
enum Board { B_TDECK, B_M9, B_HELTEC, B_HELTEC_R8, B_COUNT };
const char *const kBoard[B_COUNT] = {"LilyGO T-Deck Plus", "Elecrow ThinkNode M9", "Heltec V4 Expansion Kit",
                                     "Heltec V4-R8 Expansion Kit V2"};
int board = B_TDECK;
uint32_t shift = 0; // real unix time - the harness's fixed NOW, so its "heard 5 min ago" stays 5 min ago

uint32_t realNow(void) { return (uint32_t)time(nullptr); }

class Demo : public Fake
{
  public:
    Demo()
    {
        strcpy(name, "Hoptics Demo");
        for (auto &c : contacts) {
            c.lastHeard += shift;
            c.lastAdvert += shift;
        }
        bt = true;
        prefs["maptiles"] = 0; // the street map would need tiles from the internet: the demo shows the node map alone
    }
    const char *boardName() const override { return kBoard[board]; }
    uint32_t now() const override { return realNow(); }
    bool hasKeyboard() const override { return board == B_TDECK || board == B_M9; }
    bool hasKeyLight() const override { return board == B_TDECK; }
    hx::Stats stats() const override
    {
        hx::Stats s = Fake::stats();
        const uint32_t up = fakeMs / 1000;
        s.rx += rxExtra, s.tx += txExtra, s.uptimeS += up;
        s.lastRssi = -96, s.lastSnr4 = 22;
        return s;
    }
    // what you send gets answers a moment later, as it would on a real mesh
    uint32_t sendText(const hx::ConvKey &to, const char *) override
    {
        const uint32_t id = nextId++;
        txExtra++;
        if (to.dm) {
            later.push_back({fakeMs + 1800, [id] { gApp->onDelivered(id, true); }});
        } else {
            later.push_back({fakeMs + 1200, [id] { gApp->onRepeated(id, 1, 1); }});
            later.push_back({fakeMs + 2600, [id] { gApp->onRepeated(id, 3, 2); }});
            later.push_back({fakeMs + 3400, [id] { gApp->onHeard(id, 2); }});
        }
        return id;
    }
    // the web page card under More > Connect, with the PIN a browser signs in with (the website's web page demo
    // takes any six digits; this is where a real radio shows its own)
    bool webSupported() const override { return true; }
    hx::WebStatus web() const override
    {
        hx::WebStatus w;
        w.on = w.running = true;
        strcpy(w.addr, "https://192.168.1.57");
        strcpy(w.host, "hoptics-demo.local");
        strcpy(w.pin, "123456");
        w.sessions = 1;
        strcpy(w.fp, "3F:A1:9C:42:7E:0B");
        return w;
    }
    void randomBytes(uint8_t *o, size_t n) override { for (size_t i = 0; i < n; i++) o[i] = (uint8_t)rand(); } // the demo only
    bool sendAdvert(bool) override
    {
        txExtra++;
        return true;
    }
    uint32_t rxExtra = 0, txExtra = 0;
};
Demo *gDemo = nullptr;
hx::App *app = nullptr;
lv_indev_t *touch = nullptr;
int32_t tx = 0, ty = 0;
bool tdown = false, tlatch = false; // tlatch: pressed since LVGL last looked (a tap shorter than a frame still counts)

enum Phase { P_NONE, P_BOOT, P_RUN } phase = P_NONE;
uint32_t bootAt = 0, nextPkt = 0, nextMsg = 0;
int bootStepNow = -1;
uint32_t seed = 12345;
uint32_t rnd(uint32_t n) { return (seed = seed * 1103515245u + 12345u) / 65536u % (n ? n : 1); }

void touchRead(lv_indev_t *, lv_indev_data_t *d)
{
    d->point.x = tx;
    d->point.y = ty;
    d->state = tdown || tlatch ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    tlatch = false;
}

// one made-up packet heard from a contact
void packet(void)
{
    static const hx::PktType kinds[] = {hx::PktType::Advert, hx::PktType::GroupText, hx::PktType::GroupText, hx::PktType::Ack,
                                        hx::PktType::Path,   hx::PktType::Text,      hx::PktType::Req};
    const hx::Contact &c = gDemo->contacts[rnd(gDemo->contacts.size())];
    hx::Packet k;
    k.type = kinds[rnd(sizeof(kinds) / sizeof(kinds[0]))];
    k.direct = k.type == hx::PktType::Ack || k.type == hx::PktType::Path || k.type == hx::PktType::Req || k.type == hx::PktType::Text;
    k.pathLen = (uint8_t)rnd(4);
    k.rssi = (int16_t)(-78 - (int)rnd(40));
    k.snr4 = (int8_t)(40 - (int)rnd(80));
    k.time = realNow();
    k.len = (uint16_t)(30 + rnd(120));
    if (k.type == hx::PktType::Advert || k.type == hx::PktType::GroupText)
        strncpy(k.from, c.name, sizeof(k.from) - 1);
    for (int h = 0; h < k.pathLen; h++)
        k.path[h] = (uint8_t)(0x3a + rnd(200));
    if (k.type == hx::PktType::Advert) {
        k.hasFromKey = true;
        memcpy(k.fromKey, c.key, 6);
    }
    gDemo->rxExtra++;
    app->onPacket(k);
}

void message(int ch, const char *from, const char *text, int ago, int hops, bool dm = false)
{
    hx::Message mm;
    mm.conv.dm = dm;
    mm.conv.channel = (uint8_t)ch;
    if (dm)
        memcpy(mm.conv.key, gDemo->contacts[2].key, 6); // Hilltop Base
    strncpy(mm.from, from, sizeof(mm.from) - 1);
    mm.text = text;
    mm.time = realNow() - ago;
    mm.pathLen = (int8_t)hops;
    mm.snr4 = (int8_t)(20 - (int)rnd(40));
    app->onMessage(mm);
}

void chatter(void)
{
    static const struct {
        int ch;
        const char *from, *text;
    } lines[] = {
        {1, "Trail Tracker", "Made it to the overlook, still 2 hops back to the valley"},
        {0, "Auburn W6EK", "Net tonight at 8 on #smf, all welcome"},
        {1, "Hilltop Base", "New antenna up, how is my signal?"},
        {0, "Folsom Ridge Rptr", "Repeater back on solar after maintenance"},
        {2, "Weather Stn", "Gusts 18 mph, temp 54F, rain starting"},
        {1, "Dennis Mobile", "Copy, hearing you through Rocklin Hill"},
        {0, "Trail Tracker", "Anyone near the lake? Testing a new node"},
        {3, "Hilltop Base", "test 1 2 3"},
    };
    static unsigned i = 0;
    const auto &l = lines[i++ % (sizeof(lines) / sizeof(lines[0]))];
    message(l.ch, l.from, l.text, 0, (int)rnd(4));
}

void startApp(void)
{
    hx::bootDone();
    app->begin();
    // the morning's traffic so far
    for (int i = 0; i < 14; i++)
        packet();
    message(1, "Trail Tracker", "Heading up the Folsom trail, anyone on?", 1500, 2);
    message(1, "Dennis Mobile", "Copy, hearing you through Rocklin Hill", 1300, 3);
    message(0, "Auburn W6EK", "Net tonight at 8 on #smf", 4000, 2);
    message(1, "Hilltop Base", "@[Hoptics Demo] can you hear the ridge repeater?", 940, 1);
    message(1, "Trail Tracker", "Summit! \xF0\x9F\x8F\x94\xEF\xB8\x8F Signal is great up here \xF0\x9F\x93\xA1\xF0\x9F\x91\x8D", 900, 2);
    message(0, "Hilltop Base", "Did the new repeater come up?", 200, 0, true);
    app->selectTab(hx::App::T_HOME);
    phase = P_RUN;
    nextPkt = fakeMs + 2500;
    nextMsg = fakeMs + 15000;
}
} // namespace

// the board to show (0 T-Deck Plus, 1 M9, 2 Heltec V4 kit, 3 V4-R8 kit) on a panel this build was made for
// tzHours: the visitor's time zone, so the clock on the screen matches theirs
EXPORT("hx_init") int hx_init(int whichBoard, int w, int h, uint32_t randomSeed, int tzHours)
{
    if (phase != P_NONE || w < 100 || h < 100 || w > 480 || h > 480 || whichBoard < 0 || whichBoard >= B_COUNT || tzHours < -12 ||
        tzHours > 14)
        return 0;
    board = whichBoard;
    seed = randomSeed | 1;
    WD = w, HT = h;
    shift = realNow() - NOW;
    fb = (uint16_t *)calloc((size_t)WD * HT, 2);
    if (!fb)
        return 0;
    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_display_t *d = lv_display_create(WD, HT);
    static uint16_t buf[480 * 40];
    lv_display_set_buffers(d, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush_cb);
    touch = lv_indev_create();
    lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touch, touchRead);
    gDemo = new Demo();
    gDemo->settings["tz"] = tzHours;
    gFake = gDemo;
    app = new hx::App(*gDemo);
    gApp = app;
    hx::bootShow(kBoard[board], "Hoptics-MC demo", (int)(seed % 3));
    phase = P_BOOT;
    bootAt = fakeMs;
    return 1;
}

EXPORT("hx_fb") uint16_t *hx_fb(void) { return fb; }

// run up to ms (the page's clock); returns 1 when the picture changed
EXPORT("hx_frame") int hx_frame(uint32_t ms)
{
    if (phase == P_NONE)
        return 0;
    if (ms <= fakeMs)
        return 0;
    if (ms - fakeMs > 200) // the tab was hidden: don't replay minutes of time
        fakeMs = ms - 200;
    static bool changed;
    changed = false;
    while (fakeMs < ms) {
        fakeMs = std::min(ms, fakeMs + 10);
        if (phase == P_BOOT) {
            const int step = (int)((fakeMs - bootAt) / 280);
            if (step != bootStepNow && step <= 8) {
                bootStepNow = step;
                hx::bootStep(step);
            }
            if (fakeMs - bootAt > 2900)
                startApp();
        } else {
            for (size_t j = 0; j < gDemo->later.size(); j++)
                if (gDemo->later[j].first <= fakeMs) {
                    auto f = gDemo->later[j].second;
                    gDemo->later.erase(gDemo->later.begin() + j--);
                    f();
                }
            if (fakeMs >= nextPkt) {
                packet();
                nextPkt = fakeMs + 1500 + rnd(5000);
            }
            if (fakeMs >= nextMsg) {
                chatter();
                nextMsg = fakeMs + 20000 + rnd(25000);
            }
            app->loop(fakeMs);
        }
    }
    lv_timer_handler();
    return 1;
}

EXPORT("hx_touch") void hx_touch(int x, int y, int down)
{
    tx = std::max(0, std::min(WD - 1, x));
    ty = std::max(0, std::min(HT - 1, y));
    if (down && !tdown) {
        tlatch = true;
        if (app && phase == P_RUN)
            app->touched();
    }
    tdown = down != 0;
}

// a printable character (Unicode code point) or one of hx::Key
EXPORT("hx_key") void hx_key(uint32_t k)
{
    if (phase != P_RUN || k == 0 || (k > 0x10FFFF && (k < hx::K_UP || k > hx::K_GOTO + hx::App::T_COUNT)))
        return;
    if (k >= 0xD800 && k < 0xE000)
        return;
    app->key(k);
}
