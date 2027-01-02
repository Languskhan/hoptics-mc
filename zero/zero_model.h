// Hoptics Zero: hx::Model on Linux. The radio is a MeshCore companion reached over a link (hx_link.h); the
// screens' own data (chat history, ui prefs) lives in the data directory. MIT licence, see LICENSE.
#pragma once
#include "zero_appgate.h"
#include "hx_gps.h"
#include "hx_link.h"
#include "hx_mt.h"
#include "hx_model.h"
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#define HZ_VERSION "0.16.17-beta" // the one place the version is set (build.sh reads it for the Download page)

namespace hz
{

class ZeroModel : public hx::Model
{
  public:
    explicit ZeroModel(std::string dataDir);
    ~ZeroModel() override;
    void addLink(const std::string &name, const std::string &target); // the first one added drives the screens
    void setGps(const std::string &dev) { gps.reset(new Gps(dev)); }
    void setPacketLog(bool on) { logOn = on; }
    // every packet any radio heard (the dashboard): kind is the packet type's name (Meshtastic: its port, e.g. POSITION)
    // every packet any radio heard; raw, rawLen: its bytes as heard (MeshCore's log; null otherwise), only for the call
    std::function<void(const hx::Packet &, const char *via, const char *kind, const uint8_t *raw, size_t rawLen)> packetTap;
    // a command that went out to the radio (a message, an advert), whoever asked for it (the screens or the phone app);
    // id: the chat line's, 0 from the app. And a trace that came back: its route's hop codes and the SNR at each step
    std::function<void(const std::vector<uint8_t> &frame, uint32_t id)> sentTap;
    std::function<void()> refusedTap; // the radio refused what sentTap was last told of
    std::function<void(uint32_t tag, uint8_t flags, const uint8_t *path, size_t pathLen, const int8_t *snrs, size_t n)> traceTap;
    // the phone-app relay: serve the companion protocol on this port so the MeshCore app and the screens share the
    // radio. lan: accept private-network addresses (else this Zero only). false: the port couldn't be opened
    bool listenApp(int port, bool lan);
    // a phone app at an address that is new: 0 none, else ask on the screen and answer for that address
    uint32_t appAsking() const { return gate.asking(); }
    void appAnswer(uint32_t ip, bool yes);
    void setUi(hx::Ui *u) { ui = u; }
    void poll(uint32_t ms);
    void pollFds(std::vector<int> &out) const;
    bool radioUp() const override { return !links.empty() && links[0]->up(); }
    static constexpr uint8_t kMtChan = 40; // the Meshtastic primary channel in the chat list: past MeshCore's 40 slots (0-39)
    static bool isMeshtastic(const hx::ConvKey &k) // a Meshtastic chat: a DM with an "MT" contact, or kMtChan
    {
        return k.dm ? (k.key[0] == 'M' && k.key[1] == 'T') : k.channel == kMtChan;
    }
    const char *linkSummary(); // "cap: up  usb0: down"
    // radios configured but not connected (names), "" when all are up. droppedOnly: only those that were up at some
    // point since start (one never plugged in isn't an alarm)
    std::string linksDown(bool meshtastic, bool droppedOnly = false) const;

