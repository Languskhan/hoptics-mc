// Hoptics Chasqui: a team picture over the mesh only (no internet). A command post (the Hoptics P4 Console, Hoptics
// Scope, or Hoptics Zero with its command post mode on) leads the team; runners on Hoptics-MC handhelds share their
// status and position, answer roll calls and call for help. This is the runner's side everywhere, and the command
// post's on a host that is postCapable(): the same rules and gaps as the console's chasqui.cpp.
// Messages are chq_fmt.h (kept identical to the console's copy), one line each on a private MeshCore channel whose
// 128-bit key is the team code. Nothing is sent unless the user taps something, or switched the position beacon on
// (a command post also greets each new runner by itself, as the console does).
// No LVGL here: the screens (hx_ui_chasqui.inc) and the host tests (harness/chasqui) both drive it. Main loop only.
// MIT licence, see LICENSE.
#pragma once
#include "chq_fmt.h"
#include <new>
#include <cstddef>
#include <cstdint>
#include <memory>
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
    // ---- a command post (Hoptics Zero). A device that can't be one leaves these as they are and pays nothing for it
    virtual bool postCapable() { return false; }
    virtual bool savePost(const std::string &data) { (void)data; return false; } // its own file: roles, markers, who was greeted; a runner's, only the markers it placed
    virtual bool loadPost(std::string &data) { (void)data; return false; }
    virtual void dayLog(const char *who, const char *text) { (void)who, (void)text; } // the ops log's day file
};

