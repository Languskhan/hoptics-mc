// Hoptics Zero: one packet's trip on a map: this radio, the repeaters that carried it, the observers that got it. Used
// by the Zero's Reach page and the TV's. MIT licence, see LICENSE.
#pragma once
#include "zero_mappane.h"
#include "zero_reach.h"

namespace hz
{
class ReachMap : public MapPane
{
  public:
    ReachMap(ZeroModel &m, hoptics::TileMap &t) : MapPane(m, t) {}
    void set(const Trip &t, const Spot &from, const std::string &fromName); // the view stays where it is
    void fit();
    // the stops, as the page lists them: observers first (farthest first), then repeaters
    int stops() const { return (int)(trip.watchers.size() + trip.hops.size()); }
    void show(int stop);   // chosen, with its whole route in view
    void select(int stop); // -1 none; an observer lights up its whole route
    int selected() const { return sel; }
    Spot stopAt(int stop) const;
    void play();           // the trip again, hop by hop
    bool playing() const { return playAt != 0; }
    void tick(uint32_t ms);
    const Trip &shown() const { return trip; }

  private:
    void paint(lv_layer_t *layer, const lv_area_t &a, bool streets) override;
    std::string emptyText() const override { return "No places to show yet"; }
    Spot before(int hop, int &d) const; // where the packet came from: the nearest known place back along its way
    Trip trip;
    Spot from;
    std::string fromName;
    std::vector<bool> lit; // hops on the selected route
    int sel = -1;
    uint32_t playAt = 0, frameAt = 0;
    double step = 1e9;     // how far the replay is, in hops
};
lv_color_t hopColor(int d);                        // by steps from the sender
std::string reachWhere(const Spot &from, const Spot &at); // "12 mi NE", "" unknown
} // namespace hz