    // hx::Model
    hx::Role role() const override { return hx::Role::Companion; }
    const char *nodeName() const override { return self.name; }
    void pubKey(uint8_t out[32]) const override { memcpy(out, self.pub, 32); }
    const char *firmwareVersion() const override { return fwVersion; }
    const char *boardName() const override { return "M5Stack Cardputer Zero"; }
    uint32_t now() const override;
    int batteryPercent() const override;
    uint16_t batteryMv() const override;
    bool appConnected() const override { return appFd >= 0; }
    bool gpsFix(int32_t &lat, int32_t &lon) const override;
    int gpsSatellites(bool &on, bool &fix) const override;
    hx::Radio radio() const override { return self.radio; }
    hx::Stats stats() const override { return st; }
    // the MeshCore radio's time spent receiving packets (whole seconds, as ms), from the same stats frame as its
    // transmit time; 0xFFFFFFFF: not reported (yet, or by this firmware)
    uint32_t rxAirtimeMs() const { return rxAirMs; }
    size_t contactCount() const override { return contacts.size() + mtNodes.size(); }
    bool contactAt(size_t i, hx::Contact &out) const override;
    bool findContact(const uint8_t key[6], hx::Contact &out) const override;
    size_t channelCount() const override { return mtLinks.empty() ? maxChannels : (size_t)kMtChan + 1; }
    bool channelAt(size_t i, hx::Channel &out) const override;
    uint32_t contactsVersion() const override { return cver; }
    uint32_t sendText(const hx::ConvKey &to, const char *text) override;
    bool sendAdvert(bool flood) override;
    bool resetPath(const uint8_t key[6]) override;
    bool setNodeName(const char *name) override;
    bool setRadio(const hx::Radio &r) override;
    bool bluetoothEnabled() const override { return false; }
    uint32_t bluetoothPin() const override { return 0; }
    bool setBluetooth(bool) override { return false; }
    bool repeatEnabled() const override { return clientRepeat; }
    bool setRepeat(bool on) override;
    bool getSetting(const char *key, int32_t &value) const override;
    bool setSetting(const char *key, int32_t value) override;
    bool contactKeyHex(const uint8_t key[6], char out[65]) const override;
    int joinHashChannel(const char *name) override;
    int addPrivateChannel(const char *name, const uint8_t key[16]) override;
    bool removeChannel(uint8_t index) override;
    bool channelPrint(uint8_t index, uint8_t out[4]) const override;
    bool channelTeamCode(uint8_t index, char out[34]) const override;
    int chasquiLevel() const override { return 2; }   // Chasqui: markers, teammates on the map
    bool chasquiPost() const override { return true; } // and the Zero can be the team's command post
    bool canPinPosition() const override { return true; }
    bool pinnedPosition(int32_t &lat, int32_t &lon) const override { return uiPref("pos_pin", 0) && selfPosition(lat, lon); }
    bool pinPosition(int32_t lat, int32_t lon) override;
    void unpinPosition() override;
    bool fixedPosition(int32_t &lat, int32_t &lon) const override { return selfPosition(lat, lon); }
    void teamLog(const char *who, const char *text) override;
    bool channelRemovable(uint8_t index) const override { return index < 40; } // not the Meshtastic chat
    void randomBytes(uint8_t *out, size_t n) override; // getrandom(): the kernel's generator
    // remote admin of a repeater or room server, through the companion (CMD_SEND_LOGIN / _STATUS_REQ / _BINARY_REQ)
    uint32_t remoteLogin(const uint8_t key[6], const char *password) override;
    uint32_t remoteStatus(const uint8_t key[6]) override;
    uint32_t remoteNeighbours(const uint8_t key[6]) override;
    uint32_t remoteTelemetry(const uint8_t key[6]) override;
    uint32_t remoteAccessList(const uint8_t key[6]) override;
    uint32_t remoteCommand(const uint8_t key[6], const char *cmd) override;
    int noiseHistory(int16_t *out, int max) const override;
    int noiseTimeline(int16_t *out, int max) const; // a slot every 5 minutes, newest last; 0 where none was taken
    bool saveData(const char *name, const std::string &data) override;
    bool loadData(const char *name, std::string &out) const override;
    int uiPref(const char *key, int def) const override;
    void setUiPref(const char *key, int value) override;
    void setBacklight(uint8_t level) override;
    bool hasKeyboard() const override { return true; }

