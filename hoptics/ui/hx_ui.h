// Hoptics-MC screens (LVGL 9). Landscape 320x240 (T-Deck Plus, ThinkNode M9) and portrait 240x320 (Heltec V4 kits)
// from one layout: a rail on the left in landscape, tabs along the bottom in portrait. MIT licence, see LICENSE.
#pragma once
#include "hx_chasqui.h"
#include "hx_model.h"
#include "lvgl.h"
#include <string>
#include <vector>

namespace hx
{
// the screen work running last (set as each heavy step starts), so a slow pass can say what it was doing
extern const char *busy;

// keys, after each board's driver has mapped its keyboard / trackball / d-pad onto them
enum Key : uint32_t {
    K_UP = 0x110000, K_DOWN, K_LEFT, K_RIGHT, K_ENTER, K_BACK, K_HOME, K_BKSP, K_TAB,
    K_QUICK,        // dedicated key: the Public channel, ready to type
    K_ADVERT,       // dedicated key: zero-hop advert (neighbours only)
    K_ADVERT_FLOOD, // dedicated key, held: flood advert (the whole mesh)
    K_GOTO = 0x110100 // + tab number: jump straight to a tab (dedicated keys)
};

// the start-up screen (hx_bootscreen.cpp): shown by the board before MeshCore's slow steps, replaced by App::begin()
void bootShow(const char *board, const char *version, int art); // art: which boot picture (any number, kept in turn)
void bootStep(int step);                                        // MeshCore's start-up step that just finished, 0-8
void bootError(const char *what, const char *todo);             // start-up stopped: why, and what to do
void bootDone(void);
const uint8_t *bootArt(int i, int32_t &w, int32_t &h); // the boot pictures (RGB565, this panel's size), or null

class App : public Ui
{
  public:
    explicit App(Model &m);
    void begin(void);      // after lv_init() and the display driver
    void loop(uint32_t ms); // call often from the main loop
    void key(uint32_t k);  // a printable character (< 0x110000) or one of Key
    void touched(void);    // any touch: wake the screen, hide key focus rings

    // Ui
    void onMessage(const Message &m) override;
    void onDelivered(uint32_t id, bool ok) override;
    void onPacket(const Packet &p) override;
    void onContactsChanged() override { dirtyContacts = true; }
    void onAnsweredElsewhere(const ConvKey &k) override;
    void flush(void) { if (chatsChangedAt) saveChats(); } // on the way out: what the 30 s between saves still holds
    void onChannelChanged(uint8_t slot, bool gone) override
    {
        if (gone)
            dropConv(slot); // chats are kept by slot: these were the old channel's
        dirtyChats = true;
    }
    void toast(const char *text) override;
    void onNotSent(uint32_t id) override;
    void onHeard(uint32_t id, uint8_t observers) override;
    void onRepeated(uint32_t id, uint8_t repeats, uint8_t farHops) override;
    void onRemoteLogin(const uint8_t key[6], bool ok, uint8_t perms) override;
    void onRemoteStatus(const uint8_t key[6], const RemoteStatus &s) override;
    void onRemoteNeighbours(const uint8_t key[6], uint16_t total, const RemoteNeighbour *n, int count) override;
    void onRemoteTelemetry(const uint8_t key[6], const uint8_t *lpp, int len) override;
    void onRemoteAccessList(const uint8_t key[6], const RemoteClient *c, int count) override;
    void onRemoteReply(const uint8_t key[6], const char *text) override;

    // the Chasqui team, for a device with its own team page (Hoptics Zero, and its TV). Null: this device has none
    Chasqui *team(void) { return chqLevel ? chq : nullptr; }
    void (*onTeamPage)(void) = nullptr; // opens that page in place of the shared one
    struct Tool { // something the device itself offers, listed under More with the keys that open it
        const char *name, *keys;
        void (*open)(void);
    };
    const Tool *tools = nullptr; // set before begin()
    int nTools = 0;
    // your own picture for the wallpaper, as RGB565 (set before begin()): false when there isn't one. Null: not offered
    bool (*ownPicture)(std::vector<uint8_t> &px, int32_t &w, int32_t &h) = nullptr;
    // the start-up splash was picked in Settings (Hoptics Zero): null when it's kept, else what to tell the user. Null: not offered
    const char *(*onSplash)(int pick) = nullptr;
    void setKeyNote(const char *t); // what the next key will be ("SYM", "CAPS"), in the status bar; "" nothing special
    void (*onReach)(uint32_t id) = nullptr; // opens a page that shows where a message you sent went (Hoptics Zero)
    bool teamPos(double &lat, double &lon); // where this radio is, as the team is told
    void teamAskHelp(void); // "Send NEED HELP?", in the shared box
    void teamSay(bool ok, const char *okText, const char *err) { chqSay(ok, okText, err); }
    static std::string dist(double km);     // in the units chosen on the More page
    bool asking(void) const;                // a question is on the screen: the keys are its
    bool ready(void) const { return awake && !lockObj; } // on and unlocked
    void stayAwake(void) { wake(); }                     // a key was used on that page
    lv_obj_t *root(void) { return scr; }

