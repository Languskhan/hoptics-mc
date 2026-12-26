// Hoptics Zero: the HDMI dashboard. A second screen on a TV, drawn at the TV's own resolution in the Hoptics Glass
// look. MeshCore alone: one wide MeshCore layout. A Meshtastic radio connected: two sections side by side, MeshCore
// (cyan) and Meshtastic (green), each with its own numbers, chart and lists; it switches by itself. Filled from what
// the radios hear and from the packet log (the last 24 hours are read back at start).
// Pages: Deck (that layout, every tile, row and chart clickable), Nodes (every node heard, sorted and filtered), a
// Node page (24 h of signal, how it reaches you, details, actions) for MeshCore and Meshtastic nodes alike, Messages,
// Insights (six charts in two views), and Packets (the last 24 hours' packets behind whatever chart part was clicked,
// each one opened down to its bytes), Team (a Chasqui team on a map to drag, zoom and click, its list and log), and
// Reach (where this radio's packets went, on the same kind of map, and a test of who hears it).
// Controls: a USB or Bluetooth mouse (a pointer), and keys: ctrl+T hands the keyboards (the Zero's own included) to
// the TV and back. Arrows move a highlight to the nearest control that way, OK clicks, ESC goes back, TAB steps.
// MIT licence, see LICENSE.
#pragma once
#include "hx_model.h"
#include "zero_wf.h"
#include "zero_insights.h"
#include "zero_teammap.h"
#include "zero_reachmap.h"
#include "zero_nodemap.h"
#include "lvgl.h"
#include <array>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <string>
#include <vector>

namespace hz
{
class ZeroModel;
void initDashStyles(int ring); // the controls' shared styles (key highlight, hover, press, chosen, disabled), in the theme's colours
void dashLines(lv_obj_t *l, int n = 1); // a label exactly n lines tall: a longer text ends in "..." instead of covering what's below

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
    void themeChanged(); // after setPalette(): new colours, fonts and picture, the page and any draft kept
    // every packet any radio heard; raw: its bytes as heard (MeshCore; null when the radio doesn't hand them over)
    void onPacket(const hx::Packet &p, const char *via, const char *kind, const uint8_t *raw = nullptr, size_t rawLen = 0);
    void tick(uint32_t ms);                                        // refreshes the screen about once a second
    bool logLine(const char *line, size_t n, uint32_t since);     // for tests: one packet-log line, as read back