    // the Zero's tools (zero_tools)
    bool bluetoothSupported() const override { return false; }
    bool appAddress(char *out, size_t n) const override;
    bool tilesSupported() const override { return true; }
    bool hasLog() const override { return false; }
    bool siteTests() const override { return false; }
    bool contactSaved(const uint8_t key[6]) const override;
    bool addContact(const uint8_t key[6]) override;
    bool canFavourite(const uint8_t key[6]) const override;
    bool setFavourite(const uint8_t key[6], bool on) override;
    bool savedPassword(const uint8_t key[6], char *out, size_t n) const override;
    void savePassword(const uint8_t key[6], const char *password) override;
    bool addContactKey(const uint8_t pub[32], const char *name, uint8_t type); // a MeshCore contact from a QR code
    int addChannelKey(const char *name, const uint8_t secret[16]);              // a channel from a QR code: its slot, -1
    bool sendTrace(uint32_t tag, uint8_t flags, const std::vector<uint8_t> &path); // one packet along exactly this route
    bool channelSecret(uint8_t index, uint8_t out[16]) const;                      // false: no such channel
    void repeated(uint32_t id, uint8_t copies, uint8_t far); // a message we sent was heard passed on: its line says so
    int channelByName(const char *name) const;                                  // -1: not joined
    // the MeshCore radio's own position (what its adverts carry, from its self info); false when none is set
    bool selfPosition(int32_t &lat, int32_t &lon) const
    {
        if (!self.lat && !self.lon)
            return false;
        lat = self.lat, lon = self.lon;
        return true;
    }
    uint32_t meshtasticSelf() const { return mtSelf; }                          // the attached node's number, 0 unknown
    bool meshtasticUp() const;                                                  // a Meshtastic radio is connected
    const MtStats &meshtasticStats() const { return mtStats; }                  // its own numbers (telemetry)
    size_t meshtasticNodes() const { return mtNodes.size(); }
    std::vector<std::string> serialPorts() const;                                // ports the radios use (not to flash)

    // for tests: our advertised position and Meshtastic node number as the radios would report them, and a Meshtastic
    // node as its radio would list it
    void selfForTest(int32_t lat, int32_t lon, uint32_t mtNum) { self.lat = lat, self.lon = lon, mtSelf = mtNum; }
    void keyForTest(const uint8_t pub[32]) { memcpy(self.pub, pub, 32); }
    void mtNodeForTest(const MtNodeInfo &ni) { onMtNode(0, ni); }
    // for tests: the radio's stats as its stats frame would set them (noise floor dBm, transmit time ms)
    void statsForTest(int16_t noiseFloor, uint32_t airtimeTxMs, uint32_t rxMs = 0xFFFFFFFFu)
    {
        st.noiseFloor = noiseFloor, st.airtimeTxMs = airtimeTxMs, rxAirMs = rxMs;
    }
    // for tests: as if the start command (or, with autoadd, the auto-add query) were waiting for its answer
    void awaitForTest(bool autoadd) { inFlight = true, flightKind = autoadd ? K_AUTOADD : K_START; }
    // for tests: as if a remote-admin request (kind: 1 login, 2 status, 3 neighbours, 4 telemetry, 5 access list) to
    // node key were waiting, with the tag its RESP_SENT gave
    void remoteAwaitForTest(uint8_t kind, const uint8_t key[6], uint32_t tag)
    {
        rq = RemoteAsk();
        rq.kind = kind, rq.tag = tag, rq.tagKnown = true, rq.until = nowMs + 60000;
        memcpy(rq.key, key, 6);
    }
    bool remoteWaitingForTest() const { return rq.kind != 0; }
    // for tests: as if a CMD_SET_RADIO_PARAMS with this repeat byte were waiting for its answer; what's queued
    void radioInFlightForTest(bool repeat)
    {
        inFlight = true, flightKind = K_RADIO, flightId = repeat ? 1 : 0;
        flightFrame = {11, 0x08, 0xE0, 0x0D, 0x00, 0x24, 0xF4, 0x00, 0x00, 11, 5, (uint8_t)(repeat ? 1 : 0)};
    }
    size_t queuedForTest() const { return q.size(); }
    std::vector<uint8_t> queuedFrameForTest(size_t i) const { return i < q.size() ? q[i].frame : std::vector<uint8_t>(); }
    // for tests: feed a frame as if it came from link i
    void injectFrame(size_t link, const uint8_t *p, size_t n) { onFrame(link, p, n); }
    // for tests: raw bytes as if they came from Meshtastic radio i (framing included)
    void injectMt(size_t link, const uint8_t *p, size_t n)
    {
        if (link < mtLinks.size())
            mtLinks[link]->feed(p, n);
    }