    enum Tab { T_HOME, T_MAP, T_LIVE, T_NODES, T_CHATS, T_MORE, T_COUNT };
    void selectTab(int t);
    // from another screen (the Zero's TV): a node's page, or a direct chat, opened here
    void showNode(const uint8_t key[6])
    {
        wake(); // asked from elsewhere: the screen comes on to show it (asleep, the page opened unseen)
        openNode(key);
    }
    void showChat(const ConvKey &k)
    {
        wake(); // asked from elsewhere: the screen comes on to show it
        openChat(k);
    }
    // unread messages for another screen (the Zero's TV dashboard), over the chats pick() accepts: direct and
    // channel counts, and the chat with the newest unread message
    struct Unread {
        unsigned dm = 0, chan = 0;
        std::string from;
    };
    Unread unreadWhere(bool (*pick)(const ConvKey &)) const;
    // the chats pick() accepts for another screen (the Zero's TV), newest first, at most max
    struct ChatPeek {
        ConvKey key;
        std::string title;
        unsigned unread = 0;
        uint32_t last = 0;
    };
    std::vector<ChatPeek> chatsWhere(bool (*pick)(const ConvKey &), size_t max) const;
    // a chat's newest lines (at most max, oldest first); read: shown there, so its unread count clears as if
    // opened here. False when there is no such chat
    struct PeekLine {
        std::string from, text;
        uint32_t time = 0;
        bool mine = false;
        std::string state; // yours: "sending...", "delivered"
    };
    // sends a message written there; false and err says why. The chat needn't exist yet
    static constexpr size_t kChatText = 140; // MeshCore's text limit
    bool chatSend(const ConvKey &k, const char *text, std::string &err);
    std::string chatTitleOf(const ConvKey &k) { return convTitle(k); }
    bool chatPeek(const ConvKey &k, size_t max, bool read, std::vector<PeekLine> &out);
    // a firmware update came in from the web page: asks on the screen before it is installed (Model::updateAnswer)
    void askUpdate(unsigned kb);
    void askUpdateGone(void); // nobody answered in time: the question goes
    // the web page's data as JSON: what the page doesn't have yet (contacts version, last packet and message numbers)
    // plus what the node adds (Model::webExtras)
    void webJson(std::string &out, uint32_t contactsHave, uint32_t packetsHave, uint32_t msgsHave, uint32_t histHave);
    void webSite(std::string &out);  // the site check's latest report, for the web page
    std::string webSiteRun(void);    // the web page asks for a site check
    void webChq(std::string &out);   // Chasqui for the web page's Team tab (never the team code)
    std::string webChqDo(uint8_t op, int num, const char *text, double la, double lo); // one of its actions (hxparse::ChqOp)
    std::string webSend(uint8_t channel, const char *text); // a channel message from the web page: JSON answer
    std::string webJoin(const char *name);                  // join a #channel from the web page: JSON answer
    // the node's name, radio and path hash size from the web page (nullptr / -1: unchanged), all or nothing
    std::string webSettings(const char *name, const Radio *radio, int hash, int feed = -1, const char *feedServer = nullptr,
                            const char *feedRegion = nullptr);
    // this node's advert from the web page: flood or zero hop, at most one flood a minute and one zero hop in 10 s
    std::string webAdvert(bool flood);
    bool isRoom(const ConvKey &k) const;                    // a direct chat with a room server
    std::string webPost(const uint8_t key[6], const char *text); // a post to a room server from the web page
    // managing a repeater / room server from the web page (hx_ui_remote.inc): one action, answered at once (JSON);
    // the answers arrive later and show in webRemoteJson()
    enum WebRemoteAction : uint8_t { WR_NONE, WR_LOGIN, WR_STATUS, WR_NEIGH, WR_ACL, WR_TELEM, WR_CMD, WR_CLOSE };
    std::string webRemote(uint8_t action, const uint8_t key[6], const char *text);
    void webRemoteJson(std::string &o);
    struct Remote;
    struct WebRemote;
    std::string bandWarning(const Radio &rd) const;          // empty when the radio fits the chosen country band
    lv_obj_t *bandInfo = nullptr;
    lv_obj_t *setVol = nullptr; // More > Sound > Volume
    // More: a hub of six categories, each opening its own page of cards (moreOpen = which one, -1 = the hub)
    enum MoreSec { M_RADIO, M_MESSAGES, M_CONNECT, M_SCREEN, M_LOCATION, M_SYSTEM, M_COUNT };
    void openMore(int s);
    void askApply(void); // the "Apply radio change?" box's Apply

