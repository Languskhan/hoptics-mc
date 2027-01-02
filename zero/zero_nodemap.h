// Hoptics Zero: every node that shares its position, on the TV's map: this radio, the node chosen and the way to it.
// Names and positions are other people's claims: outside input, range-checked here and drawn as text only.
// MIT licence, see LICENSE.
#pragma once
#include "zero_mappane.h"
#include "zero_reach.h"

namespace hz
{
class NodeMap : public MapPane
{
  public:
    struct Pin {
        std::string key;     // the node's, as the dashboard's lists have it ("MT ..." for Meshtastic)
        Spot at;
        hx::NodeType type = hx::NodeType::Unknown;
        bool fresh = false;  // heard in the last 24 hours
        uint32_t last = 0;
    };
    NodeMap(ZeroModel &m, hoptics::TileMap &t) : MapPane(m, t) {}
    void set(std::vector<Pin> v, const Spot &from); // the view stays where it is
    void select(const std::string &key) { sel = key, redraw(); } // "" none
    const Pin *chosen() const;
    void show(const std::string &key); // chosen, in view with this radio
    void fitAll();
    std::string next(int dir) const;   // from the chosen one, by distance from this radio
    std::string pinAt(int x, int y) const;
    const std::vector<Pin> &pins() const { return all; }
    const Spot &here() const { return from; }
    void tick() { tickTiles(); }
    static lv_color_t color(hx::NodeType t);

  private:
    void paint(lv_layer_t *layer, const lv_area_t &a, bool streets) override;
    std::string emptyText() const override { return "No node has shared a position yet"; }
    static constexpr size_t kDrawn = 400, kNamed = 120; // of those in view: a crowded map stays quick, and readable
    std::vector<Pin> all; // the nearest first (the most recently heard, when this radio's place isn't known)
    Spot from;
    std::string sel;
};
} // namespace hz