    // ---- controls ----
    enum Key { K_UP, K_DOWN, K_LEFT, K_RIGHT, K_OK, K_BACK, K_TAB, K_PGUP, K_PGDN, K_PAGE1, K_PAGE2, K_DEL, K_HOME, K_END };
    void key(Key k);                 // while the TV has the keys
    // typing, while the TV has the keys: a character for the box on the page shown (a message, a marker's name). False:
    // nothing takes it, so a space is OK and backspace goes back, as everywhere else. '\b' takes the last one away
    bool type(char c);
    bool typing() const;             // the page has such a box
    bool keysOn() const { return keys; }
    void setKeys(bool on);           // ctrl+T; the header says who has them
    std::function<void(bool)> keysChanged; // so the Zero's screen can say so too
    void mouseMove(int dx, int dy);  // relative, in the mouse's own counts
    void mouseButton(bool down);
    void mouseCancel();              // its button is up again, without a click (unplugged while held)
    void mouseWheel(int clicks);     // scrolls the list under the pointer (Nodes pages)
    void pointTo(int x, int y);      // absolute (tests, and pointers that report a position)
    // actions that happen on the Zero's own screen (main wires them to the app)
    std::function<void(const uint8_t key[6])> openOnZero; // the node's page there
    std::function<void(const uint8_t key[6])> chatOnZero; // its direct chat there (the keys go back to the Zero)
    std::function<void(const hx::ConvKey &k)> replyOnZero; // any chat there, to answer it (the keys go too)
    // the Zero's chats, read on the TV's Messages page (main wires them to the app)
    struct ChatItem {
        hx::ConvKey key;
        std::string title;
        unsigned unread = 0;
        uint32_t last = 0;
        bool mt = false;
    };
    struct ChatLine {
        std::string from, text;
        uint32_t t = 0;
        bool mine = false;
        std::string state = {}; // yours: "delivered", "not sent"
    };
    std::function<std::vector<ChatItem>(size_t max)> chats; // newest first
    // a chat's newest lines, oldest first; read: shown on the TV, so its unread count clears. False: no such chat
    std::function<bool(const hx::ConvKey &k, size_t max, bool read, std::vector<ChatLine> &out)> chatLines;
    // sends what was typed on the TV; false and err says why (the text then stays in its box)
    std::function<bool(const hx::ConvKey &k, const std::string &text, std::string &err)> sendChat;
    static constexpr size_t kTextMax = 140; // as the Zero's own box
    // the Chasqui team (set by main before begin()): its engine, shared with the Zero's own screen, and its trails
    hx::App *app = nullptr;
    TeamTrails *trails = nullptr;
    void openTeamForTest() { show(P_TEAM); }
    Reach *reach = nullptr; // where this radio's packets go (set by main before begin()), shared with the Zero's own page
    void openReachForTest() { show(P_REACH); }
    std::string reachTextForTest() const;
    void reachPickForTest(uint32_t no) { reachPick(no); }
    void reachTestForTest(bool on) { reachTestOpen(on); }
    ReachMap *reachMapForTest() const { return rMap.get(); }
    std::string teamTextForTest() const; // what the Team page says, line by line
    void openMessages(int pr = -1); // the Messages page: the newest chat with unread messages (of MC / MT), else the newest
    // for tests: how far the page's list is scrolled (Messages: second, how far the conversation is)
    std::pair<int, int> scrolledForTest() const
    {
        return {page == P_NODES ? nFirst : page == P_PKTS ? (int)pkFirst : page == P_TEAM ? tFirst : page == P_MSGS ? mFirst : page == P_REACH ? rLog0 : 0, mBack};
    }
    // for tests: the page shown and the control with the highlight
    int pageShown() const { return page; }
    lv_obj_t *focusedObj() const { return focused; }
    void openNodePage(const std::string &key); // a node by its key in nodes ("Name", "MT Name")
    static std::string nodeKey(const std::string &from, int *hops = nullptr); // "MT Name 2h" -> "MT Name" (and 2)
    // for tests: what was heard from a node (by its key), or relayed by a hash no repeater was named for yet
    struct Seen {
        bool found = false;
        uint32_t own24 = 0, relay24 = 0;
        int lastRssi = 0;
    };
    Seen seen(const std::string &key, bool byHash = false) const;
    // the Insights page's data (zero_dash_insights.cpp), built from what was heard; public so the tests can check it
    // MeshCore: who reaches us, through which repeater (since start); senderKeys: each sender's node key ("" Others)
    ins::Flow insightsFlow(std::vector<std::string> *senderKeys = nullptr) const;
    ins::Heat insightsHeat(uint32_t now) const;          // the busiest nodes' last 24 hours, [23] = this hour
    std::vector<ins::QPoint> insightsQuality(uint32_t now) const; // nodes with a signal, the busiest first
    std::string insightsSelf() const; // our own Meshtastic node's key, left out of the charts ("" when none)
    // the Radio view: who is where (our position and the nodes' advertised ones), what kinds of packets and how much
    // of the radio's time they take, and traffic by how it reached us with the noise floor, per hour
    ins::Radar insightsRadar(uint32_t now) const;
    ins::Mix insightsMix(uint32_t now) const;
    ins::Traffic insightsTraffic(uint32_t now) const;
    // the traffic card's note: the packets the chart shows (its three layers over its 24 hours) and the span they
    // cover, from the start of the first hour with any to now, worded as the packet mix's note is
    static std::string insightsTrafficNote(const ins::Traffic &t, uint32_t now);
    // the radio's transmit and receive time counters, sampled (render() does it every minute; tests hand in their own)
    // (transmit and receive time in ms; a receive time of 0xFFFFFFFF: not reported)
    void insightsAirSample(uint32_t now, uint32_t airtimeTxMs, uint32_t airtimeRxMs = 0xFFFFFFFFu);
    // for tests only: show the Insights view (0 Mesh, 1 Radio), and which one shows
    void insightsViewForTest(int v) { insView(v); }
    int insightsViewShown() const { return insViewNow; }
    // for tests only: a node's record to fill with hostile numbers (made empty when new)
    auto &nodeForTest(const std::string &key) { return nodes[key]; }
    size_t nodesHeld() const { return nodes.size(); }
    size_t ringsHeld() const { return rings.size() - freeRings.size(); }
    // nodes and repeaters not heard for a day make room for new ones (once an hour; never the node whose page is open)
    void dropQuiet(uint32_t now);
    // ---- the packets behind every chart (zero_dash_packets.cpp) ----
    // Every packet of the last 24 hours, read back from the log at start and then as heard, oldest first, at most
    // kPkMax: a chart's part opens the Packets page on just its packets, and each packet opens down to its bytes
    struct Pk {
        uint64_t seq = 0;                 // its place in the store (never reused): the page holds these, not pointers
        uint32_t t = 0;
        std::string type, from, key, via; // key: the node it's from, as nodes keys it; via: the radio that heard it
        int rssi = 0, snr4 = 0;
        int hops = -1;       // MeshCore: a flood's path length (0: heard straight from the sender), -1 a routed packet;
                             // Meshtastic: the hop count its label carries
        bool direct = false; // MeshCore: sent along a route, not flooded
        bool mt = false;
        uint8_t hs = 1, pathLen = 0;      // hash size, hops in the path
        std::array<uint8_t, 16> path{};   // the path's first 16 bytes, as heard
        std::string lastHop;              // the last hop's hash in hex ("" none: heard direct, routed, Meshtastic)
        uint16_t len = 0;
        bool hasHash = false, hasKey = false, hasPos = false;
        std::array<uint8_t, 8> hash{};
        std::array<uint8_t, 6> fromKey{};
        int32_t lat = 0, lon = 0;
        std::vector<uint8_t> raw;         // the bytes heard (MeshCore since Hoptics started; empty from the log)
    };
    static constexpr size_t kPkMax = 12000;
    struct PkFilter {
        std::string node;                   // its own packets, and (a repeater) the floods it was the last hop of
        std::vector<std::string> nodeNot;   // with node "": none of these nodes (the flow's "Others")
        std::string carrier;                // the last hop: a repeater's label as the flow names it, or "Direct"
        std::vector<std::string> carrierNot; // with carrier "Other repeaters": a repeater, but none of these
        std::string kind;                   // the packet mix's name for its kind ("Adverts")
        std::vector<std::string> kindNot;   // with kind "Other": none of these
        int hops = -2;                      // -2 any, -1 path not known, 0 direct, 1 one repeater, 2 two or more
        uint32_t t0 = 0, t1 = 0;            // heard in [t0, t1); 0: no bound
        int proto = -1;                     // -1 either, MC, MT
    };
    void openPackets(const PkFilter &f);                                 // the Packets page on these
    std::vector<const Pk *> packetsMatching(const PkFilter &f, size_t max) const; // newest first
    const Pk *packetBySeq(uint64_t seq) const;                          // null once it has left the store
    size_t packetsHeld() const { return pkStore.size(); }
    std::string filterTitle(const PkFilter &f) const;                   // in words, for the page
    // a MeshCore packet's bytes, field by field (outside input: every read bounds-checked), and as hex
    static std::vector<std::pair<std::string, std::string>> decodeRaw(const uint8_t *b, size_t n);
    static std::string hexDump(const uint8_t *b, size_t n, size_t maxLines);
    // for tests only: the page's filter and what it lists, a click on an Insights chart at x, y (-1: from the keys)
    const PkFilter &packetsFilterForTest() const { return pkF; }
    size_t packetsListedForTest() const { return pkList.size(); }
    void insightsClickForTest(int which, int x, int y) { insClick(which, x, y); }
    void focusForTest(int which) { focus(insCharts()[(size_t)which]); }
    std::string insPartForTest() const // the part the keys are on, "" when they aren't in a chart
    {
        return insIn < 0 ? "" : std::to_string(insPart.p.kind) + "/" + std::to_string(insPart.p.index) + "/" + std::to_string(insPart.p.hour) + "/" + std::to_string(insPart.p.layer) + "/" + insPart.p.key;
    }
    ins::Pick insightsPickForTest(int which, int x, int y) const;

