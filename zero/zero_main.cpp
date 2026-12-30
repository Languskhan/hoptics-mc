// Hoptics Zero: Hoptics-MC on the M5Stack Cardputer Zero (Raspberry Pi CM0, Linux). Draws straight into the LCD's
// framebuffer (or a bigger one on HDMI, scaled up), reads the keyboard from evdev, and talks to MeshCore through
// Hoptics Radio (MeshCore driving the LoRa cap, zero/radio) and any extra radios on USB. No root needed (see dist/hoptics-zero.service).
//
//   hoptics-zero [--radio NAME=TARGET]... [--fb /dev/fbN] [--size WxH] [--rotate 0|90|180|270] [--data DIR] [--no-grab]
//                [--gps DEV|off] [--app-port N [--app-lan]] [--hdmi auto|/dev/fbN [--hdmi-mirror]] [--no-log]
//     --hdmi: a dashboard on a TV (auto: the first framebuffer that isn't the LCD and is 640+ wide);
//     --hdmi-mirror: the TV shows the same screens as the Zero instead
//     --gps: the cap's GPS (default /dev/serial0). --app-port: serve the MeshCore app protocol so a phone app and
//     the screens share the radio (--app-lan: from the home network too). Packets are logged to DATA/packets.
//     TARGET: tcp:HOST:PORT (default tcp:127.0.0.1:5000, the cap) or serial:/dev/ttyACM0 (a USB companion)
//     the first --radio drives the screens; the others feed the Live tab, tagged with their name
//
// Keys: arrows (fn + F X Z C on the Zero) move, OK selects, ESC goes back, TAB next, fn+1..6 (F1..F6) or Alt+1..6
//       jump to a tab,
//       Ctrl+P: Public channel, Ctrl+A: zero-hop advert, Ctrl+Shift+A: flood advert, Ctrl+Q: quit,
//       Ctrl+R: my contact QR, Ctrl+S: scan a QR with the camera, Ctrl+F: field flasher,
//       Ctrl+G: the Chasqui team, Ctrl+E: Reach (where your packets go), Ctrl+W: the waterfall, Ctrl+U: update,
//       Ctrl+D: the TV (HDMI): Hoptics or the Pi desktop. With --hdmi the TV is Hoptics' from boot; a TV plugged in
//       later is picked up. While the desktop has it, the USB and Bluetooth keyboards are left to the desktop.
//       Ctrl+T: the keys drive the TV dashboard (arrows, OK, ESC, Tab, PgUp/PgDn, F1/F2) or come back. A mouse
//       works on the TV too: click, wheel, right button for back.
//   #alerts: --alerts [--alerts-channel '#alerts'] [--alerts-at LAT,LON] [--alerts-quake-km N]
//            [--alerts-no-weather] [--alerts-no-quakes]; builds for the flasher: --firmware-dir DIR
// MIT licence, see LICENSE.
#include "hx_ui.h"
#include "lvgl.h"
#include "map/hx_tiles.h"
#include "hx_sdr.h"
#include "zero_dash.h"
#include "zero_fb.h"
#include "zero_hold.h"
#include "zero_model.h"
#include "zero_picture.h"
#include "zero_reachpage.h"
#include "zero_splash_pick.h"
#include "zero_text.h"
#include "zero_team.h"
#include "zero_theme.h"
#include "zero_tools.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <poll.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

namespace
{
volatile sig_atomic_t gQuit = 0;
hz::EscHold gEsc; // held: closes Hoptics
void onSignal(int) { gQuit = 1; }

uint32_t monoMs()
{
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000ull + ts.tv_nsec / 1000000);
}
uint32_t tickCb(void) { return monoMs(); }

// ---- framebuffer ----
using hz::Fb;
using hz::flushTo;
hz::Fb gFb, gHdmi; // gHdmi: a mirror on a TV (--hdmi), used when its fd >= 0

// a plain file instead of /dev/fbN (tests and screenshots on a PC): RGB565, w x h, made to size
bool fbOpenFile(const std::string &path, int w, int h, Fb &o = gFb)
{
    int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    const size_t len = (size_t)w * h * 2;
    if (fd < 0 || ftruncate(fd, (off_t)len) != 0)
        return false;
    void *m = mmap(nullptr, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) {
        close(fd);
        return false;
    }
    o.fd = fd;
    o.mem = (uint8_t *)m;
    o.len = len;
    o.w = w;
    o.h = h;
    o.bpp = 16;
    o.stride = w * 2;
    return true;
}

bool fbOpen(const std::string &dev, Fb &o = gFb)
{
    int fd = open(dev.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return false;
    fb_fix_screeninfo f{};
    if (ioctl(fd, FBIOGET_VSCREENINFO, &o.v) || ioctl(fd, FBIOGET_FSCREENINFO, &f) ||
        (o.v.bits_per_pixel != 16 && o.v.bits_per_pixel != 32)) {
        close(fd);
        return false;
    }
    void *m = mmap(nullptr, f.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) {
        close(fd);
        return false;
    }
    o.fd = fd;
    o.mem = (uint8_t *)m;
    o.len = f.smem_len;
    o.w = (int)o.v.xres;
    o.h = (int)o.v.yres;
    o.bpp = (int)o.v.bits_per_pixel;
    o.stride = (int)f.line_length;
    return true;
}

// the LCD: the framebuffer whose size is 320x170 (either way round); else fb0
std::string findLcd()
{
    for (int i = 0; i < 4; i++) {
        std::string p = "/dev/fb" + std::to_string(i);
        int fd = open(p.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0)
            continue;
        fb_var_screeninfo v{};
        bool lcd = !ioctl(fd, FBIOGET_VSCREENINFO, &v) && ((v.xres == 320 && v.yres == 170) || (v.xres == 170 && v.yres == 320));
        close(fd);
        if (lcd)
            return p;
    }
    return "/dev/fb0";
}

// a framebuffer that is there now and 640+ wide: a TV on HDMI
bool isTvFb(const std::string &p)
{
    const int fd = open(p.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    fb_var_screeninfo v{};
    const bool tv = !ioctl(fd, FBIOGET_VSCREENINFO, &v) && v.xres >= 640;
    close(fd);
    return tv;
}

bool gMirror = false; // the TV shows the same screens (else its own dashboard, drawn by flushHdmiCb)
lv_display_t *gTvDisp = nullptr;

// sets the TV's framebuffer mode again (what it was opened at). The Pi desktop, or a monitor that woke up, can leave
// HDMI at another mode than the framebuffer's: then only a corner of Hoptics shows, zoomed in
void tvModeset()
{
    if (gHdmi.fd < 0 || !gHdmi.mem || !gHdmi.v.xres) // (a picture file, in tests: no mode)
        return;
    fb_var_screeninfo v = gHdmi.v;
    v.activate = FB_ACTIVATE_NOW | FB_ACTIVATE_FORCE;
    if (ioctl(gHdmi.fd, FBIOPUT_VSCREENINFO, &v))
        fprintf(stderr, "[zero] TV: can't set its mode again: %s\n", strerror(errno));
}

// a small text file, whole (sysfs and /proc): empty when it can't be read
std::string readSmall(const char *path, size_t max)
{
    std::string out;
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return out;
    char b[1024];
    for (ssize_t n; out.size() < max && (n = read(fd, b, sizeof(b))) > 0;)
        out.append(b, std::min((size_t)n, max - out.size()));
    close(fd);
    return out;
}

// will the TV crop the dashboard (its EDID offers nothing as big as the framebuffer, and no video= forces a mode)?
// Every HDMI-A-1 connector is looked at (one per DRM card): the connected one decides
bool tvCropped()
{
    if (gHdmi.fd < 0 || !gHdmi.v.xres)
        return false;
    DIR *d = opendir("/sys/class/drm");
    if (!d)
        return false;
    std::vector<std::string> conns;
    while (dirent *e = readdir(d)) {
        const char *n = e->d_name;
        const size_t len = strlen(n);
        if (len > 9 && len < 64 && !strncmp(n, "card", 4) && !strcmp(n + len - 9, "-HDMI-A-1") && conns.size() < 8)
            conns.push_back(std::string("/sys/class/drm/") + n);
    }
    closedir(d);
    const std::string cmd = readSmall("/proc/cmdline", 8192);
    for (const std::string &c : conns)
        if (!readSmall((c + "/status").c_str(), 64).compare(0, 9, "connected"))
            return hz::tvCropRisk(cmd.c_str(), readSmall((c + "/modes").c_str(), 16384).c_str(), gHdmi.w, gHdmi.h);
    return false;
}

// the TV's framebuffer now: still the size Hoptics laid the dashboard out for?
bool tvSizeChanged()
{
    if (gHdmi.fd < 0 || !gHdmi.mem)
        return false;
    fb_var_screeninfo v{};
    if (ioctl(gHdmi.fd, FBIOGET_VSCREENINFO, &v))
        return false;
    return (int)v.xres != gHdmi.w || (int)v.yres != gHdmi.h;
}
void flushCb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    flushTo(gFb, a, (const uint16_t *)px);
    if (gMirror && gHdmi.fd >= 0)
        flushTo(gHdmi, a, (const uint16_t *)px);
    lv_display_flush_ready(d);
}
void flushHdmiCb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    if (gHdmi.fd >= 0)
        flushTo(gHdmi, a, (const uint16_t *)px);
    lv_display_flush_ready(d);
}