  private:
    Model &m;
    // ---- chat history kept on the screen side
    struct Line {
        std::string from, text;
        uint32_t time = 0, id = 0;
        uint32_t seq = 0; // its number for the web page (which asks for what is newer)
        bool mine = false;
        uint8_t state = 0; // 0 none, 1 sending, 2 delivered (ACK), 3 no ACK, 4 sent (channels)
        int8_t hops = -1; // received: hops it took (-1 unknown, -2 came over the live feed); sent: observers that heard it
        uint8_t reps = 0, far = 0; // sent to a channel: copies heard back from repeaters, and the most hops one had travelled
        uint32_t web = 0; // set when a sent line's counts change, so the web page gets the line again (0: seq says it)
        // kept only while running (not saved): the last hop's signal, and for a direct message the wait for its ACK
        int8_t snr4 = -128; // -128 unknown
        uint32_t sentMs = 0, rttMs = 0;
    };
    struct Conv {
        ConvKey key;
        std::string title;
        std::vector<Line> lines;
        uint16_t unread = 0;
        uint32_t last = 0;
    };
    std::vector<Conv> convs;
    Conv &conv(const ConvKey &k);
    // kept across restarts (Model::saveData): written when the screen goes dark, 5 s after a new or deleted message
    // (at most once every 30 s, so a busy channel doesn't wear the flash), or 2 minutes after any smaller change
    uint32_t chatsChangedAt = 0; // lv tick of the first change not yet saved, 0 = saved
    uint32_t chatsSoonAt = 0;    // lv tick of the first new or deleted message not yet saved, 0 = none
    uint32_t chatsSavedAt = 0;   // lv tick of the last save, 0 = none yet
    void chatsChanged(bool soon = false);
    void saveChats(void);
    void loadChats(void);
    std::string convTitle(const ConvKey &k) const;

    // ---- live packets
    static constexpr int kLive = 48;
    Packet live[kLive];
    int liveHead = 0, liveCount = 0;
    uint16_t perMin[30] = {}; // packets per minute, last 30 minutes (newest last)
    uint32_t minuteStart = 0;

    // ---- widgets
    lv_obj_t *scr = nullptr, *status = nullptr, *stName = nullptr, *stRight = nullptr, *nav = nullptr, *content = nullptr;
    lv_obj_t *navBtn[T_COUNT] = {}, *navBadge = nullptr, *pages[T_COUNT] = {};
    lv_obj_t *toastBox = nullptr, *toastLbl = nullptr;
    uint32_t toastUntil = 0;
    int tab = T_HOME;

