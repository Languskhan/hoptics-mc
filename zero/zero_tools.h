// Hoptics Zero: the Zero's own tools, as pop-up screens over the Hoptics screens on the LCD.
//   ctrl+R  my QR: this radio as a MeshCore contact QR code (the MeshCore app's "Scan QR" adds it)
//   ctrl+S  scan a QR with the camera: a MeshCore contact or channel, added only after you confirm
//   ctrl+F  field flasher: write a Hoptics build from the card to a board on USB, after you confirm
//   ctrl+W  waterfall: what an RTL-SDR on USB sees around the mesh frequency, packets MeshCore decodes ticked
//   ctrl+U  software update: asks the root helper (hoptics-update.service) to check for, or install, a newer
//           Hoptics Zero; this program only writes one word to its own folder and reads the helper's status
//   ctrl+D  the TV: asks the root TV switch (hoptics-tv.service) to give the TV on HDMI to the Pi desktop or back to
//           Hoptics, after you confirm. The switch restarts Hoptics, which then opens the TV or leaves it alone
// and the #alerts bot (off unless turned on): weather and earthquake alerts posted to a channel.
// Everything that comes in (QR text, helper output, file names) is treated as hostile. MIT licence.
#pragma once
#include "lvgl.h"
#include "zero_paths.h"
#include "zero_wf.h"
#include <cstdint>
#include <string>
#include <vector>

namespace hz
{
class ZeroModel;
class Sdr;

struct AlertsConfig {
    bool on = false;
    std::string channel = "#alerts";
    bool weather = true, quakes = true;
    double lat = 0, lon = 0; // 0,0: use the GPS fix
    bool fixedPos = false;
    int quakeKm = 150;
    bool test = false; // the first run posts one test alert (to check the setup), then runs as usual
    std::string helper = libDir() + "/alerts.py";
};

class Tools
{
  public:
    Tools(ZeroModel &m, std::string dataDir, std::string firmwareDir, AlertsConfig a)
        : model(m), dir(std::move(dataDir)), fwDir(std::move(firmwareDir)), alerts(std::move(a))
    {
    }
    bool open() const { return mode != NONE; }
    bool busy() const { return mode == FLASHING || mode == WATER || mode == QRTOOLS || mode == APP_ASK; } // the screen stays on
    // a key while a tool is open (true: it took the key). Keys: the hx::Key values and printable characters
    bool key(uint32_t k);
    void showQr();
    void startScan();
    void startFlasher();
    void showWaterfall();
    void showUpdate();
    void showTv();
    void showNotice(const char *text) { note("Before you start", text); } // the Store edition's launcher script has something to say
    bool restart = false; // the Store edition: close, and the launcher script opens Hoptics again (the TV)
    bool askTv(const char *word); // "desktop" or "hoptics" for the TV switch (a TV plugged in asks for "hoptics")
    void setSdr(const Sdr *s) { sdr = s; }
    void sdrLine(const float *db, int n, float floor); // a line from the RTL-SDR (drawn while the waterfall is open)
    void sdrMark() { mark = true; }                     // MeshCore decoded a packet
    void poll(uint32_t ms); // helpers' output, the alerts timer
    void pollFds(std::vector<int> &out) const;

  private:
    enum Mode { NONE, QR, SCAN, CONFIRM_ADD, FLASH_PICK, FLASH_CONFIRM, FLASHING, DONE, WATER, UPDATE, UPDATE_CONFIRM, TV, QRTOOLS_ASK, QRTOOLS, APP_ASK };
    struct Child {
        int pid = -1, fd = -1;
        std::string out;
        size_t cap = 4096;
    };
    void close();
    lv_obj_t *panel(const char *title);
    static lv_color_t accentFor(const char *title);
    void note(const char *title, const char *text); // a message box, any key closes it
    bool spawn(Child &c, const std::vector<std::string> &argv, size_t cap);
    bool reap(Child &c, int &status); // the child ended (its output is in c.out)
    void flashList();
    void runAlerts();
    void alertsResult(const std::string &out);
    void loadSeen();
    bool askUpdater(const char *word); // "check" or "install" for the root helper
    void drawUpdate();                 // the update panel from the helper's status
    std::string updStatus;             // the helper's status file as last read
    std::string updLatest;             // the newer version it found, if any
    uint32_t updReadAt = 0;
    const char *tvWant = nullptr; // what OK asks the TV switch for: "desktop" or "hoptics"
    uint32_t tvAskedAt = 0, nowMs = 0; // once asked, not again for a while: the switch restarts us
    void saveSeen();
    void askApp(); // a phone app at a new address wants the radio: the question, while nothing else is open
    uint32_t appIp = 0, appAskedAt = 0;

    ZeroModel &model;
    std::string dir, fwDir;
    AlertsConfig alerts;
    Mode mode = NONE;
    lv_obj_t *box = nullptr, *glass = nullptr, *body = nullptr; // backdrop, card, its text
    int gw = 0, gh = 0;                                          // the card's size
    Child scanChild, flashChild, alertChild;
    bool qrReady(const char *missing);  // the scan's two programs are here, or the helper is offered
    void drawQrTools();
    int64_t qrStampWas = 0;             // the helper's status before we asked: only a newer one is its answer
    uint32_t qrAskedAt = 0, qrReadAt = 0;
    int scanTries = 0; // pictures left to take in this scan
    bool scanShot(bool first);
    int scanStage = 0; // 1: the camera is taking the picture, 2: zbarimg is reading it
    std::string pendKind, pendName, pendHex;
    int pendType = 1;
    std::vector<std::string> fwFiles, ports;
    int fwSel = 0;
    uint32_t alertAt = 0, alertFrom = 0, lastPost = 0;
    bool alertSaid = false;
    std::vector<uint32_t> postTimes;
    std::vector<std::string> seen;
    const Sdr *sdr = nullptr;
    Waterfall wf;
    bool mark = false;
};

} // namespace hz