// fits the UI (uiW x uiH) on an output: whole-number scale, centred
bool place(Fb &o, int rotate)
{
    o.rot = rotate;
    const bool turned = o.rot == 90 || o.rot == 270;
    const int panelW = turned ? o.h : o.w, panelH = turned ? o.w : o.h;
    o.scale = std::max(1, std::min(panelW / o.uiW, panelH / o.uiH));
    const int outW = o.uiW * o.scale, outH = o.uiH * o.scale;
    o.offX = turned ? (o.w - outH) / 2 : (o.w - outW) / 2;
    o.offY = turned ? (o.h - outW) / 2 : (o.h - outH) / 2;
    return o.offX >= 0 && o.offY >= 0;
}

// ---- console: keep the text console from drawing over us ----
int gTty = -1;
void consoleGraphics(bool on)
{
    if (gTty < 0) // write-only is all the console's group gets; KDSETMODE needs CAP_SYS_TTY_CONFIG (the service grants it)
        gTty = open("/dev/tty0", O_WRONLY | O_CLOEXEC);
    if (gTty >= 0)
        ioctl(gTty, KDSETMODE, on ? KD_GRAPHICS : KD_TEXT);
}

// ---- keyboards ----
struct Kbd {
    int fd;
    std::string path;
    bool mouse = false; // moves the TV's pointer (a mouse, or the mouse half of a combo receiver)
    int mdx = 0, mdy = 0; // a move being added up until its report ends
    bool zero = false;    // the Zero's own keyboard (tca8418c): its sym layer has codes of its own
};
hz::Dashboard *gDash = nullptr; // the TV's dashboard, when there is one
std::vector<Kbd> gKbds;
bool gGrab = true, gShift = false, gCtrl = false, gAlt = false, gCaps = false;
// the Zero keyboard's sym key (KEY_CD from its driver): held, tapped once for the next key, or tapped twice to lock
bool gSym = false, gSymOnce = false, gSymLock = false, gSymUsed = false;
uint64_t gSymTapAt = 0;
bool gTvDesktop = false;           // the TV switch gave the TV to the Pi desktop: so are USB and Bluetooth keyboards
std::vector<std::string> gLeftKbds; // keyboards left to the desktop (said once, not opened again)

// a keyboard plugged into USB or paired over Bluetooth (not the Zero's own, which is on I2C)
bool isExternal(int fd)
{
    input_id id{};
    return ioctl(fd, EVIOCGID, &id) == 0 && (id.bustype == BUS_USB || id.bustype == BUS_BLUETOOTH);
}

bool isMouse(int fd)
{
    unsigned long rel[(REL_MAX + 8 * sizeof(long)) / (8 * sizeof(long))] = {};
    unsigned long key[(KEY_MAX + 8 * sizeof(long)) / (8 * sizeof(long))] = {};
    if (ioctl(fd, EVIOCGBIT(EV_REL, sizeof(rel)), rel) < 0 || ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key)), key) < 0)
        return false;
    auto has = [](const unsigned long *b, int k) { return (b[k / (8 * sizeof(long))] >> (k % (8 * sizeof(long)))) & 1; };
    return has(rel, REL_X) && has(rel, REL_Y) && has(key, BTN_LEFT);
}

bool isKeyboard(int fd)
{
    unsigned long bits[(KEY_MAX + 8 * sizeof(long)) / (8 * sizeof(long))] = {};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0)
        return false;
    auto has = [&](int k) { return (bits[k / (8 * sizeof(long))] >> (k % (8 * sizeof(long)))) & 1; };
    return has(KEY_A) && has(KEY_Z) && has(KEY_ENTER);
}

