// Hoptics Zero: the Chasqui team page on the Zero's own screen. The map comes first; one key for each action:
//   Tab next teammate, arrows (or F X Z C) move the map, I and U (or + -) zoom, A all of it, Enter what can be done for the one chosen
//   S status   R quick report   M marker (at the cross)   P share position   L list   K markers   G log
//   H NEED HELP: a tap asks first, held for 1.5 s it goes at once
//   O (a command post) roll call, ask again, the status names and the quick reports
// Opened from Home's team card, the team card in More, an alarm, or ctrl+G. What is sent, and when, is all the shared
// engine's (hoptics/ui/hx_chasqui.h), the same as on the handhelds and the P4 Console. MIT licence, see LICENSE.
#pragma once
#include "zero_page.h"
#include "zero_teammap.h"

namespace hz
{
class TeamPage
{
  public:
    TeamPage(ZeroModel &m, hx::App &a, TeamTrails &t) : app(a), map(m, hoptics::TileMap::get(), t) {}
    void open();
    void close();
    bool isOpen() const { return root != nullptr; }
    bool key(uint32_t k);        // true: taken. False: the page closed itself, the key is the screens'
    void helpDown(uint32_t ms);  // the H key went down, and up again
    void helpUp();
    bool wantsHelpKey() const;   // H is the NEED HELP key now (not a letter being typed)
    void tick(uint32_t ms);

  private:
    enum Mode { MAP, STATUS, REPORT, MARK, LABEL, LIST, WHO, MARKS, LOG, POST, NAMES, QUICKS, EDIT };
    void go(Mode m);
    void draw();                 // the bars, and the menu over the map
    void menu(const char *title, lv_color_t c, int cols, bool numbers);
    void bottom();
    void pick(int id);
    const hx::Chasqui::Mark *listed();
    void unmark(hx::Chasqui::Mark m);
    std::string armed; // the marker Delete was pressed on: the next press takes it away
    void next(int dir);
    void say(bool ok, const std::string &okText, const char *err);
    const hx::Chasqui::Runner *chosen() const;
    hx::App &app;
    TeamMap map;
    lv_obj_t *root = nullptr, *top = nullptr, *topR = nullptr, *line1 = nullptr, *line1R = nullptr, *line2 = nullptr,
             *panel = nullptr, *hold = nullptr, *holdBar = nullptr;
    int W = 320, H = 170;
    Mode mode = MAP;
    std::vector<page::Item> items;
    int at = 0;
    int kind = 0;                // the marker being placed
    std::string input, title;    // the line being typed, and what it is
    int editing = 0;
    Mode editFrom = MAP;
    char names[CHQ_LABELS][CHQ_LABEL + 1] = {};
    std::string quicks[CHQ_QUICKS]; // "WORD=text"
    bool edited = false;
    uint32_t drawnVer = 0, drawnAt = 0, helpAt = 0;
    bool helpHeld = false;
    uint32_t helpUntil = 0, helpNext = 0; // NEED HELP met one of the gaps between messages: tried again until it goes
};
} // namespace hz