class Chasqui
{
  public:
    static constexpr int kRunners = 24, kMarks = 32, kMyMarks = 16; // kMyMarks: placed by hand; quick reports add 8 at most
    static constexpr uint32_t kGapMs = 3000, kPosGapMs = 20000, kAlarmGapMs = 60000;
    // the command post's gaps, the console's: a roll call a minute, asking again 30 s, its own lines 10 s apart, the
    // team's settings for newcomers 10 minutes apart, and at most 10 messages a minute, 1 s apart
    static constexpr uint32_t kRollGapMs = 60000, kAgainGapMs = 30000, kAutoGapMs = 10000, kCfgGapMs = 600000;
    static constexpr int kPerMinute = 10, kLog = 96, kQueue = 32;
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
        bool post;                 // sent a roll call: a command post, not a runner who owes an answer
        bool acked;                // this command post answered their call for help
        bool going;                // you told them you're on the way
        char by[24];               // a teammate on the way to them ("" none)
        uint8_t role;              // RL_* (a command post's own label, never sent)
    };
    enum { RL_NONE = 0, RL_LEAD, RL_MEDIC, RL_SWEEP, RL_DRIVER, RL_N };
    enum { LG_POS = 0, LG_STAT, LG_HELP, LG_ROLL, LG_ANS, LG_MARK, LG_REPORT, LG_TEAM };
    struct Log {
        uint32_t ms;
        uint8_t kind;              // LG_*
        char who[24], text[80];
        char owner[32], id[4];     // the marker it is about (markAt()), "" none
    };
    struct Mark {
        char owner[32], id[4], label[25];
        uint8_t kind;              // MK_*
        double lat, lon;
        uint32_t ms;
        bool mine;
        bool going;                // yours, to be taken off everyone's map (clearMarks)
        bool old;                  // from the saved file: placed before the restart, and ms is only the start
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
    // a teammate's marker, off this screen only: nothing is sent, and it is back if they send it again. False: not there
    bool hideMark(const char *owner, const char *id);
    bool calling(void) const { return helpOn; }                 // your call for help is open: it repeats by itself
    bool callSent(void) const { return helpOn && helpTries; }   // ... and has gone out at least once
    int clearMarks(void); // every marker: teammates' are hidden here at once, your own come off everyone's map one by one
                          // (tick() sends each removal). Returns how many of your own are on their way out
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
    bool onMyWay(const char *name, char *err, size_t n); // ^K ENRT: you're going to a teammate who called for help
    uint8_t myStatus(void) const { return mySt; }

    // ---- the command post (only where the host is postCapable(); elsewhere these refuse)
    bool postCapable(void) const { return p != nullptr; }
    bool post(void) const { return p && p->on && on(); }  // this radio is one of the team's command posts
    bool owns(void) const { return post() && p->own; }    // it created the team: it names the buttons and the reports
    bool create(const char *name, char *err, size_t n);   // a new team: a random key, this radio its command post
    void setPost(bool on);                                // a team that was joined: act as a command post, or a runner
    bool rollCall(char *err, size_t n);                   // one a minute
    bool askAgain(char *err, size_t n);                   // the same roll call, by name, for those who haven't answered
    uint16_t rollSeq(void) const { return p ? p->seq : 0; } // the team's latest roll call, whoever sent it (0 none)
    int rollTotal(void) const;                            // runners asked (command posts aren't)
    int rollMissing(void) const;                          // of those, not answered yet
    bool answered(const Runner &u) const { return p && p->seq && u.ansSeq == p->seq; }
    bool answerHelp(const char *name, char *err, size_t n); // ^K ACK: you have their call for help
    void setRole(const char *name, uint8_t role);
    static const char *roleName(uint8_t role);
    const char *label(int slot) const { return slot >= 0 && slot < CHQ_LABELS ? labels_[slot] : ""; }
    bool setLabels(const char in[CHQ_LABELS][CHQ_LABEL + 1], char *err, size_t n);
    bool setQuicks(const chq_quick_t *in, int count, char *err, size_t n);
    int logCount(void) const { return p ? p->ln : 0; }
    const Log &logAt(int i) const { return p->log[(p->lh - 1 - i + 2 * kLog) % kLog]; } // newest first; i < logCount()
    int queued(void) const { return p ? p->qn : 0; }      // lines waiting to go out by themselves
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
    const Mark *markFor(const char *owner, const char *id) const; // null: gone
    const Roll &roll(void) const { return roll_; }
    static constexpr uint32_t kOldPosMs = 15 * 60000u;
    bool oldPos(const Runner &u) const { return u.hasPos && h.ms() - u.posMs >= kOldPosMs; } // where they were, not where they are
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
    int clearLeft = 0;       // after a call for help: how often the new status still goes again (a lost "OK" leaves you red)
    uint32_t clearAt = 0, clearWait = 0, autoWait = 0;
    uint32_t jitter(uint32_t most); // 0 to most ms: so a team's radios don't all send at the same moment
    int helpTries = 0, nAck = 0;
    char ack[3][48] = {};
    double posLa = 0, posLo = 0; // where the last position went from (the smart beacon)
    bool posHave = false;
    uint32_t smartAt = 0;
    // the command post's part, there only when the host can be one
    struct Post {
        bool on = false, own = false, dirty = false;
        uint16_t seq = 0;
        uint32_t rollAt = 0, againAt = 0, cfgAt = 0, autoAt = 0, saveAt = 0;
        bool rolled = false, again = false, cfg = false, autoSent = false, lastAuto = false;
        struct Role {
            char name[32];
            uint8_t role;
        } roles[kRunners] = {};
        int nroles = 0;
        char greet[kRunners][32] = {};
        int ngreet = 0;
        char q[kQueue][150] = {};
        int qh = 0, qn = 0;
        Log log[kLog] = {};
        int lh = 0, ln = 0;
        uint32_t hist[kPerMinute] = {}; // when the last messages went out
        int hh = 0, hn = 0;
        // as new, where it is: "*p = Post{}" builds a whole second one on the stack first, 17 KB of a 16 KB stack, and
        // every radio restarted on leaving, joining or creating a team
        void clear(void)
        {
            this->~Post();
            new (this) Post;
        }
    };
    std::unique_ptr<Post> p;
    bool begin(const char *name, const uint8_t key[16], bool own, char *err, size_t n);
    void logAdd(uint8_t kind, const char *who, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
    void logMark(const char *owner, const char *id); // the line just logged is about this marker
    void push(const char *line);
    void sendCfg(void);
    void greetNew(const char *who);
    bool named(void) const;       // the team has names of its own for the status buttons
    bool quickCustom(void) const; // ... and quick reports
    void savePost(void);
    void loadPost(void);
    void postTick(uint32_t now);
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
    bool canSend(char *err, size_t n, bool urgent = false); // urgent: a call for help waits for no gap
    bool out(const char *wire, char *err, size_t n);
};
} // namespace hx