  private:
    struct Full {
        hx::Contact c;
        uint8_t pub[32] = {};
        bool saved = true; // in the radio's own list (false: only heard)
    };
    // a favourite waiting for the contact as the radio has it now: the change goes back with everything else unchanged
    struct Fav {
        uint8_t pub[32];
        bool on;
        uint32_t until;
    };
    std::vector<Fav> favs;
    struct ChannelSlot {
        char name[32] = {};
        uint8_t secret[16] = {};
        bool set = false;
    };
    enum Kind : uint8_t { K_DEVQ, K_START, K_CONTACTS, K_CONTACT, K_CHANNEL, K_SYNC, K_STATS, K_DM, K_CHAN, K_OK, K_SETCHAN, K_APP, K_AUTOADD, K_REMOTE, K_RADIO, K_DELCHAN };
    struct Cmd {
        std::vector<uint8_t> frame;
        Kind kind;
        uint32_t id = 0; // K_DM / K_CHAN: the screen's id; K_CHANNEL / K_SETCHAN / K_DELCHAN: the slot
    };
    struct PendingAck {
        uint32_t ack, id, deadline;
    };
    struct Self {
        char name[32] = "Cardputer Zero";
        uint8_t pub[32] = {};
        hx::Radio radio;
        int32_t lat = 0, lon = 0; // the position the radio's adverts carry (degrees * 1e6); 0,0: none set
    };
    uint32_t rxAirMs = 0xFFFFFFFFu; // see rxAirtimeMs()
    // the radio's other settings, as its self info gives them (CMD_SET_OTHER_PARAMS sets them all at once)
    struct Other {
        uint8_t multiAcks = 0, locPolicy = 0, telemetry = 0, manualAdd = 0;
        bool known = false;
    };
    Other other;
    uint8_t autoCfg = 0, autoHops = 0; // its contact auto-add config (CMD_GET_AUTOADD_CONFIG), when it has one
    bool autoKnown = false;
    uint32_t posSentAt = 0; // when the GPS position last went to the radio (0: send the next fix)
    void sendOther();
    void sendAutoAdd();
    void pushPosition(uint32_t ms);

    void onFrame(size_t link, const uint8_t *p, size_t n);
    void onMessageFrame(Reader &r, uint8_t code);
    void logPacket(const hx::Packet &pk, const std::string &via, const char *kind = nullptr);
    const uint8_t *tapRaw = nullptr; // the packet being logged, as heard (set around logPacket's call only)
    size_t tapRawLen = 0;
    void appPoll();
    void appSend(const uint8_t *p, size_t n);
    void appClose();
    void onState(size_t link, bool up);
    void queue(Kind k, std::vector<uint8_t> f, uint32_t id = 0);
    void pump(uint32_t ms);
    void done(); // the command in flight got its answer
    void parseContact(Reader &r, bool saved = true);
    Full *byPrefix(const uint8_t key[6]);
    const Full *byPrefix(const uint8_t key[6]) const;
    Full *repeaterByHash(const uint8_t *h, size_t n); // the one repeater whose key starts with h (none if 0 or 2+)
    void requestAll();
    std::string path(const char *name) const;
    void loadPrefs();
    void savePrefs() const;