    // for tests only: open Insights, and whether its three charts each hold an object on the screen being shown
    void openInsightsForTest() { show(P_INSIGHTS); }
    bool insightsLiveForTest() const;

  private:
    // 24 hours of signal per node: 96 slots of 15 minutes, each the average of what was heard in it
    struct SigSlot {
        uint32_t slot = 0; // t / 900 of what it holds
        uint16_t n = 0;
        int32_t rssiSum = 0, snr4Sum = 0;
    };
    using SigRing = std::array<SigSlot, 96>;
    struct Node {
        std::string name;
        uint32_t count = 0, last = 0, first = 0; // count: its own packets (all time); last, first: anything heard
        uint32_t relayed = 0;                    // packets it relayed to us (a repeater: the last hop of a flood)
        // what was heard from it per hour, the last 24 (its own packets and what it relayed): the 24 h numbers
        std::array<uint32_t, 24> hHour{};
        std::array<uint16_t, 24> hOwn{}, hRelay{};
        int bestSnr4 = -128;
        int lastRssi = 0, lastSnr4 = 0, hops = -1;
        uint32_t sigAt = 0;   // when the last signal was heard (its own, direct, or a relay)
        int64_t rssiSum = 0;  // for the average (packets with a signal)
        uint32_t rssiN = 0;
        std::string lastType;
        int ring = -1;        // its signal ring (rings[]), -1: none (past the cap)
        // how it reaches us. MeshCore: direct, or the repeater each flood came through last (the busiest few).
        // Meshtastic: hops (0, 1, 2, 3+), as Meshtastic carries no route
        uint32_t direct = 0;
        std::vector<std::pair<std::string, uint32_t>> via;
        std::array<uint32_t, 4> hopHist{};
        uint32_t own24(uint32_t now) const, relay24(uint32_t now) const;
        uint32_t heard24(uint32_t now) const { return own24(now) + relay24(now); }
        void hourAdd(uint32_t t, bool relay);
    };
    struct Row {
        uint32_t t;
        std::string type, from;
        int rssi;
        std::string hop; // MeshCore floods: the last repeater's hash (whose signal rssi is), "" when heard direct
    };
    struct Tile {
        lv_obj_t *val = nullptr, *sub = nullptr;
    };
    struct Rows {
        std::vector<lv_obj_t *> r;
        std::vector<std::string> to; // the node each row opens ("" = none)
    };
    struct Axes { // a chart's scale: its top and bottom values, and when it starts
        lv_obj_t *hi = nullptr, *lo = nullptr, *from = nullptr;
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
        lv_obj_t *rateNote[2] = {};  // a chart's readout: the point clicked or picked with the arrows
        lv_obj_t *rateTitle[2] = {};
        Axes rateAx[2];
    };
    enum { MC = 0, MT = 1 };

