// Hoptics Zero: the HDMI dashboard. A second screen on a TV, drawn at the TV's own resolution in the Hoptics Glass
// look. MeshCore alone: one wide MeshCore layout. A Meshtastic radio connected: two sections side by side, MeshCore
// (cyan) and Meshtastic (green), each with its own numbers, chart and lists; it switches by itself. Filled from what
// the radios hear and from the packet log (the last 24 hours are read back at start). View only: the Zero's own
// screen stays the controls. MIT licence, see LICENSE.
#pragma once
#include "hx_model.h"
#include "zero_wf.h"
#include "lvgl.h"
#include <array>
#include <deque>
#include <functional>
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
    // unread messages for the notices, per protocol (set by main from the Zero's own chats)
    struct Unread {
        unsigned n = 0;
        std::string from; // the chat with the newest one
    };
    std::function<Unread(bool meshtastic)> unread;
    // the RTL-SDR: while one runs, a waterfall takes the place of the noise panel (and, side by side with Meshtastic,
    // of MeshCore's charts); packets MeshCore decodes are ticked on it
    void setSdr(bool on, double centerMHz, int rate);
    void sdrLine(const float *db, int n, float floor);
    // the size to draw at on a w x h screen: the screen's own size (crisp), up to 1920x1080, 16:9
    static void sizeFor(int w, int h, int &dw, int &dh);
    void begin(lv_display_t *disp, const std::string &dataDir); // builds the screen on that display, at its size
    void onPacket(const hx::Packet &p, const char *via, const char *kind); // every packet any radio heard
    void tick(uint32_t ms);                                        // refreshes the screen about once a second
    bool logLine(const char *line, size_t n, uint32_t since);     // for tests: one packet-log line, as read back

  private:
    struct Node {
        std::string name;
        uint32_t count = 0, last = 0, first = 0;
        int bestSnr4 = -128;
    };
    struct Row {
        uint32_t t;
        std::string type, from;
        int rssi;
    };
    struct Tile {
        lv_obj_t *val = nullptr, *sub = nullptr;
    };
    struct Rows {
        std::vector<lv_obj_t *> r;
    };
    // the widgets of one layout (built again when the layout changes)
    struct Ui {
        bool split = false;
        Tile mcPackets, mcNodes, mcNoise, mcSignal, mcAir, mcContacts;
        Tile mtPackets, mtNodes, mtUtil, mtNoise, mtBattery, mtRelay;
        lv_obj_t *mcRate = nullptr, *mtRate = nullptr, *noiseChart = nullptr, *noiseNote = nullptr;
        lv_chart_series_t *serMc = nullptr, *serMt = nullptr, *serNoise = nullptr;
        Rows mcMost, mcHops, mcLive, mtMost, mtLive, mtTypes;
        // each section's notices (MC, MT): unread messages, nodes new this hour, a radio that dropped out
        lv_obj_t *mail[2] = {}, *fresh[2] = {}, *down[2] = {};
        lv_obj_t *wfNote = nullptr; // the waterfall's last decoded packet
    };
    enum { MC = 0, MT = 1 };

    void build(bool split);
    void add(uint32_t t, const std::string &type, const std::string &from, int rssi, int snr4, const std::string &lastHop,
             bool live);
    void render();
    void fillMc(uint32_t now);
    void fillMt(uint32_t now);
    void fillList(Rows &rows, const std::vector<std::string> &lines, const std::vector<lv_color_t> &colors);
    std::string systemLine();
    lv_obj_t *card(lv_obj_t *parent, int x, int y, int w, int h, const char *title, lv_color_t accent);
    Tile tile(lv_obj_t *parent, int x, int y, int w, int h, const char *title, lv_color_t accent, lv_color_t valColor);
    Rows list(lv_obj_t *parent, int x, int y, int w, int h, const char *title, lv_color_t accent, int rows);
    lv_obj_t *chart(lv_obj_t *card, int w, int h, lv_chart_type_t type);
    lv_obj_t *pill(lv_obj_t *parent, lv_color_t c);
    void section(int x, int y, int w, const char *title, lv_color_t c, int pr);
    void notices(uint32_t now);
    int px(int v) const { return v * H / 540; } // layout units (a 960x540 design) to pixels
    uint32_t sum24(const std::array<uint32_t, 24> &a, uint32_t hour) const;

    ZeroModel &model;
    lv_display_t *disp = nullptr;
    int W = 960, H = 540;
    const lv_font_t *fSmall = nullptr, *fBody = nullptr, *fList = nullptr, *fHead = nullptr, *fValue = nullptr,
                    *fValueS = nullptr;
    std::vector<uint8_t> bgPixels; // the aurora background, made once
    lv_image_dsc_t bgImg{};
    lv_obj_t *scr = nullptr, *hdrRight = nullptr, *hdrLinks = nullptr;
    Ui ui;
    bool wantSplit = false;
    bool sdrOn = false;
    double sdrCenter = 0;
    int sdrRate = 0;
    uint32_t sdrMark = 0;     // a decoded packet to tick on the next line (RGB)
    Waterfall wf;
    void waterfallCard(int x, int y, int w, int h);
    uint32_t splitSince = 0;

    // history, per protocol
    std::array<uint32_t, 24> hourIdx{};                                  // the hour (t / 3600) each slot holds
    std::array<std::array<uint32_t, 24>, 2> hourCount{};                 // packets
    std::array<std::map<std::string, std::array<uint32_t, 24>>, 2> types; // packets by type
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> perMin;            // minute -> (MeshCore, Meshtastic)
    std::map<std::string, Node> nodes;                                   // by name ("MT ..." for Meshtastic)
    std::map<std::string, uint32_t> lastHops;                            // MeshCore: the repeater a flood came through
    std::array<std::deque<Row>, 2> recent;
    uint32_t renderAt = 0;
};

} // namespace hz
