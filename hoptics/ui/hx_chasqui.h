// Hoptics Chasqui, the runner's side: a team picture over the mesh only (no internet). The Hoptics P4 Console is the
// command post; runners on Hoptics-MC handhelds share their status and position, answer roll calls and call for help.
// Messages are chq_fmt.h (kept identical to the console's copy), one line each on a private MeshCore channel whose
// 128-bit key is the team code. Nothing is sent unless the user taps something, or switched the position beacon on.
// No LVGL here: the screens (hx_ui_chasqui.inc) and the host tests (harness/chasqui) both drive it. Main loop only.
// MIT licence, see LICENSE.
#pragma once
#include "chq_fmt.h"
#include <cstddef>
#include <cstdint>
#include <string>

namespace hx
{
// what the engine needs from the radio and the screens
class ChasquiHost
{
  public:
    virtual ~ChasquiHost() {}
    virtual uint32_t ms() = 0;                                     // a millisecond tick (wraps)
    virtual const char *myName() = 0;                              // this node's name
    virtual bool myPos(double &lat, double &lon) = 0;              // the GPS fix, false: none
    virtual int findChannel(const char *name, int from) = 0;       // the first slot >= from with this name, -1 none
    // add a private channel: its slot; -1 no free slot, -2 a channel with that name (and another key) is there,
    // -3 a key no team may use (all zeros, Public's, or one another channel already has)
    virtual int addChannel(const char *name, const uint8_t key[16]) = 0;
    // a channel's key fingerprint (the start of SHA-256 of it: tells the team's channel from another of the same
    // name, and tells nothing about the key); false: no such channel
    virtual bool channelPrint(int index, uint8_t out[4]) = 0;
    virtual bool removeChannel(int index) = 0;
    virtual bool channelCode(int index, char out[34]) = 0;         // a private 128-bit channel's key as a team code
    // send one line on a channel; shown: how the chat shows it (the wire text read as words)
    virtual bool send(int index, const char *wire, const char *shown) = 0;
    virtual bool airtime(uint32_t &ms) = 0;                        // receive + transmit airtime so far (ms)
    virtual bool save(const std::string &data) = 0;
    virtual bool load(std::string &data) = 0;
    virtual void random(uint8_t *out, size_t n) = 0;               // the hardware RNG
};

class Chasqui
{
  public:
    static constexpr int kRunners = 24, kMarks = 32;
    static constexpr uint32_t kGapMs = 3000, kPosGapMs = 20000, kAlarmGapMs = 60000;
    struct Runner {
        char name[32];
        uint8_t st;                // ST_*
        bool hasPos, help;
        double lat, lon;
        uint32_t seenMs, posMs;    // ticks of its last message, of its last position
        int8_t hops;               // -1 unknown
        uint16_t ansSeq;           // the last roll call it answered (0 none)
        uint32_t alarmMs;          // when its NEED HELP last sounded the alarm (0 never)
        char note[CHQ_NOTE];
    };
    struct Mark {
        char owner[32], id[4], label[25];
        uint8_t kind;              // MK_*
        double lat, lon;
        uint32_t ms;
        bool mine;
    };
    struct Roll {
        uint16_t seq;              // 0: none yet
        char from[32];
        uint32_t ms;
        bool answered, open;       // open: waiting for this runner's answer on the screen
        uint32_t count;            // goes up with each new roll call (a new number, or a new sender)
    };

    explicit Chasqui(ChasquiHost &h) : h(h) {}
    void begin(void); // loads the team (name, beacon, status)

    // ---- team
    bool on(void) const { return team_[0] != 0; }
    const char *team(void) const { return team_; }
    int channel(void) const { return chan; } // -1: in a team but its channel is gone (removed from an app)
    bool join(const char *name, const char *code, char *err, size_t n);
    void leave(void);
    bool code(char out[34]) const;

    // ---- in: a channel message (text without "Name: "). True: a Chasqui line on the team channel, read as words
    // in shown, and its type (CQ_*) in type. The sender's name is a claim inside the team: anyone with the code can
    // send as any name. viaNet: it came over the internet feed, not the radio: shown as words, nothing more (the team
    // picture is the mesh's alone)
    bool onMessage(int channel, const char *from, const char *text, int8_t hops, bool viaNet, char *shown, size_t n,
                   int *type = nullptr);
    bool describe(int channel, const char *text, char *shown, size_t n) const; // same words, nothing recorded