    // home
    lv_obj_t *hName = nullptr, *hSub = nullptr, *hTile[4] = {}, *hTileSub[4] = {}, *hChart = nullptr;
    lv_chart_series_t *hSer = nullptr;
    // this radio's own sensors, read every 30 s (home card and the web page)
    lv_obj_t *hEnvCard = nullptr, *hEnv = nullptr;
    std::vector<std::string> envLines;
    uint32_t envAt = 0;
    void envTick(void);
    void showEnv(void);
    // live
    lv_obj_t *liveList = nullptr, *liveEmpty = nullptr;
    bool dirtyLive = true;
    // nodes
    lv_obj_t *nodeList = nullptr, *nodeChips[7] = {}, *nodeEmpty = nullptr, *nodeMore = nullptr, *nodeFind = nullptr; // the "no nodes yet" note; "Show more"
    size_t nodeShown = 40;
    int nodeFilter = 0; // 0 all, 1 to 4 a type, 6 favourites (5 is the Find chip)
    bool dirtyContacts = true;
    uint32_t contactsSeen = 0xffffffff;
    // chats
    lv_obj_t *chatList = nullptr;
    bool dirtyChats = true;
    // overlays
    lv_obj_t *chatOv = nullptr, *chatTitle = nullptr, *chatMsgs = nullptr, *chatInput = nullptr, *chatRight = nullptr;
    // hold a message (or OK on it with the keys): what is known about it, and what can be done with it
    lv_obj_t *msgBox = nullptr, *msgCard = nullptr, *msgInfo = nullptr, *msgBtns = nullptr;
    uint32_t msgSeq = 0;      // the message the box is about
    uint8_t msgFrom[6] = {};  // its sender, when they are a contact
    bool msgFromKnown = false;
    bool keyClick = false;    // the CLICKED being handled came from a key, not a tap
    void openMsgMenu(uint32_t seq, bool showPath = false);
    // the route a received message came by, as this radio heard it: matched from the Live list when the message
    // arrives (kept while running, for the newest few)
    struct MsgPath {
        uint32_t seq = 0;
        uint8_t hops = 0, hashSize = 1;
        uint8_t path[16] = {};
    };
    static constexpr int kPaths = 32;
    MsgPath paths[kPaths];
    int pathsHead = 0;
    const MsgPath *pathFor(uint32_t seq) const;
    // senders whose messages are dropped: a contact by key (direct messages) and by name (channels, which carry only a
    // name). Kept across restarts.
    struct Blocked {
        bool hasKey = false;
        uint8_t key[6] = {};
        std::string name;
    };
    std::vector<Blocked> blocked;
    static constexpr size_t kMaxBlocked = 32;
    bool isBlocked(const ConvKey &conv, const char *from) const;
    void blockSender(const std::string &name, const uint8_t *key);
    void unblock(size_t i);
    void saveBlocked(void);
    void loadBlocked(void);
    lv_obj_t *blockList = nullptr; // Settings > Messages: who is blocked, each with Unblock
    void refreshBlocked(void);
    // More > Messages > Channels: join a #channel or a private one, leave one (a second press confirms)
    lv_obj_t *chanName = nullptr, *chanKeyIn = nullptr, *chanJoin = nullptr, *chanList = nullptr;
    std::string chanSig; // what chanList shows, so it's only built again when the channels change
    int chanArm = -1;    // the channel whose Leave was pressed once
    void buildChannels(lv_obj_t *parent);
    void refreshChannels(void);
    void joinFromFields(void);
    void leavePressed(int index);
    void armLeave(int index);
    int joined(const std::vector<uint8_t> &had, int slot); // after a join: a slot that was free starts with no old lines
    std::vector<uint8_t> channelSlots(void) const;
    void dropConv(uint8_t channel); // its lines go: the slot may be another channel's next
    void dropConv(const ConvKey &k);
    // Chats > Delete direct chats: the list shows only those, each deleted by pressing it twice
    bool dmDel = false, dmArmed = false;
    ConvKey dmArm;
    void dmDelMode(bool on);
    void dmDelPressed(const ConvKey &k);
    void newDirect(void); // to Nodes, showing people: pick one, then Message
    void closeMsgMenu(void);
    void msgAction(int a);
    ConvKey chatKey;
    bool chatOpen = false;
    // the last conversation a message came in on (tap its toast, or press R, to open it)
    ConvKey lastIn, toastConv;
    bool haveLastIn = false, toastIsMsg = false;
    lv_obj_t *nodeOv = nullptr, *nodeOvBody = nullptr;
    uint8_t nodeOvKey[6] = {};
    // the node page's telemetry: asked of nodeOvKey's node, its answer (Cayenne LPP as lines) shown on its page
    uint8_t ntKey[6] = {};
    uint32_t ntUntil = 0; // lv_tick_get() to give up at, 0: not asked
    bool ntHave = false;
    std::vector<std::string> ntLines;
    // stat details: a Home tile (or the top card, or the activity chart) opened full screen
    enum Stat { S_HEARD, S_REPEATERS, S_PACKETS, S_NOISE, S_RADIO, S_COUNT };
    lv_obj_t *statOv = nullptr, *statTitle = nullptr, *statBody = nullptr;
    int statOpen = -1;
    uint32_t statDrawn = 0;
    int16_t noiseHist[30] = {}; // noise floor at each minute, last 30 minutes (newest last, 0 = not known)
    // managing a repeater or room server (hx_ui_remote.inc): everything it keeps lives in Remote, made on open
    Remote *rm = nullptr;
    WebRemote *wr = nullptr;
    bool wrTakes(const uint8_t key[6], int ask) const;
    void wrTick(void);
    lv_obj_t *rmOv = nullptr, *rmTitle = nullptr, *rmTabs = nullptr, *rmBody = nullptr;
    // Chasqui, the team page (hx_ui_chasqui.inc): the engine, its page, the box it asks in, and its cards
    struct ChqHost;
    ChqHost *chqHost = nullptr;
    Chasqui *chq = nullptr;
    int chqLevel = 0; // Model::chasquiLevel(): 0 none, 1 compact, 2 full
    lv_obj_t *chqOv = nullptr, *chqTitle = nullptr, *chqBody = nullptr, *chqHead = nullptr, *chqHeadSub = nullptr;
    lv_obj_t *notifList = nullptr, *notifDefault = nullptr;
    std::string notifSig;
    lv_obj_t *chqStBtn[7] = {}, *chqHelpBtn = nullptr, *chqRollCard = nullptr, *chqRollTxt = nullptr, *chqRollBtn = nullptr;
    lv_obj_t *chqList = nullptr, *chqMarks = nullptr, *chqMarkList = nullptr;
    lv_obj_t *chqHome = nullptr, *chqHomeTxt = nullptr;
    lv_obj_t *chqOut = nullptr, *chqIn = nullptr, *chqName = nullptr, *chqCode = nullptr, *chqTeamLbl = nullptr, *chqCodeLbl = nullptr,
             *chqBeacon = nullptr, *chqPostSw = nullptr; // chqPostSw: only on a node that can be a command post
    lv_obj_t *chqBox = nullptr, *chqBoxTitle = nullptr, *chqBoxText = nullptr, *chqBoxYes = nullptr, *chqBoxNo = nullptr,
             *chqBoxKind = nullptr, *chqBoxLabel = nullptr, *chqBoxWhere = nullptr;
    // v2: quick reports, who answered your call for help, the two choices kept with the team
    lv_obj_t *chqQuickCard = nullptr, *chqQuickBtn[CHQ_QUICKS] = {}, *chqAckCard = nullptr, *chqAckTxt = nullptr, *chqAutoSw = nullptr,
             *chqRepSw = nullptr;
    uint32_t chqHeardSeen = 0, chqAutoSeen = 0, chqHelpDownAt = 0;
    int chqAckSeen = 0;
    bool chqHeld = false; // NEED HELP went by holding the button: the click that follows the release doesn't ask
    int chqAsk = 0; // what the box asks: one of ChqAsk
    enum ChqAsk { CA_NONE, CA_HELP, CA_ROLL, CA_ALARM, CA_LEAVE, CA_MARK };
    // Joining, creating and leaving each move a channel and then write flash three times. Done straight from the
    // button's event callback that is on top of LVGL's dispatch stack, and the filesystem's own frames overflow
    // loopTask (8 KB, and the heartbeat sees barely more than that free): the radio panics and comes back in the
    // team it was asked to leave. The callback only records the job here; chqTick does it on the next pass of the
    // main loop, where the stack is the loop's own.
    int chqDo = 0; // one of ChqDo
    enum ChqDo { CD_NONE, CD_LEAVE, CD_JOIN, CD_CREATE };
    char chqDoName[32] = {0}, chqDoCode[34] = {0};
    bool chqOpen = false;
    uint32_t chqDrawnVer = 0, chqDrawnAt = 0, chqHelpSeen = 0, chqHelpSounded = 0, chqSoundAt = 0, chqRollShown = 0;
    void chqStart(void);
    void chqTick(uint32_t t);
    void buildChq(void);
    void chqMoreCard(lv_obj_t *parent);
    void chqHomeCard(lv_obj_t *parent);
    void openChq(void);
    void closeChq(void);
    void chqRender(void);
    void chqRefreshMore(void);
    void chqRefreshHome(void);
    void chqAskBox(int kind);
    void chqAnswer(bool yes);
    void chqMapDraw(lv_layer_t *layer, int32_t ox, int32_t oy);
    void chqSay(bool ok, const char *okText, const char *err);
    // Reach (hx_ui_reach.inc): its page, made on open, and what this radio sent to the whole mesh with the copies it heard
    // of each (the live list is too short to count them on a busy mesh)
    struct Reach;
    struct RcSent {
        uint8_t hash[8] = {};
        uint32_t t = 0; // 0: an empty place
        PktType type = PktType::Other;
        uint8_t heard = 0, nBy = 0;
        hxr::Heard by[6]; // the routes of the copies
    };
    static constexpr int kRcSent = 12;
    RcSent rcSent[kRcSent];
    int rcSentAt = 0;
    bool rcDirty = false;
    Reach *rc = nullptr;
    ConvKey rcChat;          // the conversation Reach was opened from ("Where it went"): Back returns to it
    bool rcFromChat = false;
    lv_obj_t *rcOv = nullptr, *rcTitle = nullptr, *rcTabs = nullptr, *rcBody = nullptr;
    void buildReach(void);
    void openReach(const RcSent *s = nullptr);
    void closeReach(void);
    bool rcBack(void);
    void rcPacket(const Packet &pk);
    const RcSent *rcSentFor(const Line &l, bool dm) const;
    hxr::Place rcMe(void);
    bool rcMineOpen(void) const;
    void rcBuild(const uint8_t hash[8], hxr::Trip &t);
    void rcOpen(const uint8_t hash[8], PktType type, uint32_t at);
    void rcDraw(lv_event_t *e);
    void rcCaption(void);
    void rcPick(int by);
    void rcRender(void);
    void rcShow(int page);
    lv_obj_t *rcViewPage(void);
    void rcPacketsPage(void);
    void rcTestPage(void);
    void rcTestStart(void);
    void rcTestTick(uint32_t t);
    void rcHearsPage(void);
    void rcTracePage(void);
    void rcTraceSend(void);
    void rcWay(size_t i); // a repeater picked for the route, or taken out again
    bool rcView(void) const;
    const char *rcVerdict(void) const;
    void rcTick(uint32_t t);
    // keys on the menu (the rail in landscape, the tabs in portrait) instead of the page
    bool railFocus = false;
    // map: nodes at their positions, packets animated along their route, links learned from the paths
    lv_obj_t *stDot = nullptr, *appInfo = nullptr, *statFrom = nullptr;
    char keyNote[16] = "";
    lv_obj_t *mapObj = nullptr, *mapStrip = nullptr, *mapEmpty = nullptr;
    lv_timer_t *mapTimer = nullptr;
    // Web Mercator, as the street map's tiles are: world pixels at zoom level mapZ (256 << mapZ across)
    int mapZ = 12;
    double mapCX = 0, mapCY = 0; // the view's centre, in world pixels
    float mapKmPx = 0.1f;        // km per pixel at the centre (follows mapZ and mapCY)
    void mapScaleChanged(void);
    bool mapTiles(void) const;   // the street map is on (Settings > Map)
    bool mapFitted = false;
    std::string mapLast;            // the last packet's route, for the strip
    // settings
    lv_obj_t *setName = nullptr, *setPreset = nullptr, *setTx = nullptr, *setBt = nullptr, *setBtPin = nullptr,
             *setRepeat = nullptr, *setTheme = nullptr, *setBright = nullptr, *setKbBright = nullptr, *setAbout = nullptr;
    lv_obj_t *custFreq = nullptr, *custBw = nullptr, *custSf = nullptr, *custCr = nullptr, *custNote = nullptr;
    void loadCustom(void);
    void applyCustom(void);
    // the site check ("do I need a filter?", hx_sitecheck.h): asked by its button, run on the next loop so the
    // "Checking..." text is on the screen first
    lv_obj_t *siteHelp = nullptr, *siteHead = nullptr, *siteOut = nullptr, *siteWhy = nullptr, *siteBtn = nullptr;
    void siteSays(const char *head, const char *advice = "", const char *why = "");
    uint32_t siteShown = 0; // the report version on the card
    void runSiteCheck(void);
    void showSiteCheck(void);
    bool loadingSettings = false;
    // the keyed settings (Model::getSetting): one row each, hidden when the radio doesn't have it
    struct SetRow {
        const char *key = nullptr; // "ui:..." = the screen's own pref
        const int16_t *vals = nullptr; // dropdown: the value of each option; nullptr = a switch
        int nvals = 0;
        lv_obj_t *row = nullptr, *ctl = nullptr;
    };
    std::vector<SetRow> setRows;
    lv_obj_t *moreHub = nullptr, *moreSec[M_COUNT] = {}, *moreTile[M_COUNT] = {}, *moreSum[M_COUNT][2] = {};
    int moreOpen = -1;
    lv_obj_t *quickTile[4] = {}, *quickSw[4] = {}; // Wi-Fi, Bluetooth, GPS, Sound: a tap flips, a hold opens the page
    void refreshMoreHub(void);
    lv_obj_t *askBox = nullptr, *askTitle = nullptr, *askText = nullptr, *askYes = nullptr; // "Apply radio change?", "Install update?"
    bool askIsUpdate = false;
    Radio askRadio{};
    void askRadioChange(const Radio &rd);
    void askCancel(void);
    lv_obj_t *setScope = nullptr, *setPin = nullptr;
    lv_obj_t *battNow = nullptr, *battReset = nullptr; // the battery's reading, and undoing its calibration
    // Wi-Fi and the street map (Settings)
    lv_obj_t *wfSwitch = nullptr, *wfStatus = nullptr, *wfList = nullptr, *wfSsid = nullptr, *wfPass = nullptr;
    lv_obj_t *mapRingsSw = nullptr, *mapTilesSw = nullptr, *mapSaved = nullptr;
    lv_obj_t *feedSw = nullptr, *feedStatus = nullptr, *feedUrl = nullptr, *feedArea = nullptr; // the live feed
    lv_obj_t *webSw = nullptr, *webStatus = nullptr, *webPin = nullptr;     // the web page
    uint32_t pktSeq = 0, lineSeq = 0;
    void feedServerFromField(void);
    int wfListSeen = -3; // the scan result the list shows
    void wifiConnectFromFields(void);
    void buildNotif(lv_obj_t *parent);       // More > Messages: which channels may pop a message up
    void refreshNotif(void);                 // its per-channel rows, after the channels change
    int channelNotif(const ConvKey &k) const; // 0 every message, 1 only mentions of this node, 2 nothing
    void addSetting(lv_obj_t *parent, const char *key, const char *label, const char *opts, const int16_t *vals, int nvals,
                    const char *help = nullptr);
    bool readSetting(const char *key, int32_t &v) const;
    bool writeSetting(const char *key, int32_t v);
    void localTime(uint32_t t, struct tm &out) const;
    void loadUnits(void);

