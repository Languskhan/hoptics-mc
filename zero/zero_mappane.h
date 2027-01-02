// Hoptics Zero: a map you can move and zoom, over the street map: what the team page and Reach draw on. Drags, keys and
// the wheel all come down to pan() and zoom(); what goes on it is up to whoever derives from it. MIT licence, see LICENSE.
#pragma once
#include "hx_tiles.h"
#include "hx_ui.h"
#include "lvgl.h"
#include <string>
#include <vector>

namespace hz
{
class ZeroModel;

class MapPane
{
  public:
    struct Look {
        const lv_font_t *name = nullptr, *small = nullptr;
        int r = 6;        // a dot
        bool big = false; // the TV: every name; the Zero: first letters, and the names that matter
        const char *hint = nullptr; // the zoom keys, in the corner
        int top = 0, foot = 0;      // see-through bars lie over this much of it: its middle, names and scale keep clear
    };
    MapPane(ZeroModel &m, hoptics::TileMap &t) : model(m), tiles(t) {}
    virtual ~MapPane();
    lv_obj_t *create(lv_obj_t *parent, hx::App *app, int w, int h, const Look &k);
    lv_obj_t *obj() const { return o; }
    bool fitted() const { return have; }
    void centre(double la, double lo, int minZoom = 0);
    void pan(int dx, int dy);                        // the view moves by this many pixels
    void zoom(int step, int atX = -1, int atY = -1); // about a point of the map (its middle)
    bool at(int x, int y, double &la, double &lo) const; // a point of the map, as a place
    bool middle(double &la, double &lo) const { return at(w / 2, h / 2 + off(), la, lo); }
    void redraw();
    int zoomLevel() const { return z; }

  protected:
    struct Bounds {
        double la1 = 91, la2 = -91, lo1 = 181, lo2 = -181;
        void take(double la, double lo);
    };
    struct Tag { // a name by its dot
        int x, y, off;
        std::string t;
        lv_color_t c;
        bool must; // shown even where it covers something
        const lv_font_t *f;
    };
    virtual void paint(lv_layer_t *layer, const lv_area_t &a, bool streets) = 0; // over the streets (or the bare ground)
    virtual std::string emptyText() const = 0;                                   // when there's nothing to fit
    void fitTo(const Bounds &b, int maxZoom);
    void tickTiles(); // often: new tiles
    bool xy(double la, double lo, int &x, int &y) const; // false: far outside the view
    void raw(double la, double lo, double &x, double &y) const; // however far outside
    // drawing helpers, all in the pane's own pixels
    void dot(lv_layer_t *l, const lv_area_t &a, int x, int y, int r, lv_color_t c, bool square = false) const;
    void ring(lv_layer_t *l, const lv_area_t &a, int x, int y, int r, int wd, lv_color_t c, lv_opa_t opa) const;
    void line(lv_layer_t *l, const lv_area_t &a, double la1, double lo1, double la2, double lo2, int wd, lv_color_t c, lv_opa_t opa, int dash = 0,
              double part = 1) const; // between two places, cut to the view; part: how much of it, from the first
    void words(lv_layer_t *l, const lv_area_t &a, const lv_font_t *f, const std::string &t, int x, int y, lv_color_t c) const;
    void tags(lv_layer_t *l, const lv_area_t &a, std::vector<Tag> &v, std::vector<lv_area_t> &taken) const;
    void rings(lv_layer_t *l, const lv_area_t &a, double la, double lo) const; // range rings, for bare ground
    void crossHair(lv_layer_t *l, const lv_area_t &a) const;
    ZeroModel &model;
    hoptics::TileMap &tiles;
    hx::App *app = nullptr;
    lv_obj_t *o = nullptr;
    Look look;
    int w = 0, h = 0;

  private:
    static void onEvent(lv_event_t *e);
    int off() const { return (look.top - look.foot) / 2; } // from the pane's middle to that of what can be seen
    void draw(lv_layer_t *layer, const lv_area_t &a);
    bool topo(void) const; // the topographic map is picked
    void request(int dx, int dy);
    void furniture(lv_layer_t *l, const lv_area_t &a, bool streets) const; // the scale, and the map's makers
    int z = 13;
    double cx = 0, cy = 0; // the middle, in world pixels at zoom z
    bool have = false;
    lv_image_dsc_t img{};
};
} // namespace hz
