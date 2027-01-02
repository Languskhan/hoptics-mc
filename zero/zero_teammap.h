// Hoptics Zero: a Chasqui team on the map: teammates in their status colours, their trails, the markers and the way to
// someone who needs help, over the street map. One on the Zero's own screen (zero_team.h) and one on the TV
// (zero_dash_team.cpp), each with its own view. Names, labels and positions are a teammate's claims: outside input,
// range-checked by the engine and drawn as text only. MIT licence, see LICENSE.
#pragma once
#include "zero_mappane.h"
#include <string>
#include <vector>

namespace hz
{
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

class TeamMap : public MapPane
{
  public:
    TeamMap(ZeroModel &m, hoptics::TileMap &t, TeamTrails &tr) : MapPane(m, t), trails(tr) {}
    bool fit();                                  // the whole team, the markers and this radio. False: nothing to show, the view stays
    // the teammate or the marker drawn there, whichever is nearer
    struct Hit {
        std::string runner;            // "" none
        const hx::Chasqui::Mark *mark = nullptr;
    };
    Hit hit(int x, int y) const;
    void select(const std::string &name) { sel = name, markOwner.clear(), markId.clear(), redraw(); }
    void selectMark(const std::string &owner, const std::string &id) { sel.clear(), markOwner = owner, markId = id, redraw(); }
    const hx::Chasqui::Mark *mark() const { return app && app->team() && !markId.empty() ? app->team()->markFor(markOwner.c_str(), markId.c_str()) : nullptr; }
    const std::string &selected() const { return sel; }
    void cross(bool on) { crossOn = on, redraw(); }
    void tick(uint32_t ms);                      // often: new tiles, the pulse round a call for help

  private:
    void paint(lv_layer_t *layer, const lv_area_t &a, bool streets) override;
    std::string emptyText() const override { return "No positions yet"; }
    TeamTrails &trails;
    bool crossOn = false, pulse = false;
    std::string sel, markOwner, markId; // the teammate chosen, or the marker
    uint32_t pulseAt = 0;
};
} // namespace hz