void scanKeyboards()
{
    DIR *d = opendir("/dev/input");
    if (!d)
        return;
    for (dirent *e; (e = readdir(d));) {
        if (strncmp(e->d_name, "event", 5))
            continue;
        std::string p = std::string("/dev/input/") + e->d_name;
        bool have = false;
        for (auto &k : gKbds)
            have |= k.path == p;
        for (auto &l : gLeftKbds)
            have |= l == p;
        if (have)
            continue;
        int fd = open(p.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        const bool mouse = gDash && isMouse(fd); // a mouse only matters with the TV's dashboard on
        if (!isKeyboard(fd) && !mouse) {
            close(fd);
            continue;
        }
        if (gTvDesktop && isExternal(fd)) { // the desktop's, with the TV
            char name[64] = {};
            ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
            close(fd);
            fprintf(stderr, "[zero] keyboard %s (%s) left to the desktop\n", p.c_str(), name);
            gLeftKbds.push_back(p);
            continue;
        }
        if (gGrab)
            ioctl(fd, EVIOCGRAB, 1); // our keys don't also type into the console behind us
        char name[64] = {};
        ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
        fprintf(stderr, "[zero] %s %s (%s)\n", mouse && !isKeyboard(fd) ? "mouse" : mouse ? "keyboard and mouse" : "keyboard",
                p.c_str(), name);
        Kbd kb{fd, p, mouse};
        kb.zero = !strncmp(name, "tca8418", 7) && !isExternal(fd);
        gKbds.push_back(kb);
    }
    closedir(d);
}

struct KeyMap {
    uint16_t code;
    char lo, hi;
};
const KeyMap kPrint[] = {
    {KEY_1, '1', '!'}, {KEY_2, '2', '@'}, {KEY_3, '3', '#'}, {KEY_4, '4', '$'}, {KEY_5, '5', '%'}, {KEY_6, '6', '^'},
    {KEY_7, '7', '&'}, {KEY_8, '8', '*'}, {KEY_9, '9', '('}, {KEY_0, '0', ')'}, {KEY_MINUS, '-', '_'}, {KEY_EQUAL, '=', '+'},
    {KEY_Q, 'q', 'Q'}, {KEY_W, 'w', 'W'}, {KEY_E, 'e', 'E'}, {KEY_R, 'r', 'R'}, {KEY_T, 't', 'T'}, {KEY_Y, 'y', 'Y'},
    {KEY_U, 'u', 'U'}, {KEY_I, 'i', 'I'}, {KEY_O, 'o', 'O'}, {KEY_P, 'p', 'P'}, {KEY_LEFTBRACE, '[', '{'},
    {KEY_RIGHTBRACE, ']', '}'}, {KEY_A, 'a', 'A'}, {KEY_S, 's', 'S'}, {KEY_D, 'd', 'D'}, {KEY_F, 'f', 'F'},
    {KEY_G, 'g', 'G'}, {KEY_H, 'h', 'H'}, {KEY_J, 'j', 'J'}, {KEY_K, 'k', 'K'}, {KEY_L, 'l', 'L'},
    {KEY_SEMICOLON, ';', ':'}, {KEY_APOSTROPHE, '\'', '"'}, {KEY_GRAVE, '`', '~'}, {KEY_BACKSLASH, '\\', '|'},
    {KEY_Z, 'z', 'Z'}, {KEY_X, 'x', 'X'}, {KEY_C, 'c', 'C'}, {KEY_V, 'v', 'V'}, {KEY_B, 'b', 'B'}, {KEY_N, 'n', 'N'},
    {KEY_M, 'm', 'M'}, {KEY_COMMA, ',', '<'}, {KEY_DOT, '.', '>'}, {KEY_SLASH, '/', '?'}, {KEY_SPACE, ' ', ' '},
    {KEY_KPASTERISK, '*', '*'}, {KEY_KPPLUS, '+', '+'}, {KEY_KPMINUS, '-', '-'}, {KEY_KPSLASH, '/', '/'},
    {KEY_KPDOT, '.', '.'}, {KEY_KPEQUAL, '=', '='},
    {KEY_KP7, '7', '7'}, {KEY_KP8, '8', '8'}, {KEY_KP9, '9', '9'}, {KEY_KP4, '4', '4'}, {KEY_KP5, '5', '5'}, {KEY_KP6, '6', '6'},
    {KEY_KP1, '1', '1'}, {KEY_KP2, '2', '2'}, {KEY_KP3, '3', '3'}, {KEY_KP0, '0', '0'}, // a USB keyboard's number pad
};

// the Zero keyboard's sym layer (the blue legends): its driver sends these codes, not the PC punctuation keys. From
// M5Stack's own map (tca8418_keypad_m5stack_keymap.map). Codes 69 and up only ever come from the sym layer; the lower
// ones are ordinary PC keys too, so they read as symbols only while sym is down, tapped or locked.
struct SymMap {
    uint16_t code;
    char c;
};
const SymMap kSym[] = {
    {26, '!'}, {27, '@'}, {39, '#'}, {40, '$'}, {41, '%'}, {43, '^'}, {51, '&'}, {52, '*'}, {53, '('}, {55, '~'},
    {69, '`'}, {70, '_'}, {71, '-'}, {72, '+'}, {73, '='}, {74, '['}, {75, ']'}, {76, '{'}, {77, '}'}, {79, ';'},
    {80, ':'}, {81, '\''}, {82, '"'}, {83, '<'}, {85, '>'}, {86, '\\'}, {89, '|'}, {90, ','}, {91, '.'}, {92, '/'},
    {93, '?'},
};
char symChar(int code, bool symOn)
{
    for (const SymMap &m : kSym)
        if (m.code == code)
            return (code >= 69 || symOn) ? m.c : 0;
    return 0;
}

int gBright = 200;
hz::TeamPage *gTeam = nullptr; // the Chasqui team page, over the screens
hz::ReachPage *gReach = nullptr; // where your packets go, over the screens
hz::Tools *gTools = nullptr; // the Zero's own tools (QR, scan, flasher): they take the keys while one is open

// a key for the screens, unless one of the tools has it
void toApp(hx::App &app, uint32_t k)
{
    if (gTools && gTools->open()) { // an OK that was meant to wake or unlock the screen never answers a question on it
        if (!app.ready())
            return app.key(k);
        app.stayAwake();
        gTools->key(k);
    }
    else if (const bool ok = app.ready() && !app.asking(); // a question on the screen, the lock and a dark screen come first
             !(ok && gReach && gReach->isOpen() && gReach->key(k)) && !(ok && gTeam && gTeam->isOpen() && gTeam->key(k)))
        app.key(k);
}

void openTeam(hx::App &app)
{
    app.stayAwake();
    if (!app.team() || !app.team()->on())
        return app.toast("Not on a team: More > Messages > CHASQUI TEAM");
    gReach->close();
    gTeam->open();
}
void openReach(hx::App &app)
{
    app.stayAwake();
    gTeam->close();
    gReach->open();
}

// the character a key types, with shift and caps lock; 0 none
char typed(int code)
{
    for (const KeyMap &k : kPrint)
        if (k.code == code) {
            const char c = gShift ? k.hi : k.lo;
            if (gCaps && c >= 'a' && c <= 'z')
                return (char)(c - 32);
            if (gCaps && gShift && c >= 'A' && c <= 'Z')
                return (char)(c + 32);
            return c;
        }
    return 0;
}

// one key press (or auto-repeat) -> the screens
// the keys on the TV (ctrl+T): moving around its pages, and typing where a page has a box for it; nothing types on the
// Zero meanwhile
bool tvKey(int code)
{
    if (!gDash || !gDash->keysOn())
        return false;
    if (code == KEY_CAPSLOCK) {
        gCaps = !gCaps;
        return true;
    }
    if (!gAlt)
        if (const char c = code == KEY_BACKSPACE ? '\b' : typed(code); c && gDash->type(c))
            return true;
    using K = hz::Dashboard;
    switch (code) {
    case KEY_UP: gDash->key(K::K_UP); break;
    case KEY_DOWN: gDash->key(K::K_DOWN); break;
    case KEY_LEFT: gDash->key(K::K_LEFT); break;
    case KEY_RIGHT: gDash->key(K::K_RIGHT); break;
    case KEY_ENTER:
    case KEY_KPENTER:
    case KEY_SPACE: gDash->key(K::K_OK); break;
    case KEY_ESC:
    case KEY_BACKSPACE: gDash->key(K::K_BACK); break;
    case KEY_TAB: gDash->key(K::K_TAB); break;
    case KEY_PAGEUP: gDash->key(K::K_PGUP); break;
    case KEY_PAGEDOWN: gDash->key(K::K_PGDN); break;
    case KEY_DELETE: gDash->key(K::K_DEL); break;
    case KEY_HOME: gDash->key(K::K_HOME); break;
    case KEY_END: gDash->key(K::K_END); break;
    case KEY_F1: gDash->key(K::K_PAGE1); break;
    case KEY_F2: gDash->key(K::K_PAGE2); break;
    case KEY_1:
    case KEY_2:
        if (gAlt)
            gDash->key(code == KEY_1 ? K::K_PAGE1 : K::K_PAGE2);
        break;
    default: break;
    }
    return true;
}

// ctrl+L: if the TV's framebuffer changed size (another monitor, a new mode), Hoptics restarts through the TV switch
// to lay the dashboard out again; else the TV's mode is set again and both screens are drawn again from scratch
void refreshScreens(hx::App &app)
{
    if (tvSizeChanged() && gTools && gTools->askTv("hoptics")) {
        app.toast("The TV changed size: Hoptics restarts to fit it.");
        return;
    }
    tvModeset();
    if (gHdmi.fd >= 0 && gHdmi.mem)
        memset(gHdmi.mem, 0, gHdmi.len);
    if (gTvDisp) {
        lv_obj_invalidate(lv_display_get_screen_active(gTvDisp));
        lv_obj_invalidate(lv_display_get_layer_top(gTvDisp));
        lv_obj_invalidate(lv_display_get_layer_sys(gTvDisp));
    }
    if (lv_display_t *d = lv_display_get_default()) {
        lv_obj_invalidate(lv_display_get_screen_active(d));
        lv_obj_invalidate(lv_display_get_layer_top(d));
    }
    app.toast("Screens refreshed (ctrl+L).");
}

void onKey(hx::App &app, hz::ZeroModel &model, int code, bool zeroKbd = false)
{
    using namespace hx;
    // the Zero's sym layer, before anything reads the code as a PC key; while ctrl+T gives the keys to the
    // TV, only where the TV takes typing
    if (zeroKbd && !gCtrl && !gAlt && (!(gDash && gDash->keysOn()) || gDash->typing())) {
        const bool symOn = gSym || gSymOnce || gSymLock;
        gSymUsed |= gSym;
        if (const char c = symChar(code, symOn)) {
            gSymOnce = false;
            if (gDash && gDash->keysOn())
                return (void)gDash->type(c);
            return toApp(app, (uint32_t)(unsigned char)c);
        }
        gSymOnce = false; // a tap applies to the next key only, whatever it is
    }
    if (gCtrl && code == KEY_T && gDash) // the keyboards to the TV and back
        return gDash->setKeys(!gDash->keysOn());
    if (gCtrl && code == KEY_L) // refresh the screens: the TV's mode set again, everything drawn again
        return refreshScreens(app);
    if (!gCtrl && tvKey(code))
        return;
    if (gCtrl) {
        if (code == KEY_Q) {
            gQuit = 1;
            return;
        }
        if (code == KEY_A)
            return toApp(app, gShift ? K_ADVERT_FLOOD : K_ADVERT);
        if (code == KEY_P)
            return toApp(app, K_QUICK);
        if (code == KEY_G && gTeam && (!gTools || !gTools->open())) // the Chasqui team
            return gTeam->isOpen() ? gTeam->close() : openTeam(app);
        if (code == KEY_E && gReach && (!gTools || !gTools->open())) // Reach: where your packets go
            return gReach->isOpen() ? gReach->close() : openReach(app);
        if (gTools && !gTools->open()) {
            if (code == KEY_R)
                return gTools->showQr();
            if (code == KEY_S)
                return gTools->startScan();
            if (code == KEY_F)
                return gTools->startFlasher();
            if (code == KEY_W)
                return gTools->showWaterfall();
            if (code == KEY_U)
                return gTools->showUpdate();
            if (code == KEY_D)
                return gTools->showTv();
        }
    }
    if (gAlt && code >= KEY_1 && code <= KEY_6)
        return toApp(app, K_GOTO + (code - KEY_1));
    if (code >= KEY_F1 && code <= KEY_F6)
        return toApp(app, K_GOTO + (code - KEY_F1));
    switch (code) {
    case KEY_UP: return toApp(app, K_UP);
    case KEY_DOWN: return toApp(app, K_DOWN);
    case KEY_LEFT: return toApp(app, K_LEFT);
    case KEY_RIGHT: return toApp(app, K_RIGHT);
    case KEY_ENTER:
    case KEY_KPENTER: return toApp(app, K_ENTER);
    case KEY_ESC: return toApp(app, K_BACK);
    case KEY_BACKSPACE:
    case KEY_DELETE: return toApp(app, K_BKSP);
    case KEY_TAB: return toApp(app, K_TAB);
    case KEY_HOME: return toApp(app, K_HOME);
    case KEY_PAGEUP: for (int i = 0; i < 4; i++) toApp(app, K_UP); return;
    case KEY_PAGEDOWN: for (int i = 0; i < 4; i++) toApp(app, K_DOWN); return;
    case KEY_CAPSLOCK: gCaps = !gCaps; return;
    case KEY_BRIGHTNESSUP:
    case KEY_BRIGHTNESSDOWN:
        gBright = std::max(10, std::min(255, gBright + (code == KEY_BRIGHTNESSUP ? 25 : -25)));
        model.setBacklight((uint8_t)gBright);
        model.setUiPref("bright", gBright);
        return;
    default: break;
    }
    if (gCtrl || gAlt)
        return; // a shortcut that isn't one types nothing
    if (const char c = typed(code))
        toApp(app, (uint32_t)(unsigned char)c);
}

// a device went, or the kernel dropped some of its events: whatever it held down may never be let go
void letGo(bool mouse)
{
    gEsc.up();
    gShift = gCtrl = gAlt = gSym = gSymOnce = false;
    if (gTeam)
        gTeam->helpUp(); // its H can't be let go any more: ask, never send
    if (mouse && gDash)
        gDash->mouseCancel();
}

void readKeys(hx::App &app, hz::ZeroModel &model)
{
    for (size_t i = 0; i < gKbds.size();) {
        input_event ev[32];
        ssize_t n = read(gKbds[i].fd, ev, sizeof(ev));
        if (n < 0 && errno != EAGAIN && errno != EINTR) { // unplugged (a USB or Bluetooth keyboard)
            close(gKbds[i].fd);
            letGo(gKbds[i].mouse);
            gKbds.erase(gKbds.begin() + (long)i);
            continue;
        }
        for (ssize_t j = 0; n > 0 && j < n / (ssize_t)sizeof(input_event); j++) {
            const input_event &e = ev[j];
            if (e.type == EV_SYN && e.code == SYN_DROPPED)
                letGo(gKbds[i].mouse);
            if (gKbds[i].mouse && gDash) {
                // a move comes as X and Y events closed by a report: added up and moved once per report, so a
                // diagonal moves as one step (and is sped up as one)
                if (e.type == EV_REL && (e.code == REL_X || e.code == REL_Y) && e.value > -10000 && e.value < 10000) {
                    int &acc = e.code == REL_X ? gKbds[i].mdx : gKbds[i].mdy;
                    acc = std::max(-20000, std::min(20000, acc + e.value)); // a device that never ends its report
                    continue;
                }
                if (e.type == EV_SYN && e.code == SYN_REPORT && (gKbds[i].mdx || gKbds[i].mdy)) {
                    gDash->mouseMove(gKbds[i].mdx, gKbds[i].mdy);
                    gKbds[i].mdx = gKbds[i].mdy = 0;
                    continue;
                }
                if (e.type == EV_REL && e.code == REL_WHEEL && e.value > -100 && e.value < 100) {
                    gDash->mouseWheel(e.value);
                    continue;
                }
                if (e.type == EV_KEY && (e.code == BTN_LEFT || e.code == BTN_RIGHT)) {
                    if (e.code == BTN_LEFT && e.value != 2)
                        gDash->mouseButton(e.value == 1);
                    else if (e.code == BTN_RIGHT && e.value == 1)
                        gDash->key(hz::Dashboard::K_BACK); // right click: back, like ESC
                    continue;
                }
            }
            if (e.type != EV_KEY)
                continue;
            const bool down = e.value != 0;
            if (e.code != KEY_ESC && e.value == 1)
                gEsc.up(); // another key with it: not a hold
            else if (e.code == KEY_ESC)
                down ? gEsc.down(monoMs()) : gEsc.up();
            switch (e.code) {
            case KEY_LEFTSHIFT:
            case KEY_RIGHTSHIFT: gShift = down; continue;
            case KEY_LEFTCTRL:
            case KEY_RIGHTCTRL: gCtrl = down; continue;
            case KEY_LEFTALT:
            case KEY_RIGHTALT: gAlt = down; continue;
            case KEY_CD: // the Zero's sym key: a tap is for the next key, two quick taps lock it, a hold while it's down
                if (gKbds[i].zero && e.value != 2) {
                    if (down) {
                        gSym = true, gSymUsed = false;
                    } else {
                        gSym = false;
                        if (!gSymUsed) { // tapped, not held over a key
                            timespec ts;
                            clock_gettime(CLOCK_MONOTONIC, &ts);
                            const uint64_t now = (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
                            if (gSymLock)
                                gSymLock = gSymOnce = false; // a tap ends the lock
                            else if (gSymOnce && now - gSymTapAt < 500)
                                gSymLock = true, gSymOnce = false;
                            else
                                gSymOnce = true;
                            gSymTapAt = now;
                        }
                    }
                }
                continue;
            case KEY_DVD: // the Zero's Fn layer is done in its kernel keymap: this is only a marker
            case KEY_FN:
            case KEY_LEFTMETA:
            case KEY_RIGHTMETA: continue;
            default: break;
            }
            // the team page's H: how long it is held matters (NEED HELP at once after 1.5 s), so its press and its
            // release are told apart here
            if (e.code == KEY_H && gTeam && gTeam->isOpen()) {
                if (e.value == 0) {
                    gTeam->helpUp();
                    continue;
                }
                if (gTeam->wantsHelpKey() && !gCtrl && !gAlt && !gSym && !gSymOnce && !gSymLock && app.ready() && !app.asking() &&
                    !(gTools && gTools->open()) && !(gDash && gDash->keysOn())) {
                    if (e.value == 1)
                        app.stayAwake(), gTeam->helpDown(monoMs());
                    continue;
                }
            }
            if (e.value == 1 || e.value == 2) // press and auto-repeat
                onKey(app, model, e.code, gKbds[i].zero);
        }
        i++;
    }
}

void usage()
{
    fprintf(stderr, "usage: hoptics-zero [--radio NAME=tcp:IP:PORT|serial:/dev/ttyX]... [--fb /dev/fbN] [--size WxH]\n"
                    "                    [--rotate 0|90|180|270] [--data DIR] [--gps /dev/serial0|off]\n"
                    "                    [--app-port N [--app-lan]] [--hdmi auto|/dev/fbN [--hdmi-mirror]] [--no-log] [--no-map-download] [--no-grab]\n"
                    "                    [--sdr auto|on|off] [--sdr-freq MHz] [--sdr-gain dB] [--sdr-rate HZ]\n");
}
} // namespace

int main(int argc, char **argv)
{
    std::vector<std::pair<std::string, std::string>> radios;
    std::string fbDev, dataDir;
    int uiW = 0, uiH = 0, rot = -1, appPort = 0;
    bool appLan = false, packetLog = true, mapDownload = true;
    std::string gpsDev = "/dev/serial0", hdmiDev;
    bool hdmiMirror = false;
    hz::AlertsConfig alertsCfg;
    std::string fwDir = "/var/lib/hoptics-firmware";
    int sdrMode = 1; // 0 off, 1 auto (an RTL2832U stick on USB starts it), 2 on (always try: a stick with another USB id)
    double sdrFreq = 0, sdrGain = 40; // 0: the MeshCore radio's frequency
    int sdrRate = 1024000;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        const bool more = i + 1 < argc;
        if (a == "--radio" && more) {
            const std::string v = argv[++i];
            const size_t eq = v.find('=');
            if (eq == std::string::npos || eq == 0 || eq > 15) {
                usage();
                return 2;
            }
            radios.push_back({v.substr(0, eq), v.substr(eq + 1)});
        } else if (a == "--fb" && more) {
            fbDev = argv[++i];
        } else if (a == "--size" && more) {
            if (sscanf(argv[++i], "%dx%d", &uiW, &uiH) != 2 || uiW < 240 || uiH < 160 || uiW > 1280 || uiH > 800) {
                usage();
                return 2;
            }
        } else if (a == "--rotate" && more) {
            rot = atoi(argv[++i]);
            if (rot != 0 && rot != 90 && rot != 180 && rot != 270) {
                usage();
                return 2;
            }
        } else if (a == "--data" && more) {
            dataDir = argv[++i];
        } else if (a == "--hdmi" && more) {
            hdmiDev = argv[++i];
        } else if (a == "--hdmi-mirror") {
            hdmiMirror = true;
        } else if (a == "--gps" && more) {
            gpsDev = argv[++i];
        } else if (a == "--app-port" && more) {
            appPort = atoi(argv[++i]);
            if (appPort < 1 || appPort > 65535) {
                usage();
                return 2;
            }
        } else if (a == "--app-lan") {
            appLan = true;
        } else if (a == "--alerts") {
            alertsCfg.on = true;
        } else if (a == "--alerts-channel" && more) {
            alertsCfg.channel = argv[++i];
            if (alertsCfg.channel.size() < 2 || alertsCfg.channel.size() > 31) {
                usage();
                return 2;
            }
        } else if (a == "--alerts-at" && more) {
            if (sscanf(argv[++i], "%lf,%lf", &alertsCfg.lat, &alertsCfg.lon) != 2 || fabs(alertsCfg.lat) > 90 ||
                fabs(alertsCfg.lon) > 180) {
                usage();
                return 2;
            }
            alertsCfg.fixedPos = true;
        } else if (a == "--alerts-quake-km" && more) {
            alertsCfg.quakeKm = atoi(argv[++i]);
            if (alertsCfg.quakeKm < 1 || alertsCfg.quakeKm > 1000) {
                usage();
                return 2;
            }
        } else if (a == "--alerts-test") {
            alertsCfg.test = true;
        } else if (a == "--alerts-no-weather") {
            alertsCfg.weather = false;
        } else if (a == "--alerts-no-quakes") {
            alertsCfg.quakes = false;
        } else if (a == "--firmware-dir" && more) {
            fwDir = argv[++i];
        } else if (a == "--no-map-download") {
            mapDownload = false;
        } else if (a == "--no-log") {
            packetLog = false;
        } else if (a == "--no-grab") {
            gGrab = false;
        } else if (a == "--sdr" && more) {
            const std::string v = argv[++i];
            if (v != "auto" && v != "off" && v != "on") {
                usage();
                return 2;
            }
            sdrMode = v == "off" ? 0 : v == "auto" ? 1 : 2;
        } else if (a == "--sdr-freq" && more) {
            sdrFreq = atof(argv[++i]);
            if (!(sdrFreq >= 24 && sdrFreq <= 1766)) {
                usage();
                return 2;
            }
        } else if (a == "--sdr-gain" && more) {
            sdrGain = atof(argv[++i]);
            if (!(sdrGain >= 0 && sdrGain <= 50)) {
                usage();
                return 2;
            }
        } else if (a == "--sdr-rate" && more) {
            sdrRate = atoi(argv[++i]);
            if (sdrRate < 250000 || sdrRate > 2400000) {
                usage();
                return 2;
            }
        } else {
            usage();
            return 2;
        }
    }
    if (radios.empty())
        radios.push_back({"cap", "tcp:127.0.0.1:5000"});
    if (dataDir.empty()) {
        const char *e = getenv("HOPTICS_DATA_DIR");
        dataDir = e && *e ? e : "./hoptics-data";
    }
    if (fbDev.empty())
        fbDev = findLcd();
    const bool fileFb = fbDev.rfind("/dev/", 0) != 0;
    if (fileFb ? !fbOpenFile(fbDev, uiW ? uiW : 320, uiH ? uiH : 170) : !fbOpen(fbDev)) {
        fprintf(stderr, "[zero] can't open %s: %s\n", fbDev.c_str(), strerror(errno));
        return 1;
    }
    if (!fileFb) { // have the LCD show this framebuffer: the splash or the stock logo may not have
        fb_var_screeninfo v = gFb.v;
        v.activate = FB_ACTIVATE_NOW | FB_ACTIVATE_FORCE;
        if (ioctl(gFb.fd, FBIOPUT_VSCREENINFO, &v))
            fprintf(stderr, "[zero] LCD: can't set its mode: %s\n", strerror(errno));
    }
    // the UI is landscape; a panel that is portrait in memory gets turned
    const int rotation = rot >= 0 ? rot : (gFb.h > gFb.w ? 90 : 0);
    const bool turned = rotation == 90 || rotation == 270;
    const int panelW = turned ? gFb.h : gFb.w, panelH = turned ? gFb.w : gFb.h;
    gFb.uiW = uiW ? uiW : (panelW <= 400 ? panelW : 480);
    gFb.uiH = uiH ? uiH : (panelW <= 400 ? panelH : 270); // HDMI: a 480x270 layout, scaled up whole
    if (!place(gFb, rotation)) {
        fprintf(stderr, "[zero] %dx%d doesn't fit on %s (%dx%d)\n", gFb.uiW, gFb.uiH, fbDev.c_str(), gFb.w, gFb.h);
        return 1;
    }
    // the TV switch (ctrl+D) may have given the TV to the Pi desktop: then it, and the USB keyboards, are left alone
    gTvDesktop = !fileFb && (hz::storeApp() ? getenv("HOPTICS_TV_DESKTOP") != nullptr : hz::tvDesktop("/run/hoptics-tv/owner"));
    // ctrl+D gave the TV to Hoptics (the desktop is stopped): open it even when the settings have no --hdmi, or the
    // TV stays black (the settings a fresh install writes have none)
    if (!fileFb && !gTvDesktop && hdmiDev.empty() && !hz::storeApp() && hz::tvHoptics("/run/hoptics-tv/owner")) {
        fprintf(stderr, "[zero] TV: handed to Hoptics (ctrl+D), opening it\n");
        hdmiDev = "auto";
    }
    const bool tvAuto = hdmiDev == "auto" && !gTvDesktop;
    if (gTvDesktop && !hdmiDev.empty()) {
        fprintf(stderr, "[zero] TV: the Pi desktop has it (ctrl+D gives it to Hoptics)\n");
        hdmiDev.clear();
    }
    bool fbAtStart[4] = {}; // a TV plugged in later shows up as a framebuffer that wasn't here at the start
    for (int i = 0; i < 4; i++)
        fbAtStart[i] = access(("/dev/fb" + std::to_string(i)).c_str(), F_OK) == 0;
    // the mirror on a TV: the same screens, scaled up whole (6x on 1080p for the LCD's 320x170)
    if (!hdmiDev.empty()) {
        std::string dev = hdmiDev;
        if (dev.rfind("/dev/", 0) != 0 && dev != "auto") { // tests: a file, 1920x1080 unless HZ_TEST_TV says another size
            int tw = 1920, th = 1080;
            const char *e = getenv("HZ_TEST_TV");
            if (e && (sscanf(e, "%dx%d", &tw, &th) != 2 || tw < 640 || th < 360 || tw > 1920 || th > 1080))
                tw = 1920, th = 1080;
            if (!fbOpenFile(dev, tw, th, gHdmi))
                gHdmi.fd = -1;
        } else if (dev == "auto")
            for (int i = 0; i < 4 && dev == "auto"; i++) {
                const std::string p = "/dev/fb" + std::to_string(i);
                if (p != fbDev && fbOpen(p, gHdmi) && gHdmi.w >= 640) {
                    dev = p;
                } else if (gHdmi.fd >= 0) {
                    munmap(gHdmi.mem, gHdmi.len);
                    close(gHdmi.fd);
                    gHdmi.fd = -1;
                }
            }
        else if (!fbOpen(dev, gHdmi))
            gHdmi.fd = -1;
        if (gHdmi.fd >= 0) {
            int dw, dh; // the dashboard draws at the TV's own size (crisp), the mirror scales the Zero's screens up
            hz::Dashboard::sizeFor(gHdmi.w, gHdmi.h, dw, dh);
            gHdmi.uiW = hdmiMirror ? gFb.uiW : dw;
            gHdmi.uiH = hdmiMirror ? gFb.uiH : dh;
            if (place(gHdmi, 0)) {
                tvModeset(); // the desktop may have left HDMI at another mode
                memset(gHdmi.mem, 0, gHdmi.len);
                fprintf(stderr, "[zero] HDMI %s %dx%d x%d\n", dev.c_str(), gHdmi.w, gHdmi.h, gHdmi.scale);
            } else {
                gHdmi.fd = -1;
            }
        } else {
            fprintf(stderr, "[zero] no HDMI framebuffer found (%s)\n", hdmiDev.c_str());
        }
    }
    fprintf(stderr, "[zero] %s %dx%d %dbpp, UI %dx%d x%d, rotate %d\n", fbDev.c_str(), gFb.w, gFb.h, gFb.bpp, gFb.uiW,
            gFb.uiH, gFb.scale, gFb.rot);
    memset(gFb.mem, 0, gFb.len);

    signal(SIGINT, onSignal);
    signal(SIGTERM, onSignal);
    signal(SIGPIPE, SIG_IGN);
    if (!fileFb) {
        consoleGraphics(true);
        scanKeyboards();
    }

    hz::ZeroModel model(dataDir);
    for (auto &r : radios)
        model.addLink(r.first, r.second);
    model.setGps(gpsDev);
    model.setPacketLog(packetLog);
    if (appPort && !model.listenApp(appPort, appLan))
        fprintf(stderr, "[zero] can't open the app relay on port %d: %s\n", appPort, strerror(errno));
    gBright = model.uiPref("bright", 200);

    lv_init();
    lv_tick_set_cb(tickCb);
    lv_display_t *disp = lv_display_create(gFb.uiW, gFb.uiH);
    static uint16_t buf[480 * 40];
    lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flushCb);

    // the street map: tiles from DATA/tiles/<z>/<x>/<y>.png (offline, copied onto the card), cached in DATA/tiles-cache
    static std::string tileCache = dataDir + "/tiles-cache", tileSrc = dataDir + "/tiles";
    hoptics::TileMap::hostSetup(tileCache.c_str(), tileSrc.c_str());
    hoptics::TileMap::hostSetOnline(true);
    if (mapDownload && !fileFb) // tiles not copied onto the card come from OpenStreetMap over Wi-Fi (its tile policy: a named
                     // app, tiles kept and re-checked, never bulk-downloaded)
        hoptics::TileMap::hostSetDownload("HopticsZero/0.4 (MeshCore handheld; M5Stack Cardputer Zero; "
                                          "https://github.com/Languskhan/hoptics-mc)");

    hx::App app(model);
    model.setUi(&app);
    static hx::App *gScreens = &app;
    static const hx::App::Tool kTools[] = {
        {LV_SYMBOL_SHUFFLE " Reach: who hears you", "ctrl+E", [] { openReach(*gScreens); }},
        {LV_SYMBOL_WARNING " Chasqui team", "ctrl+G", [] { openTeam(*gScreens); }},
        {LV_SYMBOL_IMAGE " My contact QR", "ctrl+R", [] { gTools->showQr(); }},
        {LV_SYMBOL_EYE_OPEN " Scan a QR", "ctrl+S", [] { gTools->startScan(); }},
        {LV_SYMBOL_CHARGE " Waterfall (RTL-SDR)", "ctrl+W", [] { gTools->showWaterfall(); }},
        {LV_SYMBOL_USB " Flash a board", "ctrl+F", [] { gTools->startFlasher(); }},
        {LV_SYMBOL_VIDEO " TV or Pi desktop", "ctrl+D", [] { gTools->showTv(); }},
        {LV_SYMBOL_DOWNLOAD " Update Hoptics", "ctrl+U", [] { gTools->showUpdate(); }},
    };
    static std::vector<std::string> pictures = {"/boot/firmware/hoptics-wallpaper.png", dataDir + "/wallpaper.png"};
    app.ownPicture = [](std::vector<uint8_t> &px, int32_t &w, int32_t &h) { return hz::pictureFrom(pictures, px, w, h); };
    static const std::string splashDir = dataDir;
    if (!hz::storeApp()) // (the Store edition has no services, so no start-up splash to choose)
        app.onSplash = [](int pick) -> const char * {
        static uint16_t fit[hz::kSplashW * hz::kSplashH];
        const bool mine = pick >= hz::kPickMine;
        if (mine) {
            std::vector<uint8_t> px;
            int32_t w = 0, h = 0;
            if (!hz::pictureFrom({"/boot/firmware/hoptics-splash.png", splashDir + "/splash.png"}, px, w, h))
                return "No picture found: put hoptics-splash.png (up to 2560x1600) on the SD card's boot drive";
            hz::splashFit(px.data(), w, h, fit);
        }
        if (!hz::splashSave(splashDir, pick, mine ? fit : nullptr))
            return "Couldn't keep that: is the SD card full?";
        hz::writeRequest(splashDir + "/logo-request", "1"); // the power-on picture follows (hoptics-logo.path)
        return nullptr;
    };
    app.tools = kTools, app.nTools = (int)(sizeof(kTools) / sizeof(kTools[0]));
    app.begin();
    static hz::Tools tools(model, dataDir, fwDir, alertsCfg);
    gTools = &tools;

    // the Chasqui team page, and what the TV's shares with it
    static hz::TeamTrails trails;
    static hz::TeamPage team(model, app, trails);
    gTeam = &team;
    app.onTeamPage = [] { gReach->close(), gTeam->open(); };

    // Reach: where your packets go (ctrl+E, or a sent message's "Where it went")
    static hz::Reach reach(model);
    static hz::ReachPage reachPage(model, app, reach);
    gReach = &reachPage;
    if (const char *h = fileFb ? getenv("HZ_TEST_REACH") : nullptr) // tests on a PC: a stand-in for the server
        reach.helper = h;
    app.onReach = [](uint32_t id) {
        gTeam->close();
        if (!gReach->openChat(id))
            gScreens->toast("Reach only has the last 60 MeshCore messages sent since Hoptics started");
    };
    model.sentTap = [](const std::vector<uint8_t> &f, uint32_t id) { reach.onSent(f, id); };
    model.refusedTap = [] { reach.onRefused(); };
    model.traceTap = [](uint32_t tag, uint8_t flags, const uint8_t *path, size_t len, const int8_t *snrs, size_t n) {
        reach.onTrace(tag, flags, path, len, snrs, n);
    };

    // the TV: its own dashboard (a second LVGL display), or the same screens mirrored
    gMirror = hdmiMirror;
    static hz::Dashboard dash(model);
    bool dashOn = false;
    if (gHdmi.fd >= 0 && !hdmiMirror) {
        lv_display_t *tv = lv_display_create(gHdmi.uiW, gHdmi.uiH);
        gTvDisp = tv;
        static std::vector<uint16_t> tvBuf((size_t)gHdmi.uiW * 80);
        lv_display_set_buffers(tv, tvBuf.data(), nullptr, (uint32_t)(tvBuf.size() * 2), LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(tv, flushHdmiCb);
        static hx::App *gApp = &app;
        dash.unread = [](bool mt) {
            bool (*mtChat)(const hx::ConvKey &) = [](const hx::ConvKey &k) { return hz::ZeroModel::isMeshtastic(k); };
            bool (*mcChat)(const hx::ConvKey &) = [](const hx::ConvKey &k) { return !hz::ZeroModel::isMeshtastic(k); };
            const auto u = gApp->unreadWhere(mt ? mtChat : mcChat);
            return hz::Dashboard::Unread{u.dm + u.chan, u.from};
        };
        dash.openOnZero = [](const uint8_t key[6]) {
            gApp->showNode(key);
            gDash->setKeys(false); // the page is looked through on the Zero: the keys go with it, as for a chat
        };
        dash.chats = [](size_t max) {
            std::vector<hz::Dashboard::ChatItem> v;
            for (const auto &c : gApp->chatsWhere([](const hx::ConvKey &) { return true; }, max))
                v.push_back({c.key, c.title, c.unread, c.last, hz::ZeroModel::isMeshtastic(c.key)});
            return v;
        };
        dash.chatLines = [](const hx::ConvKey &k, size_t max, bool read, std::vector<hz::Dashboard::ChatLine> &out) {
            std::vector<hx::App::PeekLine> v;
            out.clear();
            if (!gApp->chatPeek(k, max, read, v))
                return false;
            for (auto &l : v)
                out.push_back({std::move(l.from), std::move(l.text), l.time, l.mine, std::move(l.state)});
            return true;
        };
        dash.sendChat = [](const hx::ConvKey &k, const std::string &t, std::string &err) { return gApp->chatSend(k, t.c_str(), err); };
        dash.replyOnZero = [](const hx::ConvKey &k) {
            gApp->showChat(k);
            gDash->setKeys(false); // typing happens on the Zero: the keys go with the chat
            gApp->toast("The chat is open here: type your reply.");
        };
        dash.chatOnZero = [](const uint8_t key[6]) {
            hx::ConvKey k;
            k.dm = true;
            memcpy(k.key, key, 6);
            gApp->showChat(k);
            gDash->setKeys(false); // typing happens on the Zero: the keys go with the chat
        };
        dash.keysChanged = [](bool on) {
            gApp->toast(on ? "Keys on the TV: arrows, OK, ESC, typing. ctrl+T gives them back." : "Keys back on the Zero.");
        };
        dash.app = &app;
        dash.trails = &trails;
        dash.reach = &reach;
        hz::setPalette(model.uiPref("theme", 0));
        dash.begin(tv, dataDir);
        gDash = &dash;
        dashOn = true;
        for (auto &k : gKbds) // opened before the TV was: a combo receiver's mouse half counts now
            k.mouse = k.mouse || isMouse(k.fd);
        if (!fileFb)
            scanKeyboards(); // a plain mouse was passed over before there was a TV for it: it works from the start
        lv_display_set_default(disp); // everything else still builds on the Zero's own screen
    }

    // every packet any radio heard: the TV, and a tick on the waterfall for MeshCore's
    static bool gDashOn = dashOn;
    model.packetTap = [](const hx::Packet &p, const char *via, const char *kind, const uint8_t *raw, size_t rawLen) {
        if (gDashOn)
            dash.onPacket(p, via, kind, raw, rawLen);
        if (gTools && strncmp(p.from, "MT ", 3) != 0)
            gTools->sdrMark();
        if (!p.viaNet) // (a Meshtastic packet has no raw bytes)
            reach.onHeard(raw, rawLen, p.snr4);
    };
    // the RTL-SDR waterfall: started when a stick is plugged in, stopped when it goes, retuned with the radio
    static hz::Sdr sdr;
    tools.setSdr(&sdr);
    sdr.onLine = [](const float *db, int n, float floor) {
        if (gDashOn)
            dash.sdrLine(db, n, floor);
        if (gTools)
            gTools->sdrLine(db, n, floor);
    };
    uint32_t sdrCheckAt = monoMs() + 3000, sdrRetryAt = 0;

    if (fileFb)
        fcntl(0, F_SETFL, fcntl(0, F_GETFL, 0) | O_NONBLOCK);
    uint32_t rescanAt = monoMs() + 5000;
    // the TV's mode set again 2 and 6 seconds in: a desktop that was just stopped may still have held HDMI when the
    // first try was made at start
    uint32_t tvModesetAt[2] = {monoMs() + 2000, monoMs() + 6000};
    // the home screen (the M5Stack launcher or Ground0) can still be drawing as Hoptics starts, or start later in the
    // boot and draw once before it's paused: the whole screen is drawn again a few times early on, so nothing it left
    // stays until something moves over it
    static const uint32_t kRepaint[] = {1000, 2000, 3000, 4500, 6000, 8000, 10000, 15000, 20000, 30000};
    const uint32_t startedAt = monoMs();
    size_t repaintNext = 0;
    if (const char *n = getenv("HOPTICS_NOTICE")) // the Store edition's launcher script: why the radio isn't on
        if (hz::storeApp() && *n)
            tools.showNotice(std::string(n).substr(0, 300).c_str());
    while (!gQuit && !tools.restart) {
        std::vector<pollfd> pf;
        std::vector<int> fds;
        model.pollFds(fds);
        tools.pollFds(fds);
        reach.pollFds(fds);
        sdr.pollFds(fds);
        for (int fd : fds)
            pf.push_back({fd, POLLIN, 0});
        for (auto &k : gKbds)
            pf.push_back({k.fd, POLLIN, 0});
        const uint32_t wait = lv_timer_handler();
        // dark, with no TV and nothing opened: nothing to draw, so it wakes for data and keys, and ten times a second
        const bool idle = !app.ready() && !gDashOn && !tools.open() && !team.isOpen() && !fileFb && !sdr.running();
        ::poll(pf.data(), pf.size(), idle ? 100 : (int)std::min<uint32_t>(wait, 15));
        const uint32_t ms = monoMs();
        if (repaintNext < sizeof(kRepaint) / sizeof(kRepaint[0]) && ms - startedAt >= kRepaint[repaintNext]) {
            ++repaintNext;
            lv_obj_invalidate(lv_display_get_screen_active(disp));
            lv_obj_invalidate(lv_display_get_layer_top(disp));
        }
        readKeys(app, model);
        if (gEsc.hint(monoMs()))
            app.toast("Keep holding ESC to close Hoptics");
        if (gEsc.close(monoMs()))
            gQuit = 1; // as ctrl+Q
        // tests on a PC: keys from stdin (1-6 tabs, u d l r arrows, f z x c the letters, e enter, b back, a advert, p snapshot; the TV: T keys
        // to the TV and back, x tab, < > page up and down, P its snapshot, @X,Y; points there, [ ] press and release, + - the wheel)
        if (fileFb)
            for (char c; read(0, &c, 1) == 1;) {
                using namespace hx;
                static bool asTyped = false; // after '~': the next one as typed, not as a test key ('{', '}': H down, up)
                if (!asTyped && gDash && gDash->keysOn() && strchr("udlrebxX<>", c)) {
                    using K = hz::Dashboard;
                    gDash->key(c == 'u' ? K::K_UP : c == 'd' ? K::K_DOWN : c == 'l' ? K::K_LEFT : c == 'r' ? K::K_RIGHT
                               : c == 'e' ? K::K_OK : c == 'b' ? K::K_BACK : c == '<' ? K::K_PGUP : c == '>' ? K::K_PGDN : c == 'X' ? K::K_DEL : K::K_TAB);
                    continue;
                }
                if (asTyped || c == '~') {
                    if (asTyped && gDash && gDash->keysOn()) gDash->type(c == '^' ? '\b' : c);
                    else if (asTyped && c == '{') gTeam->helpDown(monoMs());
                    else if (asTyped && c == '}') gTeam->helpUp();
                    else if (asTyped) toApp(app, (uint32_t)(unsigned char)c);
                    asTyped = !asTyped;
                    continue;
                }
                if (c == 'G') { gTeam->isOpen() ? gTeam->close() : gTeam->open(); continue; }
                if (c == 'E') { gReach->isOpen() ? gReach->close() : gReach->open(); continue; }
                if (c == 'T' && gDash) { gDash->setKeys(!gDash->keysOn()); continue; }
                if (c == '[' && gDash) { gDash->mouseButton(true); continue; }
                if (c == ']' && gDash) { gDash->mouseButton(false); continue; }
                if ((c == '+' || c == '-') && gDash) { gDash->mouseWheel(c == '+' ? 1 : -1); continue; }
                if (c == '@' && gDash) {
                    char num[16] = {};
                    int x = -1, y = -1;
                    for (size_t k = 0; k + 1 < sizeof(num) && read(0, &num[k], 1) == 1 && num[k] != ';'; k++) {}
                    if (sscanf(num, "%d,%d", &x, &y) == 2)
                        gDash->pointTo(x, y);
                    continue;
                }
                if (c == 'P' && gHdmi.fd >= 0) {
                    lv_refr_now(nullptr);
                    static int tvShot = 0;
                    const std::string o = hdmiDev + "." + std::to_string(tvShot++);
                    if (FILE *f = fopen(o.c_str(), "wb")) { fwrite(gHdmi.mem, 1, gHdmi.len, f); fclose(f); }
                    continue;
                }
                if (c >= '1' && c <= '6') toApp(app, K_GOTO + (uint32_t)(c - '1'));
                else if (c == 'u') toApp(app, K_UP);
                else if (c == 'd') toApp(app, K_DOWN);
                else if (c == 'l') toApp(app, K_LEFT);
                else if (c == 'r') toApp(app, K_RIGHT);
                else if (c == 'e') toApp(app, K_ENTER);
                else if (c == 'b') toApp(app, K_BACK);
                else if (c == 'y') toApp(app, K_TAB);
                else if (strchr("fzxc", c)) toApp(app, (uint32_t)c); // on the map: pan
                else if (c == 'a') toApp(app, K_ADVERT);
                else if (c == 'q') toApp(app, K_QUICK);
                else if (c == 'R') gTools->showQr();
                else if (c == 'F') gTools->startFlasher();
                else if (c == 'S') gTools->startScan();
                else if (c == 'W') gTools->showWaterfall();
                else if (c == 'U') gTools->showUpdate();
                else if (c == 'D') gTools->showTv();
                else if (c == 't') { for (const char *m = "hello from the Zero"; *m; m++) toApp(app, (uint32_t)*m); }
                else if (c == 'p') {
                    lv_refr_now(nullptr);
                    static int shot = 0;
                    const std::string o = fbDev + "." + std::to_string(shot++);
                    if (FILE *f = fopen(o.c_str(), "wb")) { fwrite(gFb.mem, 1, gFb.len, f); fclose(f); }
                }
            }
        model.poll(ms);
        tools.poll(ms);
        reach.poll(ms);
        sdr.poll();
        if (sdrMode && (int32_t)(ms - sdrCheckAt) > 0) {
            sdrCheckAt = ms + 3000;
            const float radioMHz = model.radio().freq;
            const double want = sdrFreq > 0 ? sdrFreq : radioMHz >= 24 && radioMHz <= 1766 ? radioMHz : 0;
            const bool stick = sdrMode == 2 || hz::Sdr::donglePresent();
            // say what changed, once: a silent waterfall should never leave anyone guessing
            static int said = -1;
            const int now = !stick ? 0 : want <= 0 ? 1 : 2;
            if (now != said) {
                said = now;
                fprintf(stderr, "[zero] sdr: %s\n", now == 0 ? "no RTL-SDR on USB" : now == 1 ? "RTL-SDR found, waiting for the radio's frequency" : "RTL-SDR found");
            }
            if (!stick) {
                if (sdr.running())
                    sdr.stop();
                sdr.status.clear();
            } else if (want > 0 && sdr.running() && fabs(sdr.center - want) > 0.0005) {
                sdr.start(want, sdrRate, sdrGain); // the radio moved: follow it
            } else if (want > 0 && !sdr.running() && (int32_t)(ms - sdrRetryAt) >= 0) {
                sdrRetryAt = ms + 15000; // stopped or never started: try again in a while, not every check
                if (sdr.start(want, sdrRate, sdrGain))
                    fprintf(stderr, "[zero] sdr: rtl_sdr at %.3f MHz, %d samples/s\n", want, sdrRate);
                else
                    fprintf(stderr, "[zero] sdr: %s\n", sdr.status.c_str());
            }
            if (gDashOn)
                dash.setSdr(sdr.running(), sdr.center, sdr.rate);
        }
        app.loop(ms);
        if (hz::setPalette(model.uiPref("theme", 0)) && dashOn) // the theme was changed on the Zero: the TV follows
            dash.themeChanged();
        app.setKeyNote(gSymLock ? "SYM LOCK" : gSym || gSymOnce ? "SYM" : gCaps ? "CAPS" : "");
        if (tools.busy())
            app.stayAwake(); // flashing, or the waterfall being watched
        if (app.team() && app.team()->on())
            trails.note(*app.team());
        team.tick(monoMs());
        reachPage.tick(monoMs());
        if (dashOn)
            dash.tick(ms);
        // once, after the TV settled: a TV whose EDID can't show the framebuffer gets a cropped dashboard. Tell how
        // to fix it (Hoptics can't change the boot settings itself)
        static uint32_t cropCheckAt = monoMs() + 8000;
        if (cropCheckAt && (int32_t)(ms - cropCheckAt) > 0) {
            cropCheckAt = 0;
            if (!fileFb && dashOn && tvCropped()) {
                fprintf(stderr, "[zero] TV: its EDID offers nothing as big as %dx%d, so the picture is cropped. Fix: "
                                "sudo hoptics-tv-mode 1080p, then reboot\n", gHdmi.w, gHdmi.h);
                if (!hz::storeApp()) // (the Store edition has no such command)
                    app.toast("TV cropped? Run sudo hoptics-tv-mode 1080p and reboot.");
            }
        }
        for (uint32_t &at : tvModesetAt)
            if (at && (int32_t)(ms - at) > 0) {
                at = 0;
                if (!fileFb && dashOn && !tvSizeChanged()) {
                    tvModeset();
                    lv_obj_invalidate(lv_display_get_screen_active(gTvDisp));
                    lv_obj_invalidate(lv_display_get_layer_sys(gTvDisp));
                }
            }
        if (!fileFb && (int32_t)(ms - rescanAt) > 0) { // a USB or Bluetooth keyboard plugged in later
            rescanAt = ms + 5000;
            scanKeyboards();
            // the TV's framebuffer changed size (another monitor or mode): restart through the switch to fit it
            static bool tvResized = false;
            if (!tvResized && tvSizeChanged()) {
                tvResized = true;
                fprintf(stderr, "[zero] the TV changed size: %s\n",
                        tools.askTv("hoptics") ? "restarting to fit it" : "can't ask the TV switch");
            }
            // a TV plugged in after the start (--hdmi auto): the switch restarts Hoptics, which then opens it
            static bool tvAsked = false;
            for (int i = 0; i < 4 && tvAuto && gHdmi.fd < 0 && !tvAsked; i++) {
                const std::string p = "/dev/fb" + std::to_string(i);
                if (!fbAtStart[i] && isTvFb(p)) {
                    tvAsked = true;
                    fprintf(stderr, "[zero] TV plugged in (%s): %s\n", p.c_str(),
                            tools.askTv("hoptics") ? "restarting to show the dashboard" : "can't ask the TV switch");
                }
            }
        }
    }
    fprintf(stderr, "[zero] stopping\n");
    app.flush();
    for (auto &k : gKbds) {
        if (gGrab)
            ioctl(k.fd, EVIOCGRAB, 0);
        close(k.fd);
    }
    if (gHdmi.fd >= 0 && !fileFb)
        memset(gHdmi.mem, 0, gHdmi.len);
    if (!fileFb) {
        memset(gFb.mem, 0, gFb.len);
        consoleGraphics(false);
    }
    return tools.restart ? 4 : 0; // 4: the Store edition's launcher script opens Hoptics again
}