    // power / keys
    bool awake = true, keysUsed = false;
    uint32_t lastInput = 0, lastTick = 0, lastSlow = 0;
    uint32_t lastTyped = 0; // the keyboard light (T-Deck): last key typed, and the level it is set to (-1 not yet)
    int keyLight = -1;
    bool mapPanMode = false; // on the Map: the d-pad pans instead of moving between controls (the map key toggles it)
    void keyLightTick(uint32_t t);
    lv_group_t *group = nullptr;

    // build
    void build(void);
    lv_obj_t *makePage(void);
    lv_obj_t *overlay(const char *title, lv_obj_t **titleOut, lv_event_cb_t back);
    void buildHome(lv_obj_t *p);
    void buildLive(lv_obj_t *p);
    void buildNodes(lv_obj_t *p);
    void buildChats(lv_obj_t *p);
    void buildMap(lv_obj_t *p);
    void buildMore(lv_obj_t *p);
    void buildChatOverlay(void);
    void buildNodeOverlay(void);
    void buildStatOverlay(void);
    void buildRemoteOverlay(void);

    // refresh
    void refreshStatus(void);
    void refreshHome(void);
    void refreshLive(void);
    void refreshNodes(void);
    bool finding(void) const; // the search on Nodes is open
    void openFind(void);
    void closeFind(void);
    void refreshChats(void);
    void refreshSettings(void);
    void refreshWifi(void);
    void renderChat(void);
    void appendBubble(const Line &l);
    // a chat shows its newest kChatShown messages (the rest behind a button): building all 60 bubbles took most of
    // a second on the radios, each time a message was sent or confirmed
    static constexpr size_t kChatShown = 15;
    bool chatShowAll = false;
    lv_obj_t *chatEarlier = nullptr;
    void addLine(const Line &l);    // one new message: its bubble only
    void updateLine(const Line &l); // its status changed: that bubble's last line only
    void bubbleMeta(const Line &l, char *out, size_t n, lv_color_t &col);