    void build(bool split);
    void add(uint32_t t, const std::string &type, const std::string &from, int rssi, int snr4, const std::string &lastHop,
             int hops, bool live);
    void signal(Node &nd, uint32_t t, int rssi, int snr4); // a transmission of its own was heard with this signal
    void relay(Node &nd, uint32_t t, int rssi, int snr4);  // it relayed a flood to us, heard with this signal
    void mergeHops();                                       // relays by hash, credited to their repeater once known
    std::string repeaterName(const std::string &hash, bool *sure = nullptr) const; // the one repeater with that hash
    bool isRepeater(const std::string &name) const;
    std::string repeaterLookup(const std::string &hash) const;
    void repeaterIndex() const;
    mutable std::vector<std::pair<std::array<uint8_t, 3>, std::string>> repKeys; // repeaters: key's first bytes, name
    mutable std::set<std::string> repNames;
    mutable std::map<std::string, hx::NodeType> nameTypes; // every contact's type, by name (the Nodes rows)
    bool typeOf(const std::string &name, hx::NodeType &t) const;
    mutable std::map<std::string, std::string> hashNames; // hash -> its one repeater ("" none or shared)
    mutable size_t repIndexCount = 0;
    mutable uint32_t repIndexAt = 0;
    void render();
    void fillDeck(uint32_t now); // its tiles and lists, while it shows
    void fillMc(uint32_t now);
    void fillMt(uint32_t now);
    void fillList(Rows &rows, const std::vector<std::string> &lines, const std::vector<lv_color_t> &colors,
                  const std::vector<std::string> &to = {});
    std::string systemLine();
    lv_obj_t *card(lv_obj_t *parent, int x, int y, int w, int h, const char *title, lv_color_t accent);
    Tile tile(lv_obj_t *parent, int x, int y, int w, int h, const char *title, lv_color_t accent, lv_color_t valColor);
    Rows list(lv_obj_t *parent, int x, int y, int w, int h, const char *title, lv_color_t accent, int rows);
    lv_obj_t *chart(lv_obj_t *card, int w, int h, lv_chart_type_t type);
    Axes axes(lv_obj_t *chart, int left, int right, const char *hi, const char *lo, const char *from);
    lv_obj_t *pill(lv_obj_t *parent, lv_color_t c);
    void section(int x, int y, int w, const char *title, lv_color_t c, int pr);
    void notices(uint32_t now);
    int px(int v) const { return v * H / 540; } // layout units (a 960x540 design) to pixels
    uint32_t sum24(const std::array<uint32_t, 24> &a, uint32_t hour) const;