    // ---- out: true = sent; false and err says why (no team, too soon, no GPS fix...)
    bool setStatus(int st, char *err, size_t n);
    bool sharePos(char *err, size_t n);
    bool help(const char *note, char *err, size_t n);
    bool answerRoll(char *err, size_t n);
    void dismissRoll(void) { roll_.open = false, ver++; }
    bool mark(int kind, double lat, double lon, const char *label, char *err, size_t n);
    bool unmark(const char *id, char *err, size_t n); // your own markers only
    bool quick(int i, char *err, size_t n);           // quick report i (quickAt), with the position if there is a fix
    void setBeacon(uint8_t minutes);                  // 0 (off), kSmart, 5, 10 or 15
    uint8_t beacon(void) const { return beaconMin; }
    static constexpr uint8_t kSmart = 1;              // the beacon when you've moved 150 m (a minute apart), else 15 min
    // ---- v2 settings (kept with the team): answer a roll call by itself after a minute (off unless chosen), and
    // send NEED HELP again every 30 s, three times at most, until someone answers it (on unless switched off)
    bool autoAnswer(void) const { return autoAns; }
    void setAutoAnswer(bool on) { autoAns = on, save(), ver++; }
    bool repeatHelp(void) const { return helpRep; }
    void setRepeatHelp(bool on) { helpRep = on, save(), ver++; }
    // ---- your call for help: who answered it (^K ACK / ENRT), and the command post's HEARD for you
    int helpAnswers(void) const { return nAck; }
    const char *helpAnswer(int i) const { return i >= 0 && i < nAck ? ack[i] : ""; } // "Command post has your call", "Rosa is on the way"
    uint32_t heardCount(void) const { return heardN; } // goes up with each ^K HEARD for this radio
    uint32_t autoAnswered(void) const { return autoN; } // goes up each time a roll call was answered by itself
    // ---- the team's quick reports (^U from the command post, or chq_fmt.h's defaults)
    int quickCount(void) const { return nq; }
    const chq_quick_t &quickAt(int i) const { return quick_[i < 0 || i >= nq ? 0 : i]; }
    uint8_t myStatus(void) const { return mySt; }
    // the status buttons' names: the command post's (^L, kept with the team) or the tokens. S1-S3 are only offered
    // once the command post has named them
    const char *stName(int st) const { return chq_st_name(labels_, st); }
    bool stOffered(int st) const { return st >= 0 && st < ST_N && st != ST_HELP && (st < ST_S1 || stName(st) != CHQ_ST[st]); }
    void tick(void); // often: finds the team channel, the beacon

    // ---- read
    int runnerCount(void) const { return nr; }
    const Runner &runner(int i) const { return r[order[i]]; } // HELP first, then the most recently heard
    int markCount(void) const { return nm; }
    const Mark &markAt(int i) const { return mk[i]; }
    const Roll &roll(void) const { return roll_; }
    uint32_t helpCount(void) const { return helpN; } // NEED HELP calls received (a change = a new alarm)
    const char *lastHelp(void) const { return helpFrom; }
    uint32_t version(void) const { return ver; }     // changes with anything above
    bool busy(void) const { return busyPct > 25; }   // the channel is busy: the beacon waits twice as long

    // distance (km) and bearing (degrees from north) between two points
    static void distBearing(double la1, double lo1, double la2, double lo2, double &km, int &deg);
    static bool nameOk(const char *t); // a team name: 1-23 bytes of printable text, not starting with '#'

  private:
    ChasquiHost &h;
    char team_[24] = {};
    uint8_t print_[4] = {}; // the team channel's key fingerprint
    char labels_[CHQ_LABELS][CHQ_LABEL + 1] = {}; // the status buttons' names from the command post
    int chan = -1;
    uint8_t mySt = ST_OK, beaconMin = 0;
    Runner r[kRunners] = {};
    uint8_t order[kRunners] = {};
    int nr = 0;
    Mark mk[kMarks] = {};
    int nm = 0;
    Roll roll_ = {};
    struct Answered {
        uint16_t seq;
        char from[32];
    } answered_[4] = {}; // the last roll calls answered: one answer each, even when two command posts interleave
    int answeredAt = 0;
    uint32_t helpN = 0, ver = 0;
    char helpFrom[32] = {};
    uint32_t lastSend = 0, lastPos = 0, lastFind = 0, beaconAt = 0, busyAt = 0, busyAir = 0;
    bool sent = false, posSent = false, busyHave = false;
    // v2
    chq_quick_t quick_[CHQ_QUICKS] = {}, qPend[CHQ_QUICKS] = {};
    int nq = 0;
    uint8_t qPendTotal = 0, qPendMask = 0;
    bool autoAns = false, helpRep = true, helpOn = false;
    char helpLine[128] = {};
    uint32_t helpAt = 0, heardN = 0, autoN = 0;
    int helpTries = 0, nAck = 0;
    char ack[3][48] = {};
    double posLa = 0, posLo = 0; // where the last position went from (the smart beacon)
    bool posHave = false;
    uint32_t smartAt = 0;
    void ackAdd(const char *t);
    void defaults(void);
    uint8_t busyPct = 0;
    void save(void);
    void sortRunners(void);
    Runner *runnerFor(const char *name, bool help);
    void named(const chq_msg_t &m, char *shown, size_t n) const;
    int find(void); // the team channel's slot now: its name and its key fingerprint, -1 if it's gone
    void markPut(const char *owner, const char *id, int kind, double la, double lo, const char *label, bool mine);
    void markDel(const char *owner, const char *id);
    bool canSend(char *err, size_t n);
    bool out(const char *wire, char *err, size_t n);
};
} // namespace hx