    // actions
    void openChat(const ConvKey &k);
    void closeChat(void);
    void sendFromInput(void);
    // sends, and adds it to the conversation (shown: the text the chat shows instead, for a Chasqui line)
    uint32_t sendLine(const ConvKey &key, const char *text, const char *shown = nullptr);
    void keepLine(const ConvKey &key, const char *text, const char *shown, uint32_t id);
    const char *whyNotSent(const ConvKey &k) const;
    static std::string sentState(const Line &l, bool dm);
    void openNode(const uint8_t key[6]);
    void closeNode(void);
    void nodeTelemetry(void); // ask the open node page's node for its telemetry
    void ntTick(void);        // ...and give up on it when no answer came
    void ntShow(void);        // the node page again with it, when that page is in front
    void mapShowAt(int32_t lat, int32_t lon); // the Map tab, centred on a place
    void openStat(int s);
    void renderStat(void);
    void closeStat(void);
    void openRemote(const uint8_t key[6]);
    void closeRemote(void);
    void rmLogin(void);
    void rmAsk(int what);
    void rmCommand(const std::string &text, int row = -1, bool set = false, const std::string &value = "");
    void rmPump(void);
    void rmAnswer(const char *text);
    void rmTick(void);
    void rmRender(void);
    lv_obj_t *rmLoginPage(const std::string &typed);
    void rmStatusPage(void);
    void rmHeardPage(void);
    void rmSettingsPage(void);
    lv_obj_t *rmConsolePage(const std::string &typed);
    void rmReadAll(void);
    void rmReadProgress(void);
    void rmShowValue(int i);
    void rmConsoleChanged(void);
    lv_obj_t *rmTypingTarget(void) const;
    void rmShowPage(int p);
    void rmFree(void);
    void setRail(bool on);
    void mapFit(void);
    void mapCentre(void);
    void mapZoom(float factor);
    void mapPan(int dx, int dy);
    // Settings > Location: my position picked on the map (the cross in its middle) or typed, instead of the GPS's
    bool mapPick = false;
    lv_obj_t *mapPickBtn = nullptr, *pinInfo = nullptr, *pinText = nullptr, *pinBack = nullptr;
    void buildPin(lv_obj_t *card);
    void refreshPin(void);
    void pinOnMap(void);
    void pinPickEnd(bool set);
    void pinTyped(void);
    void buildPinTop(lv_obj_t *c);
    lv_obj_t *chanKeyRow = nullptr, *chanKeyBtn = nullptr; // the private channel's key: shown when asked for
    void chanKeyShow(bool on);
    bool pinSet(int32_t lat, int32_t lon);
    void mapPacket(const Packet &pk);
    void mapDraw(lv_event_t *e);
    void mapTap(lv_point_t pt);
    void refreshMapStrip(void);
    bool mapXY(int32_t lat, int32_t lon, int32_t &x, int32_t &y) const;
    bool flightPlace(struct MapFlight &f) const; // a packet line's stops on the screen, kept per view
    void goBack(void);
    void wake(void);
    // wallpaper (a boot picture, dimmed toward the theme's background, in PSRAM) and the lock screen
    lv_image_dsc_t wpDsc = {};
    uint16_t *wpBuf = nullptr;
    int wpPic = -1, wpTheme = -1;
    const lv_image_dsc_t *wallpaper(void);
    lv_image_dsc_t lockDsc = {}; // the lock screen's: a theme's own picture undimmed, only while it is locked
    uint16_t *lockBuf = nullptr;
    lv_obj_t *lockObj = nullptr, *lockTime = nullptr, *lockDate = nullptr, *lockInfo = nullptr;
    void lock(void);
    void unlock(void);
    void refreshLock(void);
    void refocus(lv_obj_t *prefer = nullptr);
    lv_obj_t *nearest(lv_obj_t *from, uint32_t k) const;
    lv_obj_t *topOverlay(void) const;
    void applyTheme(int t);

    // on-screen keyboard, on boards without one: opens when a text field is tapped
    lv_obj_t *kb = nullptr, *kbLifted = nullptr;
    int32_t kbHeight(void) const;

  public:
    // helpers used by the static event callbacks
    void navClicked(int t)
    {
        if (t == T_MORE && tab == T_MORE && moreOpen >= 0)
            return openMore(-1); // More again, deep in a category: back to the six
        selectTab(t);
    }
    bool kbNeeded(void) const { return !m.hasKeyboard(); }
    void kbShow(lv_obj_t *ta);
    void kbHide(void);
    bool kbFor(lv_obj_t *ta) const; // the keyboard is open, typing into ta
    bool chqSend(int channel, const char *wire, const char *shown); // a Chasqui line out (hx_ui_chasqui.inc)
    bool isTeamChannel(int channel) const { return chq && chqLevel && chq->on() && chq->channel() == channel; }
    friend struct HarnessAccess; // desktop screenshot harness only
};

} // namespace hx
