// Hoptics Zero: the HDMI dashboard. A second screen on a TV: live packet traffic, history charts, the most-heard
// nodes, the repeaters you hear through, and every radio link, built from what the radios hear and from the
// packet log (the last 24 hours are read back at start). View only: the Zero's own screen stays the controls.
// MIT licence, see LICENSE.
#pragma once
#include "hx_model.h"
#include "lvgl.h"
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace hz
{
class ZeroModel;

class Dashboard
{
  public:
    explicit Dashboard(ZeroModel &m) : model(m) {}
    // the size to draw at on a w x h screen: the screen's own size (crisp), up to 1920x1080
    static void sizeFor(int w, int h, int &dw, int &dh);
    void begin(lv_display_t *disp, const std::string &dataDir); // builds the screen on that display, at its size
    void onPacket(const hx::Packet &p, const char *via);          // every packet any radio heard
    void tick(uint32_t ms);                                        // refreshes the screen about once a second
    // for tests: one packet-log line (our own JSON), as read back at start
    bool logLine(const char *line, size_t n, uint32_t since);

  private:
    struct Node {
        std::string name, via;
        uint32_t count = 0, last = 0;
        int bestSnr4 = -128;
    };
    struct Row {
        uint32_t t;
        std::string type, from, via;
        int hops, rssi, snr4;
    };
    void add(uint32_t t, const std::string &type, const std::string &from, const std::string &via, int hops, int rssi,
             int snr4, const std::string &lastHop, bool live);
    void render();
    lv_obj_t *card(lv_obj_t *parent, int x, int y, int w, int h, const char *title, lv_color_t accent);
    int px(int v) const { return v * H / 540; } // layout units (a 960x540 design) to pixels
    int W = 960, H = 540;
    std::vector<uint8_t> bgPixels; // the aurora background, made once
    lv_image_dsc_t bgImg{};

    ZeroModel &model;
    lv_display_t *disp = nullptr;
    const lv_font_t *fSmall = nullptr, *fBody = nullptr, *fHead = nullptr, *fValue = nullptr;
    lv_obj_t *scr = nullptr, *hdrRight = nullptr, *hdrLinks = nullptr;
    lv_obj_t *tileVal[5] = {}, *tileSub[5] = {};
    lv_obj_t *chartRate = nullptr, *chartNoise = nullptr;
    lv_chart_series_t *serMc = nullptr, *serMt = nullptr, *serNoise = nullptr;
    lv_obj_t *nodesBox = nullptr, *recentBox = nullptr, *hopsBox = nullptr, *noiseNote = nullptr;
    std::vector<lv_obj_t *> nodeRows, recentRows, hopRows;

    std::map<uint32_t, std::pair<uint32_t, uint32_t>> perMin; // minute -> (MeshCore, Meshtastic), the last hour
    uint32_t hourCount[24] = {}, hourAdv[24] = {}, hourMsg[24] = {}; // the last 24 hours, by absolute hour (t / 3600)
    uint32_t hourIdx[24] = {};
    std::map<std::string, Node> nodes;           // by name (adverts, Meshtastic senders)
    std::map<std::string, uint32_t> lastHops;     // the repeater a flood packet reached us through, by hash
    std::deque<Row> recent;
    uint32_t renderAt = 0;
    bool dirty = true;
};

} // namespace hz
