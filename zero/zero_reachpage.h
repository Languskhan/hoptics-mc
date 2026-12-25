// Hoptics Zero: the Reach page on the Zero's own screen: where your packets go. Opened with ctrl+E, or from a message
// you sent (hold it, or Enter on it, then Where it went).
//   the log     what this radio sent, newest first: Enter shows its trip, T tests a radio, W who hears you, C trace, V server
//   a trip      the map: arrows (or F X Z C) move, I and U zoom, A all of it, Tab the next stop, P plays it, L lists the
//               stops, R asks the server again
//   a test      sends one advert and follows it: who hears this radio (or another one that you make advertise)
// The sums are zero_reach.h's. Nothing goes to a server until the owner picks one. MIT licence, see LICENSE.
#pragma once
#include "zero_page.h"
#include "zero_reachmap.h"

namespace hz
{
class ReachPage
{
  public:
    ReachPage(ZeroModel &m, hx::App &a, Reach &r) : model(m), app(a), reach(r), map(m, hoptics::TileMap::get()) {}
    void open();              // the log
    bool openChat(uint32_t id); // the trip of a message sent from a chat; false: Reach has no record of it
    void close();
    bool isOpen() const { return root != nullptr; }
    bool key(uint32_t k);     // true: taken. False: the page closed itself, the key is the screens'
    void tick(uint32_t ms);

  private:
    enum Mode { LOG, TRIP, STOPS, TEST, WHO, LINKS, ROUTE, TRACE, SERVER, HOST };
    void show();
    void go(Mode m);
    void draw();
    void openTrip(uint32_t no);
    void refresh();           // the trip again, from what is known now
    void drawTest();
    void drawTrace();
    void layout(int foot);    // the bar under the lists is one line, under the map two
    void foot(const std::string &l, lv_color_t lc, const std::string &r, const char *keys);
    void stop(int dir);
    const Reach::Sent *sent() const;
    std::string summary(const Reach::Sent &s, const Trip &t) const;
    std::string stopText(int i) const;
    void pick(int id);
    ZeroModel &model;
    hx::App &app;
    Reach &reach;
    ReachMap map;
    lv_obj_t *root = nullptr, *top = nullptr, *topR = nullptr, *line1 = nullptr, *line1R = nullptr, *line2 = nullptr, *panel = nullptr,
             *bar = nullptr;
    int W = 320, H = 170, mapH = 104, listH = 104;
    Mode mode = LOG;
    std::vector<page::Item> items;
    std::vector<std::array<uint8_t, 32>> keys; // the contacts behind a list
    std::vector<std::string> route;            // the trace being put together, hop codes
    std::vector<std::string> routeNames;
    std::string input;
    int at = 0;
    uint32_t no = 0;          // the packet on the map
    bool ofTest = false;      // it is the test's
    bool fitAgain = false;    // the map follows what comes in until it is moved
    uint32_t drawnVer = 0, drawnAt = 0, askAt = 0;
};
} // namespace hz
