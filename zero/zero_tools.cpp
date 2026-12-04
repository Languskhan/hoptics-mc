// Hoptics Zero: QR codes, the field flasher and the #alerts bot. MIT licence, see LICENSE.
#include "zero_tools.h"
#include "hx_link.h"
#include "hx_ui.h"
#include "zero_model.h"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace hz
{

namespace
{
const lv_color_t BG = lv_color_hex(0x0A0F14), CARD = lv_color_hex(0x131B24), LINE = lv_color_hex(0x243141),
                 TEXT = lv_color_hex(0xE6EDF3), MUTED = lv_color_hex(0x8695A5), CYAN = lv_color_hex(0x22D3EE);

int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

bool fromHex(const std::string &h, uint8_t *out, size_t n)
{
    if (h.size() != n * 2)
        return false;
    for (size_t i = 0; i < n; i++) {
        const int a = hexv(h[2 * i]), b = hexv(h[2 * i + 1]);
        if (a < 0 || b < 0)
            return false;
        out[i] = (uint8_t)(a * 16 + b);
    }
    return true;
}

std::string urlDecode(const std::string &s)
{
    std::string o;
    for (size_t i = 0; i < s.size() && o.size() < 64; i++) {
        if (s[i] == '+') {
            o += ' ';
        } else if (s[i] == '%' && i + 2 < s.size() && hexv(s[i + 1]) >= 0 && hexv(s[i + 2]) >= 0) {
            o += (char)(hexv(s[i + 1]) * 16 + hexv(s[i + 2]));
            i += 2;
        } else {
            o += s[i];
        }
    }
    return o;
}

std::string urlEncode(const char *s)
{
    std::string o;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~') {
            o += (char)*p;
        } else if (*p == ' ') {
            o += '+';
        } else {
            char b[4];
            snprintf(b, sizeof(b), "%%%02X", *p);
            o += b;
        }
    }
    return o;
}

// printable, short: what a QR or a helper may put on the screen
std::string clean(const std::string &s, size_t max)
{
    char out[256];
    safeText(out, std::min(sizeof(out), max + 1), (const uint8_t *)s.data(), s.size());
    return out;
}
} // namespace

// ---- parsing (public for tests) ----
bool Tools::parseMeshcoreUri(const std::string &uri, std::string &kind, std::string &name, std::string &hex, int &type)
{
    if (uri.size() > 400)
        return false;
    std::string u = uri;
    while (!u.empty() && (u.back() == '\n' || u.back() == '\r' || u.back() == ' '))
        u.pop_back();
    const char *c = "meshcore://contact/add?", *ch = "meshcore://channel/add?";
    std::string q;
    if (u.rfind(c, 0) == 0)
        kind = "contact", q = u.substr(strlen(c));
    else if (u.rfind(ch, 0) == 0)
        kind = "channel", q = u.substr(strlen(ch));
    else
        return false;
    name.clear();
    hex.clear();
    type = 1;
    size_t i = 0;
    while (i <= q.size()) {
        size_t e = q.find('&', i);
        if (e == std::string::npos)
            e = q.size();
        const std::string kv = q.substr(i, e - i);
        const size_t eq = kv.find('=');
        if (eq != std::string::npos) {
            const std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
            if (k == "name")
                name = clean(urlDecode(v), 31);
            else if (k == "public_key" || k == "secret")
                hex = v;
            else if (k == "type")
                type = v.size() == 1 && v[0] >= '1' && v[0] <= '4' ? v[0] - '0' : 0;
        }
        i = e + 1;
    }
    uint8_t tmp[32];
    if (kind == "contact")
        return !name.empty() && type >= 1 && fromHex(hex, tmp, 32);
    return !name.empty() && fromHex(hex, tmp, 16);
}

bool Tools::alertLine(const std::string &line, std::string &id, std::string &text)
{
    // "ALERT<TAB>id<TAB>text" from alerts.py; anything else is ignored
    if (line.rfind("ALERT\t", 0) != 0)
        return false;
    const size_t t2 = line.find('\t', 6);
    if (t2 == std::string::npos || t2 - 6 == 0 || t2 - 6 > 200)
        return false;
    id = clean(line.substr(6, t2 - 6), 200);
    text = clean(line.substr(t2 + 1), 130);
    return !id.empty() && text.size() >= 5;
}