    // ---- pages and controls (zero_dash_pages.cpp) ----
    enum Page { P_DECK = 0, P_NODES, P_NODE, P_MSGS, P_INSIGHTS, P_PKTS, P_TEAM, P_REACH, P_NMAP, P_COUNT };
    void buildHeader();
    void deckControls(); // the Deck's tiles, rows and charts made clickable, and its chart buttons
    void buildNodes();
    void buildNode();
    void show(int p, bool remember = true);
    void back();
    void renderNodes(uint32_t now);
    void renderNode(uint32_t now);
    void buildMsgs();
    void renderMsgs(bool force);
    void nodeRows(uint32_t now);
    void act(lv_obj_t *o, int pg, std::function<void()> f); // clickable, focusable, on page pg (-1: the header)
    void focus(lv_obj_t *o);
    void ring(lv_obj_t *o, bool on);     // the highlight's ring; a map's goes round its frame (it fills it, so its own is cut off)
    void frameRing(lv_obj_t *frame);     // a map's frame can show it
    lv_obj_t *under(int x, int y) const; // the control seen at a point, null none
    void moveFocus(int dx, int dy);
    void stepFocus(int dir);
    // of boxes, the nearest one from the box at in a direction (moveFocus()'s way of choosing); -1 none
    static int towards(const std::vector<lv_area_t> &v, const lv_area_t &from, int dx, int dy);
    // a list longer than its rows scrolls under a highlight kept on its first or last one: -1 up, 1 down, 0 neither
    int listEdge(Key k, const lv_obj_t *top, const lv_obj_t *bottom, int first, int rows, int total) const;
    std::vector<lv_obj_t *> candidates() const;
    lv_obj_t *button(lv_obj_t *parent, const char *text, lv_color_t c, int pg, std::function<void()> f);
    void chartPick(int which, int step);         // the arrows on a focused rate chart
    void chartNote(int which);
    bool contactFor(const std::string &key, hx::Contact &c) const;
    lv_obj_t *pageObj[P_COUNT] = {};
    int page = P_DECK;
    std::vector<int> history;
    std::vector<lv_obj_t *> focusable[P_COUNT + 1]; // [P_COUNT]: the header
    std::vector<std::unique_ptr<std::function<void()>>> actions, oldActions;
    lv_obj_t *focused = nullptr;
    bool keys = false;
    lv_obj_t *keysChip = nullptr, *tabs[6] = {};
    // the pointer
    lv_indev_t *ptr = nullptr;
    lv_obj_t *cursor = nullptr;
    std::vector<uint8_t> cursorPx;
    lv_image_dsc_t cursorImg{};
    int ptX = 0, ptY = 0;
    float ptFx = 0, ptFy = 0; // the part of a pixel a slow move hasn't made up yet
    bool ptDown = false, ptSeen = false, ptRelease = false; // a quick click: held until LVGL has read the press
    uint32_t ptMovedAt = 0;
    static void readPointer(lv_indev_t *in, lv_indev_data_t *d);
    // the Deck's rate charts: last hour per minute, or 24 h per hour; bars or lines; a picked point
    int rateRange = 0, rateStyle = 0, ratePick[2] = {-1, -1};
    lv_obj_t *rateBtn[2][2] = {};
    uint32_t rateSig = 0, noiseSig = 0; // what the charts last showed: redrawn only when it changes
    std::vector<std::array<uint32_t, 2>> rateData; // what the rate charts show (MeshCore, Meshtastic), oldest first
    uint32_t rateT0 = 0;                           // the first point's start (unix)
    void applyRateMode();
    // Nodes: filter (0 all, 1 MeshCore, 2 Meshtastic), sort (0 recent, 1 most heard, 2 strongest, 3 name), first row
    int nFilter = 0, nSort = 0, nFirst = 0, nTotal = 0;
    std::vector<std::string> nOrder;
    uint32_t nodesVer = 0, nodesShownVer = ~0u, nodesShownAt = 0;
    static constexpr int kRows = 16;
    struct NodeRow {
        lv_obj_t *row = nullptr, *proto = nullptr, *name = nullptr, *type = nullptr, *heard = nullptr, *count = nullptr,
                 *rssi = nullptr, *snr = nullptr, *reach = nullptr;
    };
    std::array<NodeRow, kRows> nRows{};
    lv_obj_t *nCount = nullptr, *nFoot = nullptr, *nFilterBtn[4] = {}, *nSortBtn[4] = {}, *floodBtn = nullptr;
    uint32_t floodArmed = 0, nMsgAt = 0; // a flood advert waiting for its second click; an advert's result shown
    // the Node page
    std::string nodeShown;
    lv_obj_t *ndName = nullptr, *ndProto = nullptr, *ndSub = nullptr, *ndChart = nullptr, *ndChartNote = nullptr, *ndMark = nullptr;
    lv_chart_series_t *ndRssi = nullptr, *ndSnr = nullptr;
    std::array<lv_obj_t *, 11> ndKey{}, ndVal{};
    std::array<lv_obj_t *, 5> ndBarLbl{}, ndBar{}, ndBarVal{};
    lv_obj_t *ndReachTitle = nullptr, *ndReachNote = nullptr;
    lv_obj_t *ndOpen = nullptr, *ndChat = nullptr, *ndReset = nullptr, *ndNote = nullptr, *ndPkts = nullptr;
    uint32_t nodeSig = 0;
    int ndPick = -1; // the signal chart's picked quarter hour
    // the Messages page: the chats down the left, the chosen one's lines on the right. Both scroll
    static constexpr int kChatRows = 12, kMsgLines = 14;
    static constexpr size_t kChatsMax = 200, kLinesMax = 200;
    std::vector<ChatItem> mChats;  // all of them, newest first
    int mFirst = 0, mBack = 0;     // the first chat listed; how many of the newest lines are below the view
    bool mAtOldest = false;        // the oldest line is among those shown
    std::string mAnchor;           // the lowest line in view, so it stays put when a new one comes in
    lv_obj_t *mBox = nullptr, *mLines = nullptr, *mChatsT = nullptr, *mNewer = nullptr;
    void msgScroll(int older);     // by lines: older ones above 0, newer below
    void chatScroll(int down);
    hx::ConvKey mShown;
    bool mHave = false;
    std::array<lv_obj_t *, kChatRows> mRow{};
    std::array<lv_obj_t *, kMsgLines> mLine{};
    lv_obj_t *mTitle = nullptr, *mSub = nullptr, *mEmpty = nullptr, *mReply = nullptr;
    // writing: the box under the conversation. A half-written message stays with its own chat
    lv_obj_t *mInput = nullptr, *mSend = nullptr, *mHint = nullptr;
    hx::ConvKey mDraftFor;
    bool mDraftSet = false, mNew = false;     // mNew: a chat opened from the Node page, with nothing in it yet
    std::string mNewTitle, mSaid;             // mSaid: why the last one wasn't sent
    std::vector<std::pair<std::string, std::string>> mDrafts; // by chat, the oldest first
    void openChatHere(const hx::ConvKey &k, const std::string &title);
    void msgKeep();                           // the box's text is put by, for its chat
    void msgDraft();                          // the box gets the shown chat's own text
    void msgSend();
    void msgHint();
    std::string mSig; // what the page last showed: drawn again only when it changes
    // the Team page (zero_dash_team.cpp)
    static constexpr int kTeamRows = 7, kTeamLog = 8;
    enum TeamPick { TP_NONE, TP_STATUS, TP_REPORT, TP_MARK, TP_PLACE, TP_HELP, TP_DEL };
    void buildTeam();
    void renderTeam(bool force);
    void teamTick(uint32_t ms);
    bool teamKey(Key k);        // true: the map has the keys, and took this one
    void teamOpenPick(int what);
    void teamPicked(int i);
    void teamMapClick();
    void teamNext(int dir);
    void teamSelect(const std::string &name, bool centre);
    void teamPlace(double la, double lo);
    void teamPickTitle();
    const hx::Chasqui::Mark *teamMark() const;       // the marker chosen, null none (or gone)
    void teamPickMark(const hx::Chasqui::Mark &k, bool centre);
    void teamAskDelete();                            // the marker chosen: take it away?
    void teamLogPick(int i);                         // a line of the log: its marker, or who sent it
    void teamDid(bool ok, const std::string &okText, const char *err);
    std::unique_ptr<TeamMap> tMap;
    lv_obj_t *tEmpty = nullptr, *tBody = nullptr, *tTitle = nullptr, *tNote = nullptr, *tMore = nullptr;
    struct TeamRow {
        lv_obj_t *row = nullptr, *dot = nullptr, *name = nullptr, *st = nullptr, *sub = nullptr;
    };
    std::array<TeamRow, kTeamRows> tRows{};
    std::vector<std::string> tNames; // the teammate each row shows
    std::array<lv_obj_t *, kTeamLog> tLog{}, tLogAt{};
    lv_obj_t *tAlarm = nullptr, *tAlarmT = nullptr, *tAlarmS = nullptr, *tAlarmB[4] = {};
    lv_obj_t *tCard = nullptr, *tCardT = nullptr, *tCardS = nullptr, *tCardB[5] = {};
    lv_obj_t *tPick = nullptr, *tPickT = nullptr, *tPickB[9] = {}, *tRoll = nullptr, *tAgain = nullptr, *tHelp = nullptr;
    int tPickWhat = TP_NONE, tKind = 0, tFirst = 0, tMoved = 0;
    std::array<lv_obj_t *, kTeamLog> tLogRow{};
    lv_obj_t *tLogMore = nullptr, *tBackTo = nullptr; // tBackTo: where the highlight was before a menu opened
    int tLog0 = 0;
    std::string tLabel;         // the name typed for the marker being placed
    bool tMapKeys = false;      // OK on the map: the arrows move it until ESC
    std::string tAlarmFor;      // the call for help on the banner
    uint32_t tAlarmGone = 0;    // the call it was closed at (Chasqui::helpCount())
    uint32_t tVer = 0, tAt = 0, tNoteAt = 0;
    // the Reach page (zero_dash_reach.cpp)
    static constexpr int kReachRows = 5, kReachStops = 6;
    void buildReach();
    void renderReach(bool force);
    void renderReachTest();
    void reachTick(uint32_t ms);
    bool reachKey(Key k);       // true: taken
    void reachWheel(int clicks);
    void reachPick(uint32_t no); // a packet from the log, on the map
    void reachStop(int i);      // a repeater or observer of its trip, with its route; -1 all of it
    void reachMapClick();
    void reachTestOpen(bool on);
    void reachSay(const std::string &t, bool warn = false);
    void mark(lv_obj_t *o, lv_color_t c, bool square, bool hollow);
    const Reach::Sent *reachSent() const; // the one chosen, else the newest
    std::string reachSummary(const Reach::Sent &s, const Trip &t) const;
    std::unique_ptr<ReachMap> rMap;
    struct ReachRow {
        lv_obj_t *row = nullptr, *dot = nullptr, *name = nullptr, *sub = nullptr, *at = nullptr;
    };
    std::array<ReachRow, kReachRows> rLog{};
    std::array<ReachRow, kReachStops> rStops{};
    lv_obj_t *rEmpty = nullptr, *rBody = nullptr, *rFrame = nullptr, *rLogCard = nullptr, *rLogMore = nullptr, *rLogNote = nullptr,
             *rStopCard = nullptr, *rStopT = nullptr, *rStopMore = nullptr, *rStopNote = nullptr, *rCard = nullptr, *rCardT = nullptr,
             *rCardS = nullptr, *rCardR = nullptr, *rAsk = nullptr, *rPlay = nullptr, *rServer = nullptr, *rNote = nullptr,
             *rTestCard = nullptr, *rTestL[4] = {}, *rTestB[2] = {};
    int rLog0 = 0, rStop0 = 0, rMoved = 0;       // the first rows listed; how far a drag went
    uint32_t rNo = 0, rShown = 0;                // the packet chosen (0: the newest), and the one the map has
    uint32_t rTestNo = 0, rAskNo = 0, rAskAt = 0;
    uint32_t rVer = 0, rAt = 0, rNoteAt = 0;
    bool rFit = true;                            // the map follows what comes in until it is moved
    bool rMapKeys = false;                       // OK on the map: the arrows move it until ESC
    bool rTest = false, rTesting = false;        // the test's card is open; one is under way
    // the node map (zero_dash_nodemap.cpp): from a node's page, or the Nodes page
    void buildNodeMap();
    void openNodeMap(const std::string &key); // on one node; "": everyone
    void nodeMapPins();
    void renderNodeMap(bool force);
    void nodeMapTick();
    bool nodeMapKey(Key k); // true: the map has the keys, and took this one
    void nodeMapWheel(int clicks);
    std::unique_ptr<NodeMap> nMap;
    lv_obj_t *nmName = nullptr, *nmSub = nullptr, *nmOpen = nullptr, *nmChat = nullptr, *nmHint = nullptr, *ndMap = nullptr, *ndFav = nullptr;
    bool nmKeys = false;
    int nmMoved = 0;
    uint32_t nmVer = 0, nmAt = 0;
    // Insights: three charts, their data built again at most every 5 s while the page shows (set() skips unchanged)
    void buildInsights();
    void renderInsights(bool force);
    ins::FlowChart insFlow;
    ins::HeatChart insHeat;
    ins::QualityChart insQuality;
    lv_obj_t *insNote[6] = {}; // a note on each card's title row: Flow, Heat, Quality, Radar, Traffic, Mix
    uint32_t insAt = 0; // lv_tick_get() when the data was last built
    // two views: 0 Mesh (flow, heat, quality), 1 Radio (radar, traffic, mix); only the one shown is built and set
    void insView(int v);
    int insViewNow = 0;
    lv_obj_t *insViewObj[2] = {}, *insViewBtn[2] = {}, *insSub = nullptr;
    void insClick(int which, int x, int y); // a chart clicked at x, y (-1: OK from the keys): its packets
    // the keys inside a chart: OK on it enters, the arrows step over its parts (a mark round the one picked), OK opens
    // that part's packets, ESC leaves. The parts are found by asking the chart's pick() all over it
    struct InsPart {
        ins::Pick p;
        lv_area_t box;
        int x = 0, y = 0; // a point on it
    };
    std::vector<InsPart> insParts(int which) const;
    bool insKey(Key k);
    void insMove(int dx, int dy);
    void insLeave();
    std::array<lv_obj_t *, 6> insCharts() const;
    int insIn = -1; // the chart the keys are in
    InsPart insPart;
    lv_obj_t *insMark = nullptr;
    std::vector<std::string> insFlowKeys;   // the flow's senders as node keys ("" for Others), as last handed in
    ins::Flow insFlowData;                  // and the flow itself
    ins::RadarChart insRadar;
    ins::TrafficChart insTraffic;
    ins::MixChart insMix;
    // the radio's transmit and receive time counters (ms, from its stats) once a minute, the last hour and a bit:
    // oldest first
    struct AirSample {
        uint32_t t = 0, tx = 0, rx = 0xFFFFFFFFu; // rx 0xFFFFFFFF: not reported
    };
    std::deque<AirSample> airSamples;
    AirSample airFirst; // the first reading since the readings last started (Hoptics' start, a restart, a gap)
    std::vector<SigRing> rings;
    std::vector<int> freeRings; // given back by nodes that went quiet
    static constexpr size_t kRings = 800, kNodes = 3000, kHops = 500; // first come, first kept, until quiet for a day
    int newRing();              // -1: none left
    uint32_t quietHour = 0;     // when dropQuiet() last ran

