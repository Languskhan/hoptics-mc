// Hoptics Zero: QR codes, the field flasher and the #alerts bot. MIT licence, see LICENSE.
#include "zero_tools.h"
#include "zero_theme.h"
#include "hx_link.h"
#include "hx_ui.h"
#include "hx_sdr.h"
#include "zero_child.h"
#include "zero_model.h"
#include "zero_text.h"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace hz
{

namespace
{
const lv_color_t &BG = pal.bg, &CARD = pal.card, &LINE = pal.line, &TEXT = pal.text, &MUTED = pal.muted,
                 &CYAN = pal.cyan, &GREEN = pal.green, &RED = pal.red, &AMBER = pal.amber;

} // namespace

// ---- screens ----
// a pop-up: the screen behind is dimmed and a glass card holds the tool, like the rest of Hoptics. The accent says
// how it went: green done, red failed, amber the flasher, cyan everything else.
lv_color_t Tools::accentFor(const char *title)
{
    if (!strcmp(title, "Added") || !strcmp(title, "Flashed"))
        return GREEN;
    if (!strncmp(title, "Not ", 4) || strstr(title, "failed"))
        return RED;
    if (strstr(title, "lash")) // Field flasher, Flash this board?, Flashing...
        return AMBER;
    return CYAN;
}

lv_obj_t *Tools::panel(const char *title)
{
    close();
    const lv_color_t acc = accentFor(title);
    box = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(box, BG, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_80, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    glass = lv_obj_create(box);
    lv_obj_remove_style_all(glass);
    lv_obj_set_style_bg_color(glass, CARD, 0);
    lv_obj_set_style_bg_grad_color(glass, BG, 0);
    lv_obj_set_style_bg_grad_dir(glass, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(glass, 245, 0); // a hint of the screen behind, text still sharp
    lv_obj_set_style_radius(glass, 10, 0);
    lv_obj_set_style_border_color(glass, acc, 0);
    lv_obj_set_style_border_opa(glass, LV_OPA_60, 0);
    lv_obj_set_style_border_width(glass, 1, 0);
    lv_obj_set_style_clip_corner(glass, true, 0);
    lv_obj_remove_flag(glass, LV_OBJ_FLAG_SCROLLABLE);
    lv_display_t *d = lv_obj_get_display(box);
    gw = lv_display_get_horizontal_resolution(d) - 12; // sizes from the display: the layout isn't run yet
    gh = lv_display_get_vertical_resolution(d) - 12;
    lv_obj_set_size(glass, gw, gh);
    lv_obj_center(glass);
    lv_obj_t *stripe = lv_obj_create(glass); // the accent along the top, as on the dashboard's cards
    lv_obj_remove_style_all(stripe);
    lv_obj_set_size(stripe, LV_PCT(100), 3);
    lv_obj_set_style_bg_color(stripe, acc, 0);
    lv_obj_set_style_bg_opa(stripe, LV_OPA_80, 0);
    lv_obj_t *t = lv_label_create(glass);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(t, acc, 0);
    lv_label_set_text(t, title);
    lv_obj_set_pos(t, 10, 8);
    lv_obj_t *rule = lv_obj_create(glass);
    lv_obj_remove_style_all(rule);
    lv_obj_set_size(rule, LV_PCT(100), 1);
    lv_obj_set_style_bg_color(rule, LINE, 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    lv_obj_set_pos(rule, 0, 28);
    body = lv_label_create(glass);
    lv_obj_set_style_text_font(body, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(body, TEXT, 0);
    lv_obj_set_width(body, gw - 20);
    lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(body, 10, 36);
    lv_label_set_text(body, "");
    return glass;
}

void Tools::note(const char *title, const char *text)
{
    panel(title);
    lv_label_set_text_fmt(body, "%s\n\nany key: close", text);
    mode = DONE;
}

void Tools::close()
{
    if (box)
        lv_obj_delete(box);
    box = glass = body = nullptr;
    wf.forget();
    mode = NONE;
}

void Tools::showQr()
{
    uint8_t pub[32];
    model.pubKey(pub);
    char hex[65];
    for (int i = 0; i < 32; i++)
        snprintf(hex + 2 * i, 3, "%02x", pub[i]);
    const std::string uri = std::string("meshcore://contact/add?name=") + urlEncode(model.nodeName()) + "&public_key=" + hex +
                            "&type=1";
    panel("My contact QR");
    lv_obj_t *qr = lv_qrcode_create(glass);
    const int qs = std::min(132, gh - 46); // under the title, with its white border
    lv_qrcode_set_size(qr, qs);
    lv_qrcode_set_dark_color(qr, lv_color_black());
    lv_qrcode_set_light_color(qr, lv_color_white());
    lv_qrcode_update(qr, uri.data(), (uint32_t)uri.size());
    lv_obj_set_style_border_color(qr, lv_color_white(), 0);
    lv_obj_set_style_border_width(qr, 4, 0);
    lv_obj_set_style_radius(qr, 4, 0);
    lv_obj_align(qr, LV_ALIGN_BOTTOM_RIGHT, -12, -10);
    lv_obj_set_width(body, gw - qs - 40);
    lv_label_set_text_fmt(body, "%s\n\nScan with the MeshCore app (Add contact, Scan QR) to add this radio.\n\nany key: close",
                          model.nodeName());
    mode = QR;
}

// ---- the waterfall, full screen on the Zero ----
void Tools::showWaterfall()
{
    if (!sdr || !sdr->running()) {
        note("Waterfall", sdr && !sdr->status.empty()
                              ? sdr->status.c_str()
                              : "Plug an RTL-SDR into USB (through a hub with the Meshtastic radio). It starts by itself "
                                "within a few seconds.");
        return;
    }
    char t[48];
    snprintf(t, sizeof(t), "Waterfall %.3f MHz", sdr->center);
    panel(t);
    lv_obj_set_style_text_font(body, &lv_font_montserrat_12, 0);
    lv_label_set_text_fmt(body, "%d kHz wide   ticks: MeshCore decoded a packet", sdr->rate / 1000);
    lv_obj_set_pos(body, 10, gh - 20);
    wf.create(glass, gw - 2, gh - 56);
    lv_obj_set_pos(wf.obj(), 1, 31);
    mode = WATER;
}

void Tools::sdrLine(const float *db, int n, float floor)
{
    if (mode != WATER)
        return;
    wf.line(db, n, floor, mark ? 0x22D3EE : 0);
    mark = false;
}

bool Tools::spawn(Child &c, const std::vector<std::string> &argv, size_t cap)
{
    if (!childStart(argv, c.pid, c.fd))
        return false;
    c.out.clear();
    c.cap = cap;
    return true;
}

bool Tools::reap(Child &c, int &status) { return childReap(c.pid, c.fd, c.out, c.cap, status, &c == &flashChild); }

void Tools::pollFds(std::vector<int> &out) const
{
    for (const Child *c : {&scanChild, &flashChild, &alertChild})
        if (c->fd >= 0)
            out.push_back(c->fd);
}

// ---- the QR scan's programs, put in by the root helper when they're missing (ctrl+U's update doesn't bring them) ----
namespace
{
std::string statusField(const std::string &s, const char *key); // below, with the updater
const char *const kQrStatus = "/var/lib/hoptics-update/tools-status"; // written by the helper (root), read here

bool onPath(const char *prog)
{
    const char *p = getenv("PATH");
    std::string all = p && *p ? p : "/usr/local/bin:/usr/bin:/bin";
    all += ':';
    for (size_t at = 0, e; (e = all.find(':', at)) != std::string::npos; at = e + 1)
        if (e > at && access((all.substr(at, e - at) + "/" + prog).c_str(), X_OK) == 0)
            return true;
    return false;
}

int64_t stampOf(const char *path) // when the file was last replaced, 0 without one
{
    struct stat st;
    return lstat(path, &st) == 0 && S_ISREG(st.st_mode) ? (int64_t)st.st_mtim.tv_sec * 1000000000 + st.st_mtim.tv_nsec : 0;
}
} // namespace

bool Tools::qrReady(const char *missing)
{
    if (onPath("rpicam-still") && onPath("zbarimg"))
        return true;
    if (access((libDir() + "/hoptics-update.sh").c_str(), X_OK) != 0) {
        note("Scan a QR code", missing);
        return false;
    }
    panel("Set up the QR scan?");
    lv_label_set_text(body, "Scanning needs two small helpers that aren't on this Zero yet: rpicam-apps (the camera) and zbar-tools (reads the "
                            "code).\n\nOK: install them (needs internet)\nESC: not now");
    mode = QRTOOLS_ASK;
    return false;
}

void Tools::drawQrTools()
{
    std::string s;
    if (stampOf(kQrStatus) != qrStampWas) {
        const int fd = ::open(kQrStatus, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        char b[512];
        const ssize_t n = fd >= 0 ? ::read(fd, b, sizeof(b) - 1) : -1;
        if (fd >= 0)
            ::close(fd);
        if (n > 0)
            s.assign(b, (size_t)n);
    }
    const std::string st = statusField(s, "state");
    if (st == "done") {
        if (onPath("rpicam-still") && onPath("zbarimg"))
            return startScan(); // straight on to what was asked for
        return note("Scan a QR code", "They were installed, but can't be found. Restart the Zero, then try again.");
    }
    if (st == "error")
        return note("Scan a QR code", (statusField(s, "msg") + "\nBy hand: sudo apt install rpicam-apps zbar-tools").c_str());
    if (st.empty() && (int32_t)(nowMs - qrAskedAt) > 180000) // (an update under way goes first)
        return note("Scan a QR code", "The installer isn't answering.\nBy hand: sudo apt install rpicam-apps zbar-tools");
}

// ---- QR scan: the camera takes one still, zbarimg reads the code ----
void Tools::startScan()
{
    if (scanStage || !qrReady("It needs two more programs.\nsudo apt install rpicam-apps zbar-tools"))
        return;
    panel("Scan a QR code");
    lv_label_set_text(body, "Hold the MeshCore QR code in front of the camera, about 2 inches (5 cm) away...\n\nESC: cancel");
    scanTries = 12;
    mode = SCAN;
    if (!scanShot(true))
        note("Scan a QR code", "The camera program (rpicam-still) isn't installed.\nsudo apt install rpicam-apps zbar-tools");
}

// one picture; the next ones need less time to settle on the light
bool Tools::scanShot(bool first)
{
    const std::string img = dir + "/qr-scan.jpg";
    unlink(img.c_str());
    // one shell-free pipeline: rpicam-still writes the picture, then zbarimg reads it (see poll)
    if (!spawn(scanChild, {"rpicam-still", "-n", "-t", first ? "1500" : "700", "--width", "1280", "--height", "960", "-o", img}, 4096))
        return false;
    scanTries--;
    scanStage = 1;
    return true;
}

// ---- field flasher ----
void Tools::flashList()
{
    fwFiles.clear();
    if (DIR *d = opendir(fwDir.c_str())) {
        for (dirent *e; (e = readdir(d)) && fwFiles.size() < 50;) {
            const std::string n = e->d_name;
            if (n[0] == '.' || n.size() < 13 || n.size() > 120 || n.find('/') != std::string::npos ||
                n.compare(n.size() - 12, 12, ".factory.bin") != 0)
                continue;
            fwFiles.push_back(n);
        }
        closedir(d);
    }
    std::sort(fwFiles.begin(), fwFiles.end());
    ports.clear();
    const std::vector<std::string> busy = model.serialPorts();
    if (DIR *d = opendir("/dev")) {
        for (dirent *e; (e = readdir(d));) {
            const std::string n = e->d_name;
            if (n.rfind("ttyACM", 0) != 0 && n.rfind("ttyUSB", 0) != 0)
                continue;
            const std::string p = "/dev/" + n;
            if (std::find(busy.begin(), busy.end(), p) == busy.end()) // never a radio Hoptics is using
                ports.push_back(p);
        }
        closedir(d);
    }
    std::sort(ports.begin(), ports.end());
}

void Tools::startFlasher()
{
    flashList();
    panel("Field flasher");
    if (fwFiles.empty()) {
        lv_label_set_text_fmt(body, "No builds here yet. Copy the factory.bin files\nfrom the Hoptics download page to\n%s\n\nany key: close",
                              fwDir.c_str());
        mode = DONE;
        return;
    }
    fwSel = std::min(fwSel, (int)fwFiles.size() - 1);
    mode = FLASH_PICK;
    key(0); // draw the list
}

// ---- software update: a root helper does all of it (download over HTTPS, the checksum, the installer); this
// program, which runs as an unprivileged user, only asks it by writing one word to a file in its own folder ----
namespace
{
const char *const kUpdStatus = "/var/lib/hoptics-update/status"; // written by the helper (root), read here
// one "key=value" line of the status, or "" (the status is hostile input too: printable characters only, short)
std::string statusField(const std::string &s, const char *key)
{
    const std::string k = std::string(key) + "=";
    size_t p = 0;
    while (p < s.size()) {
        size_t e = s.find('\n', p);
        if (e == std::string::npos)
            e = s.size();
        if (s.compare(p, k.size(), k) == 0) {
            std::string v = s.substr(p + k.size(), std::min<size_t>(e - p - k.size(), 120));
            for (char &c : v)
                if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7e)
                    c = '?';
            return v;
        }
        p = e + 1;
    }
    return "";
}
} // namespace

bool Tools::askUpdater(const char *word) { return writeRequest(dir + "/update-request", word); }

void Tools::drawUpdate()
{
    if (!body)
        return;
    updStatus.clear();
    const int fd = ::open(kUpdStatus, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd >= 0) {
        char b[512];
        const ssize_t n = ::read(fd, b, sizeof(b) - 1);
        ::close(fd);
        if (n > 0)
            updStatus.assign(b, (size_t)n);
    }
    const std::string st = statusField(updStatus, "state"), latest = statusField(updStatus, "latest"),
                      msg = statusField(updStatus, "msg");
    updLatest = st == "available" ? latest : "";
    std::string t = "This Zero runs " HZ_VERSION ".\n\n";
    if (access((libDir() + "/hoptics-update.sh").c_str(), X_OK) != 0)
        t += "Updates from here need the updater: run the installer once more\n(sudo ./install.sh from the newest download).";
    else if (st == "checking")
        t += "Checking for a newer Hoptics Zero...";
    else if (st == "available")
        t += "Hoptics Zero " + latest + " is available.\n\nI: install it   C: check again";
    else if (st == "current")
        t += "Up to date (newest is " + latest + ").\n\nC: check again";
    else if (st == "installing")
        t += "Installing " + latest + "... Hoptics restarts by itself when it's done. Don't turn the Zero off.";
    else if (st == "done")
        t += "Installed " + statusField(updStatus, "current") + ".\n\nC: check again";
    else if (st == "error")
        t += "Not updated: " + msg + "\n\nC: try again";
    else
        t += "C: check for a newer Hoptics Zero (needs Wi-Fi).";
    t += "\nESC: close";
    lv_label_set_text(body, t.c_str());
}

void Tools::showUpdate()
{
    if (storeApp())
        return note("Software update", "This Zero runs " HZ_VERSION ".\n\nUpdates come from the Store: open it from the home "
                                       "screen.");
    panel("Software update");
    mode = UPDATE;
    drawUpdate();
}

// ---- the TV: a root helper (hoptics-tv) starts or stops the Pi desktop and restarts us; we only ask, in one word ----
namespace
{
const char *const kTvOwner = "/run/hoptics-tv/owner"; // written by the helper (root), read here
} // namespace

bool Tools::askTv(const char *word)
{
    if (tvAskedAt && (int32_t)(nowMs - tvAskedAt) < 20000) // already asked: the switch is on its way (it restarts us)
        return true;
    if (storeApp()) { // no helper: the launcher script reads the choice when it opens Hoptics again
        if (!writeRequest(dir + "/tv", word))
            return false;
        restart = true;
        return true;
    }
    if (!writeRequest(dir + "/tv-request", word))
        return false;
    tvAskedAt = nowMs | 1;
    return true;
}

void Tools::showTv()
{
    if (storeApp()) {
        if (getenv("HOPTICS_TV_DESKTOP"))
            return note("TV", "The Pi desktop has the TV. To use it for Hoptics, run this in a terminal, then open Hoptics "
                              "again and press ctrl+D:\nsudo systemctl stop lightdm");
        panel("TV");
        mode = TV;
        tvWant = getenv("HOPTICS_TV_ON") ? "off" : "hoptics";
        return lv_label_set_text(body, getenv("HOPTICS_TV_ON")
                                           ? "The Hoptics dashboard shows on a TV.\n\nOK: turn it off   ESC: cancel"
                                           : "Show the Hoptics dashboard on a TV?\n\nOK: turn it on   ESC: cancel");
    }
    if (access((libDir() + "/hoptics-tv.sh").c_str(), X_OK) != 0)
        return note("TV", "The TV switch needs the newest installer: run sudo ./install.sh from the newest download "
                          "once more.");
    if (access("/usr/sbin/lightdm", X_OK) != 0)
        return note("TV", "There's no Pi desktop on this Zero, so the TV stays with Hoptics.");
    panel("TV");
    mode = TV;
    if (tvDesktop(kTvOwner)) {
        tvWant = "hoptics";
        lv_label_set_text(body, "The Pi desktop has the TV.\n\nOK: give it to Hoptics. The desktop closes, with "
                                "anything open in it.\nESC: cancel");
    } else {
        tvWant = "desktop";
        lv_label_set_text(body, "Hoptics has the TV.\n\nOK: give it to the Pi desktop, with your USB keyboard. The "
                                "Zero's own keys stay here: ctrl+D brings it back.\nESC: cancel");
    }
}

// ---- keys ----
bool Tools::key(uint32_t k)
{
    using namespace hx;
    if (mode == NONE)
        return false;
    const bool back = k == K_BACK || k == 0x1B;
    const bool ok = k == K_ENTER || k == '\r' || k == '\n';
    switch (mode) {
    case QR:
    case DONE:
    case WATER:
        if (k)
            close();
        return true;
    case UPDATE:
        if (back)
            return close(), true;
        if ((k == 'c' || k == 'C') && statusField(updStatus, "state") != "installing") {
            if (!askUpdater("check"))
                return note("Software update", "Couldn't ask the updater (is the data folder writable?)."), true;
            lv_label_set_text(body, "Checking for a newer Hoptics Zero...\n\nESC: close");
        } else if ((k == 'i' || k == 'I') && !updLatest.empty()) {
            panel("Install this update?");
            lv_label_set_text_fmt(body, "Hoptics Zero %s replaces %s. The radio's identity, contacts, channels and settings "
                                        "stay. Hoptics restarts by itself.\n\nOK: install   ESC: not now",
                                  updLatest.c_str(), HZ_VERSION);
            mode = UPDATE_CONFIRM;
        }
        return true;
    case TV:
        if (back)
            return close(), true;
        if (ok && tvWant) {
            if (!askTv(tvWant))
                return note("TV", "Couldn't ask the TV switch (is the data folder writable?)."), true;
            note("TV", "Switching... Hoptics restarts by itself in a few seconds.");
        }
        return true;
    case UPDATE_CONFIRM:
        if (ok) {
            if (!askUpdater("install"))
                return note("Software update", "Couldn't ask the updater (is the data folder writable?)."), true;
            panel("Software update");
            mode = UPDATE;
            lv_label_set_text(body, "Starting the update...\n\nESC: close");
        } else if (back) {
            showUpdate();
        }
        return true;
    case QRTOOLS_ASK:
        if (ok) {
            qrStampWas = stampOf(kQrStatus);
            if (!askUpdater("tools"))
                return note("Scan a QR code", "Couldn't ask the installer (is the data folder writable?)."), true;
            qrAskedAt = nowMs;
            panel("Setting up the QR scan");
            lv_label_set_text(body, "Getting the camera and QR helpers. This can take a few minutes. The scan opens by itself when they're in."
                                    "\n\nESC: carry on in the background");
            mode = QRTOOLS;
        } else if (back) {
            close();
        }
        return true;
    case QRTOOLS:
        if (back)
            close();
        return true;
    case SCAN:
        if (back) {
            if (scanChild.pid > 0)
                kill(scanChild.pid, SIGTERM);
            close();
        }
        return true;
    case APP_ASK:
        if (nowMs - appAskedAt < 1500) // it came up while you were typing: that key wasn't an answer
            return true;
        if (ok || back) {
            model.appAnswer(appIp, ok);
            close();
        }
        return true;
    case CONFIRM_ADD:
        if (ok) {
            uint8_t kb[32];
            bool done = false;
            if (pendKind == "contact" && fromHex(pendHex, kb, 32))
                done = model.addContactKey(kb, pendName.c_str(), (uint8_t)pendType);
            else if (pendKind == "channel" && fromHex(pendHex, kb, 16))
                done = model.addChannelKey(pendName.c_str(), kb) >= 0;
            note(done ? "Added" : "Not added",
                 done ? (pendKind == "contact" ? "The contact is in Nodes." : "The channel is in Chats.")
                      : "The radio isn't ready, or every channel slot is taken.");
        } else if (back) {
            close();
        }
        return true;
    case FLASH_PICK: {
        if (back)
            return close(), true;
        if (k == K_UP && fwSel > 0)
            fwSel--;
        if (k == K_DOWN && fwSel + 1 < (int)fwFiles.size())
            fwSel++;
        if (ok) {
            flashList(); // the board may have been plugged in since
            if (ports.empty())
                return note("Field flasher", "No board found on USB. Plug it in (data cable), then try again."), true;
            panel("Flash this board?");
            lv_label_set_text_fmt(body, "%s\n\nto the board on %s%s\n\nEverything on that board is replaced.\nOK: flash   ESC: cancel",
                                  fwFiles[fwSel].c_str(), ports[0].c_str(), ports.size() > 1 ? " (the first of several)" : "");
            mode = FLASH_CONFIRM;
            return true;
        }
        std::string t;
        const int from = std::max(0, std::min(fwSel - 3, (int)fwFiles.size() - 7));
        for (int i = from; i < (int)fwFiles.size() && i < from + 7; i++)
            t += (i == fwSel ? "> " : "   ") + fwFiles[i] + "\n";
        t += "\nup/down: pick   OK: next   ESC: close";
        lv_label_set_text(body, t.c_str());
        return true;
    }
    case FLASH_CONFIRM:
        if (back)
            return close(), true;
        if (ok) {
            const std::string file = fwDir + "/" + fwFiles[fwSel];
            if (!spawn(flashChild, {"esptool", "--port", ports[0], "--baud", "460800", "write_flash", "0x0", file}, 1 << 20) &&
                !spawn(flashChild,
                       {"esptool.py", "--port", ports[0], "--baud", "460800", "write_flash", "0x0", file}, 1 << 20))
                return note("Field flasher", "esptool isn't installed.\nsudo apt install esptool"), true;
            panel("Flashing...");
            lv_label_set_text(body, "Starting esptool...\nDon't unplug the board.");
            mode = FLASHING;
        }
        return true;
    case FLASHING:
        return true; // no stopping half-way: a half-written board doesn't start
    default:
        return true;
    }
}

// ---- background work ----
void Tools::askApp()
{
    const uint32_t ip = model.appAsking();
    if (mode == APP_ASK && ip != appIp)
        close(); // it ran out, or another one is asking
    if (!ip || mode != NONE)
        return;
    appIp = ip, appAskedAt = nowMs;
    panel("Let a phone app in?");
    lv_label_set_text_fmt(body, "A MeshCore app at %s wants to use this radio: read messages, send as you and change "
                                "settings. Allow it only if that's your phone.\n\nOK: allow   ESC: no",
                          AppGate::text(ip).c_str());
    mode = APP_ASK;
}

void Tools::poll(uint32_t ms)
{
    nowMs = ms;
    askApp();
    int st = 0;
    if (scanStage == 1 && reap(scanChild, st)) {
        scanStage = 0;
        const std::string img = dir + "/qr-scan.jpg";
        if (mode != SCAN) {
            unlink(img.c_str());
        } else if (!(WIFEXITED(st) && WEXITSTATUS(st) == 0)) {
            unlink(img.c_str());
            note("Scan a QR code", "The camera didn't take a picture. Is the camera connected and turned on?");
        } else if (!spawn(scanChild, {"zbarimg", "--raw", "-q", img}, 2048)) {
            unlink(img.c_str());
            note("Scan a QR code", "zbarimg isn't installed.\nsudo apt install zbar-tools");
        } else {
            scanStage = 2;
        }
    }
    if (scanStage == 2 && reap(scanChild, st)) {
        scanStage = 0;
        unlink((dir + "/qr-scan.jpg").c_str());
        std::string kind, name, hex;
        int type = 1;
        if (mode == SCAN) {
            if (parseMeshcoreUri(scanChild.out, kind, name, hex, type)) {
                pendKind = kind, pendName = name, pendHex = hex, pendType = type;
                panel(kind == "contact" ? "Add this contact?" : "Join this channel?");
                static const char *types[] = {"", "Companion", "Repeater", "Room server", "Sensor"};
                lv_label_set_text_fmt(body, "%s\n%s%s%.12s...\n\nOK: add   ESC: cancel", name.c_str(),
                                      kind == "contact" ? types[type] : "Channel", kind == "contact" ? "  key " : "  secret ",
                                      hex.c_str());
                mode = CONFIRM_ADD;
            } else if (scanChild.out.empty() && scanTries > 0 && scanShot(false)) {
                lv_label_set_text(body, "Still looking. Move the code slowly nearer and further, and tilt it if it shines...\n\nESC: cancel");
            } else {
                note("Scan a QR code", scanChild.out.empty() ? "No QR code found in the picture. Try again closer, in good light."
                                                             : "That QR code isn't a MeshCore contact or channel.");
            }
        }
    }
    if (flashChild.pid >= 0) {
        const bool ended = reap(flashChild, st);
        if (mode == FLASHING && body) { // esptool's newest progress line
            std::string o = flashChild.out;
            for (char &c : o)
                if (c == '\r')
                    c = '\n';
            while (!o.empty() && o.back() == '\n')
                o.pop_back();
            const size_t nl = o.rfind('\n');
            const std::string last = clean(nl == std::string::npos ? o : o.substr(nl + 1), 90);
            if (!ended)
                lv_label_set_text_fmt(body, "%s\n\nDon't unplug the board.", last.c_str());
        }
        if (ended)
            note(WIFEXITED(st) && WEXITSTATUS(st) == 0 ? "Flashed" : "Flash failed",
                 WIFEXITED(st) && WEXITSTATUS(st) == 0
                     ? "Done. The board restarts with the new build."
                     : "esptool stopped. Hold BOOT while plugging the board in, then try again.");
    }
    // the update panel follows the helper's status, once a second
    if (mode == UPDATE && (int32_t)(ms - updReadAt) > 1000) {
        updReadAt = ms;
        drawUpdate();
    }
    if (mode == QRTOOLS && (int32_t)(ms - qrReadAt) > 1000) {
        qrReadAt = ms;
        drawQrTools();
    }
    // #alerts: every 5 minutes, when turned on
    if (alerts.on) {
        if (alertChild.pid >= 0 && reap(alertChild, st))
            alertsResult(alertChild.out);
        if (alertChild.pid < 0 && (alertAt == 0 || (int32_t)(ms - alertAt) > 300000))
            runAlerts();
    }
}

void Tools::runAlerts()
{
    if (!alertFrom)
        alertFrom = nowMs | 1;
    if (model.channelByName(alerts.channel.c_str()) < 0) { // the radio's channels aren't read yet, or it isn't joined
        if (!alertSaid && (int32_t)(nowMs - alertFrom) > 60000) {
            alertSaid = true;
            fprintf(stderr, "[zero] alerts: join %s first (Chats, join a #hashtag channel)\n", alerts.channel.c_str());
        }
        return; // it starts as soon as the channel is there
    }
    double lat = alerts.lat, lon = alerts.lon;
    int32_t la, lo;
    if (!alerts.fixedPos) {
        if (!model.gpsFix(la, lo))
            return; // no position yet: it starts with the first one
        lat = la / 1e6, lon = lo / 1e6;
    }
    alertAt = nowMs | 1;
    if (seen.empty())
        loadSeen();
    char a[32], b[32], k[16];
    snprintf(a, sizeof(a), "%.4f", lat);
    snprintf(b, sizeof(b), "%.4f", lon);
    snprintf(k, sizeof(k), "%d", alerts.quakeKm);
    std::vector<std::string> argv = {"python3", "-I", alerts.helper, "--lat", a, "--lon", b, "--quake-km", k};
    if (!alerts.weather)
        argv.push_back("--no-weather");
    if (!alerts.quakes)
        argv.push_back("--no-quakes");
    if (alerts.test) {
        argv.push_back("--test");
        alerts.test = false; // once per start
    }
    spawn(alertChild, argv, 32768);
}

void Tools::alertsResult(const std::string &out)
{
    const int ch = model.channelByName(alerts.channel.c_str());
    const uint32_t now = (uint32_t)time(nullptr);
    postTimes.erase(std::remove_if(postTimes.begin(), postTimes.end(), [now](uint32_t t) { return t + 3600 < now; }),
                    postTimes.end());
    size_t i = 0;
    int posted = 0;
    while (i < out.size()) {
        size_t e = out.find('\n', i);
        if (e == std::string::npos)
            e = out.size();
        std::string id, text;
        if (alertLine(out.substr(i, e - i), id, text) && std::find(seen.begin(), seen.end(), id) == seen.end()) {
            // polite on a shared mesh: one post per run, at most 6 an hour; the rest wait for the next run
            if (ch < 0 || posted >= 1 || postTimes.size() >= 6)
                break;
            hx::ConvKey to;
            to.channel = (uint8_t)ch;
            if (model.sendText(to, text.c_str())) {
                posted++;
                postTimes.push_back(now);
                seen.push_back(id);
                if (seen.size() > 500)
                    seen.erase(seen.begin());
                saveSeen();
                fprintf(stderr, "[zero] alerts: posted to %s: %s\n", alerts.channel.c_str(), text.c_str());
            }
        }
        i = e + 1;
    }
}

void Tools::loadSeen()
{
    std::string d;
    if (!model.loadData("alerts_seen.txt", d))
        return;
    size_t i = 0;
    while (i < d.size() && seen.size() < 500) {
        size_t e = d.find('\n', i);
        if (e == std::string::npos)
            e = d.size();
        if (e > i)
            seen.push_back(d.substr(i, std::min<size_t>(e - i, 200)));
        i = e + 1;
    }
}

void Tools::saveSeen()
{
    std::string d;
    for (auto &s : seen)
        d += s + "\n";
    model.saveData("alerts_seen.txt", d);
}

} // namespace hz