// ---- screens ----
lv_obj_t *Tools::panel(const char *title)
{
    close();
    box = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(box, BG, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *t = lv_label_create(box);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(t, CYAN, 0);
    lv_label_set_text(t, title);
    lv_obj_set_pos(t, 8, 4);
    body = lv_label_create(box);
    lv_obj_set_style_text_font(body, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(body, TEXT, 0);
    lv_obj_set_width(body, LV_PCT(96));
    lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(body, 8, 26);
    lv_label_set_text(body, "");
    return box;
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
    box = body = nullptr;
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
    lv_obj_t *qr = lv_qrcode_create(box);
    lv_qrcode_set_size(qr, 132);
    lv_qrcode_set_dark_color(qr, lv_color_black());
    lv_qrcode_set_light_color(qr, lv_color_white());
    lv_qrcode_update(qr, uri.data(), (uint32_t)uri.size());
    lv_obj_set_style_border_color(qr, lv_color_white(), 0);
    lv_obj_set_style_border_width(qr, 4, 0);
    lv_obj_align(qr, LV_ALIGN_RIGHT_MID, -10, 8);
    lv_obj_set_width(body, 150);
    lv_label_set_text_fmt(body, "%s\n\nScan with the MeshCore app (Add contact, Scan QR) to add this radio.\n\nany key: close",
                          model.nodeName());
    mode = QR;
}

bool Tools::spawn(Child &c, const std::vector<std::string> &argv, size_t cap)
{
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK) != 0)
        return false;
    std::vector<char *> a;
    for (auto &s : argv)
        a.push_back(const_cast<char *>(s.c_str()));
    a.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    posix_spawn_file_actions_adddup2(&fa, p[1], 2);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    char *envp[] = {const_cast<char *>("PATH=/usr/local/bin:/usr/bin:/bin"), const_cast<char *>("LC_ALL=C.UTF-8"), nullptr};
    pid_t pid;
    const int rc = posix_spawnp(&pid, a[0], &fa, nullptr, a.data(), envp);
    posix_spawn_file_actions_destroy(&fa);
    ::close(p[1]);
    if (rc != 0) {
        ::close(p[0]);
        return false;
    }
    c.pid = pid;
    c.fd = p[0];
    c.out.clear();
    c.cap = cap;
    return true;
}

bool Tools::reap(Child &c, int &status)
{
    if (c.pid < 0)
        return false;
    char b[1024];
    for (ssize_t n; c.fd >= 0 && (n = read(c.fd, b, sizeof(b))) > 0;)
        if (c.out.size() < c.cap)
            c.out.append(b, (size_t)std::min<size_t>(n, c.cap - c.out.size()));
        else if (c.cap > 65536) // the flasher: keep only the newest output
            c.out = c.out.substr(c.out.size() / 2) + std::string(b, (size_t)n);
    if (waitpid(c.pid, &status, WNOHANG) != c.pid)
        return false;
    for (ssize_t n; c.fd >= 0 && (n = read(c.fd, b, sizeof(b))) > 0;)
        if (c.out.size() < c.cap)
            c.out.append(b, (size_t)std::min<size_t>(n, c.cap - c.out.size()));
    if (c.fd >= 0)
        ::close(c.fd);
    c.fd = -1;
    c.pid = -1;
    return true;
}

void Tools::pollFds(std::vector<int> &out) const
{
    for (const Child *c : {&scanChild, &flashChild, &alertChild})
        if (c->fd >= 0)
            out.push_back(c->fd);
}

// ---- QR scan: the camera takes one still, zbarimg reads the code ----
void Tools::startScan()
{
    if (scanStage)
        return;
    panel("Scan a QR code");
    lv_label_set_text(body, "Hold the MeshCore QR code in front of the camera...\n\nESC: cancel");
    const std::string img = dir + "/qr-scan.jpg";
    unlink(img.c_str());
    // one shell-free pipeline: rpicam-still writes the picture, then zbarimg reads it (see poll)
    if (!spawn(scanChild, {"rpicam-still", "-n", "-t", "1500", "--width", "1280", "--height", "960", "-o", img}, 4096))
        return scanStage = 0, note("Scan a QR code", "The camera program (rpicam-still) isn't installed.\nsudo apt install rpicam-apps zbar-tools");
    scanStage = 1;
    mode = SCAN;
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
        lv_label_set_text_fmt(body, "No builds on the card yet. Copy Hoptics .factory.bin files to\n%s\n(from the Hoptics "
                                    "download page)\n\nany key: close",
                              fwDir.c_str());
        mode = DONE;
        return;
    }
    fwSel = std::min(fwSel, (int)fwFiles.size() - 1);
    mode = FLASH_PICK;
    key(0); // draw the list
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
        if (k)
            close();
        return true;
    case SCAN:
        if (back) {
            if (scanChild.pid > 0)
                kill(scanChild.pid, SIGTERM);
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
void Tools::poll(uint32_t ms)
{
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
    // #alerts: every 5 minutes, when turned on
    if (alerts.on) {
        if (alertChild.pid >= 0 && reap(alertChild, st))
            alertsResult(alertChild.out);
        if (alertChild.pid < 0 && (alertAt == 0 || (int32_t)(ms - alertAt) > 300000)) {
            alertAt = ms | 1;
            runAlerts();
        }
    }
}

void Tools::runAlerts()
{
    double lat = alerts.lat, lon = alerts.lon;
    int32_t la, lo;
    if (!alerts.fixedPos) {
        if (!model.gpsFix(la, lo))
            return; // no position yet: next time
        lat = la / 1e6, lon = lo / 1e6;
    }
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
    if (ch < 0)
        fprintf(stderr, "[zero] alerts: join %s first (Chats, join a #hashtag channel)\n", alerts.channel.c_str());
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
