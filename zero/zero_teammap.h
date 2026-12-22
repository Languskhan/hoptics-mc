// Hoptics Zero: a Chasqui team on the map: teammates in their status colours, their trails, the markers and the way to
// someone who needs help, over the street map. One on the Zero's own screen (zero_team.h) and one on the TV
// (zero_dash_team.cpp), each with its own view. Names, labels and positions are a teammate's claims: outside input,
// range-checked by the engine and drawn as text only. MIT licence, see LICENSE.
#pragma once
#include "hx_tiles.h"
#include "hx_ui.h"
#include "lvgl.h"
#include <string>
#include <vector>

namespace hz
{
class ZeroModel;

lv_color_t teamColor(int st);          // a status's colour, the same as the handhelds'
const char *teamMarkWord(int kind);    // "Rally point", "Hazard"...
std::string teamAge(uint32_t tick);    // "now", "4 min", "2 h" since a tick
std::string teamWhere(hx::App &app, double la, double lo); // "1.2 mi NE" of this radio, "" when it has no position
std::string teamHops(const hx::Chasqui::Runner &u);        // "2 hops"

// where each teammate has been, for the trails: the last few positions, kept while Hoptics runs
class TeamTrails
{
  public:
    void note(const hx::Chasqui &c); // often: takes new positions
    struct Trail {
        std::string name;
        uint32_t at = 0;
        std::vector<std::pair<double, double>> pts; // oldest first
    };
    const Trail *of(const char *name) const;

  private:
    std::vector<Trail> all;
    std::string team;
};

class TeamMap
{
  public:
    struct Look {
        const lv_font_t *name = nullptr, *small = nullptr;
        int r = 6;          // a teammate's dot
        bool big = false;   // the TV: every name and label; the Zero: first letters, and the names that matter
    };
    TeamMap(ZeroModel &m, hoptics::TileMap &t, TeamTrails &tr) : model(m), tiles(t), trails(tr) {}
    ~TeamMap();
    lv_obj_t *create(lv_obj_t *parent, hx::App *app, int w, int h, const Look &k);
    lv_obj_t *obj() const { return o; }
    void fit();                                  // the whole team, the markers and this radio
    bool fitted() const { return have; }
    void centre(double la, double lo, int minZoom = 0);
    void pan(int dx, int dy);                    // the view moves by this many pixels
    void zoom(int step, int atX = -1, int atY = -1); // about a point of the map (its middle)
    bool at(int x, int y, double &la, double &lo) const; // a point of the map, as a place
    bool middle(double &la, double &lo) const { return at(w / 2, h / 2, la, lo); }
    std::string runnerAt(int x, int y) const;    // the teammate drawn there, "" none
    void select(const std::string &name) { sel = name, redraw(); }
    const std::string &selected() const { return sel; }
    void cross(bool on) { crossOn = on, redraw(); }
    void redraw();
    void tick(uint32_t ms);                      // often: new tiles, the pulse round a call for help
    int zoomLevel() const { return z; }

  private:
    static void onEvent(lv_event_t *e);
    void draw(lv_layer_t *layer, const lv_area_t &a);
    bool xy(double la, double lo, int &x, int &y) const; // false: far outside the view
    void request(int dx, int dy);
    ZeroModel &model;
    hoptics::TileMap &tiles;
    TeamTrails &trails;
    hx::App *app = nullptr;
    lv_obj_t *o = nullptr;
    Look look;
    int w = 0, h = 0, z = 13;
    double cx = 0, cy = 0; // the middle, in world pixels at zoom z
    bool have = false, crossOn = false, pulse = false;
    std::string sel;
    lv_image_dsc_t img{};
    uint32_t pulseAt = 0;
};
} // namespace hz