    ZeroModel &model;
    lv_display_t *disp = nullptr, *homeDisp = nullptr; // homeDisp: LVGL's default, set only while the mouse is read
    int W = 960, H = 540;
    const lv_font_t *fSmall = nullptr, *fBody = nullptr, *fList = nullptr, *fHead = nullptr, *fValue = nullptr,
                    *fValueS = nullptr;
    void look();
    std::vector<uint8_t> bgPixels; // what is behind the cards: the theme's picture, or the aurora
    lv_image_dsc_t bgImg{};
    lv_obj_t *scr = nullptr, *hdrName = nullptr, *hdrRight = nullptr, *hdrLinks = nullptr;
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
    // packets per hour by how they reached us (both protocols): heard direct, through one repeater, through two or more
    // (MeshCore: a flood's path length; Meshtastic: the hop count its label carries). Same hour slots as hourCount
    std::array<std::array<uint32_t, 24>, 3> hopCount{};
    std::array<std::map<std::string, std::array<uint32_t, 24>>, 2> types; // packets by type
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> perMin;            // minute -> (MeshCore, Meshtastic)
    std::map<std::string, Node> nodes;                                   // by name ("MT ..." for Meshtastic)
    struct LastHop {
        uint32_t n = 0, last = 0;
    };
    std::map<std::string, LastHop> lastHops;                             // MeshCore: the repeater a flood came through
    std::map<std::string, Node> hopRaw;                                  // relays by hash, not yet put to a repeater
    std::map<std::string, std::string> hopName;                          // hash -> the repeater it was put to
    size_t hopContacts = 0;                                              // contacts known when hashes were last tried
    std::array<std::deque<Row>, 2> recent;

