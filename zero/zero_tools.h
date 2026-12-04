// Hoptics Zero: the Zero's own tools, as pop-up screens over the Hoptics screens on the LCD.
//   ctrl+R  my QR: this radio as a MeshCore contact QR code (the MeshCore app's "Scan QR" adds it)
//   ctrl+S  scan a QR with the camera: a MeshCore contact or channel, added only after you confirm
//   ctrl+F  field flasher: write a Hoptics build from the card to a board on USB, after you confirm
// and the #alerts bot (off unless turned on): weather and earthquake alerts posted to a channel.
// Everything that comes in (QR text, helper output, file names) is treated as hostile. MIT licence.
#pragma once
#include "lvgl.h"
#include <cstdint>
#include <string>
#include <vector>

namespace hz
{
class ZeroModel;

struct AlertsConfig {
    bool on = false;
    std::string channel = "#alerts";
    bool weather = true, quakes = true;
    double lat = 0, lon = 0; // 0,0: use the GPS fix
    bool fixedPos = false;
    int quakeKm = 150;
    std::string helper = "/usr/local/lib/hoptics-zero/alerts.py";
};

class Tools
{
  public:
    Tools(ZeroModel &m, std::string dataDir, std::string firmwareDir, AlertsConfig a)
        : model(m), dir(std::move(dataDir)), fwDir(std::move(firmwareDir)), alerts(std::move(a))
    {
    }
    bool open() const { return mode != NONE; }
    // a key while a tool is open (true: it took the key). Keys: the hx::Key values and printable characters
    bool key(uint32_t k);
    void showQr();
    void startScan();
    void startFlasher();
    void poll(uint32_t ms); // helpers' output, the alerts timer
    void pollFds(std::vector<int> &out) const;

    // for tests
    static bool parseMeshcoreUri(const std::string &uri, std::string &kind, std::string &name, std::string &hex, int &type);
    static bool alertLine(const std::string &line, std::string &id, std::string &text);

  private:
    enum Mode { NONE, QR, SCAN, CONFIRM_ADD, FLASH_PICK, FLASH_CONFIRM, FLASHING, DONE };
    struct Child {
        int pid = -1, fd = -1;
        std::string out;
        size_t cap = 4096;
    };
    void close();
    lv_obj_t *panel(const char *title);
    void note(const char *title, const char *text); // a message box, any key closes it
    bool spawn(Child &c, const std::vector<std::string> &argv, size_t cap);
    bool reap(Child &c, int &status); // the child ended (its output is in c.out)
    void flashList();
    void runAlerts();
    void alertsResult(const std::string &out);
    void loadSeen();
    void saveSeen();

    ZeroModel &model;
    std::string dir, fwDir;
    AlertsConfig alerts;
    Mode mode = NONE;
    lv_obj_t *box = nullptr, *body = nullptr;
    Child scanChild, flashChild, alertChild;
    int scanStage = 0; // 1: the camera is taking the picture, 2: zbarimg is reading it
    std::string pendKind, pendName, pendHex;
    int pendType = 1;
    std::vector<std::string> fwFiles, ports;
    int fwSel = 0;
    uint32_t alertAt = 0, lastPost = 0;
    std::vector<uint32_t> postTimes;
    std::vector<std::string> seen;
};

} // namespace hz