    std::string dir;
    std::vector<std::unique_ptr<CompanionLink>> links;
    std::string summary;
    hx::Ui *ui = nullptr;
    Self self;
    char fwVersion[64] = "Hoptics Zero " HZ_VERSION;
    uint8_t maxChannels = 8;
    bool clientRepeat = false;
    int32_t hashMode = -1;
    std::vector<Full> contacts;
    std::vector<Full> incoming; // a contact list being received
    ChannelSlot channels[40];
    uint32_t cver = 1;
    mutable std::map<std::string, bool> everUp; // each radio link: up at some point since start
    hx::Stats st;
    std::deque<Cmd> q;
    bool flightTapped = false, inFlight = false;
    Kind flightKind = K_OK;
    uint32_t flightId = 0, flightAt = 0, nowMs = 0;
    uint32_t nextId = 1, statsAt = 0, noiseAt = 0;
    std::vector<PendingAck> acks;
    // the one remote-admin request waiting for its answer (the screen asks one at a time)
    struct RemoteAsk {
        uint8_t kind = 0; // R_... in zero_model.cpp, 0: none
        uint8_t key[6] = {};
        uint32_t tag = 0;      // from RESP_SENT: a binary answer carries it
        bool tagKnown = false; // RESP_SENT came back
        uint32_t until = 0;    // nowMs: give up after this
    };
    RemoteAsk rq;
    std::vector<uint8_t> flightFrame; // the K_RADIO frame in flight: sent again without repeat if refused
    void sendRadioParams(uint32_t freq, uint32_t bw, uint8_t sf, uint8_t cr, bool repeat);
    uint32_t cliTs = 0; // the last command line's time: the next one is always later
    uint32_t remoteSend(const uint8_t key[6], uint8_t kind, uint8_t cmd, const uint8_t *req, size_t len);
    uint32_t remoteWait(int hops) const; // ms
    void onRemoteFrame(uint8_t code, const uint8_t *p, size_t n);
    int16_t noise[288] = {};
    int noiseN = 0;
    std::map<std::string, int> prefs;
    std::unique_ptr<Gps> gps;
    // Meshtastic radios (their primary channel is chat slot kMtChan)
    std::vector<std::unique_ptr<MtLink>> mtLinks;
    // Meshtastic nodes are listed with the MeshCore contacts: key "MT" + node number, so they show in Nodes, on the
    // Map, and get their own direct chats
    struct MtNode {
        hx::Contact c;
        uint32_t num = 0;
        uint8_t link = 0;
    };
    std::vector<MtNode> mtNodes;
    std::vector<PendingAck> mtAcks; // DMs to Meshtastic nodes waiting for their ROUTING_APP answer
    uint32_t mtSelf = 0;
    MtStats mtStats;
    static void mtKey(uint32_t num, uint8_t out[6]);
    MtNode *mtFind(uint32_t num);
    const MtNode *mtByKey(const uint8_t key[6]) const;
    MtNode *mtUpsert(uint32_t num, size_t link);
    void onMtPacket(size_t link, const MtPacket &p);
    void onMtNode(size_t link, const MtNodeInfo &n);
    bool logOn = true;
    FILE *logF = nullptr;
    long logDay = -1;
    size_t logBytes = 0;
    int appListen = -1, appFd = -1;
    bool appLan = false;
    int appPort = 0;
    Framer appFramer{'<', true};
    AppGate gate;
    struct AppWait {
        int fd;
        uint32_t ip, since;
    };
    std::vector<AppWait> appWaits; // connected, not let in yet
    void appDoor();
    std::vector<uint8_t> appOut;
    std::vector<std::vector<uint8_t>> appIn; // commands from the app, waiting for the queue
    std::vector<uint8_t> appFrame;           // the app command in flight
    uint8_t appVer = 3;                      // the app's protocol version: before 3, messages come without their SNR
    // messages for the app. The Zero fetches every message itself and keeps a copy here until the app asks, so one
    // that was away gets what it missed, and one that has gone quiet never holds up the Zero's own
    std::deque<std::vector<uint8_t>> appBox;
    void appKeep(const uint8_t *p, size_t n);
    void appFetch();   // the app's "next message", answered from appBox
    void appAnswered(); // the app wrote in a chat: it has been read
    void appChanged(); // the app changed something on the radio: read it back
    void again(Kind k, std::vector<uint8_t> f, uint32_t id = 0); // queued, unless the same is waiting already
};

} // namespace hz