    // the packet store and the Packets page (zero_dash_packets.cpp)
    static bool flowWord(const std::string &n);                  // a name that looks like one of the flow's labels
    static std::string mixName(const std::string &t, bool mt);   // a type in the packet mix's words
    void remember(Pk &&p);
    bool pkMatch(const Pk &p, const PkFilter &f, std::map<std::string, std::string> &labels) const;
    std::string carrierLabel(const Pk &p, std::map<std::string, std::string> &labels) const;
    std::deque<Pk> pkStore;
    uint64_t pkSeq = 1;
    void buildPackets();
    void renderPackets();
    void pkCheck();
    void pkRows();
    void pkDetail();
    PkFilter pkF;
    std::vector<uint64_t> pkList; // what the page lists (newest first), by seq
    size_t pkFirst = 0;
    uint64_t pkSel = 0, pkNewest = 0; // the packet shown in full; the newest seq when the list was made
    uint32_t pkCheckAt = 0;
    static constexpr int kPkRows = 15, kPkFields = 12, kPkChips = 6;
    std::array<lv_obj_t *, kPkRows> pkRow{};
    std::array<lv_obj_t *, kPkFields> pkKey{}, pkVal{};
    std::array<lv_obj_t *, kPkChips> pkChip{};
    std::array<int, kPkChips> pkChipPart{};
    lv_obj_t *pkSub = nullptr, *pkFoot = nullptr, *pkRaw = nullptr, *pkRefresh = nullptr, *pkEmpty = nullptr;
    lv_obj_t *pkBtnNode = nullptr, *pkBtnFrom = nullptr, *pkBtnVia = nullptr, *pkBtnKind = nullptr;
    uint32_t renderAt = 0;
};

} // namespace hz
