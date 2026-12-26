// Hoptics Zero: Reach, where your packets go. Keeps a log of what this radio sent, who was heard passing it on (from the
// radio alone), and what a CoreScope server's observers reported (asked through reach.py, only when the page needs it
// and only a server the owner picked: none is set to begin with). The sums match Hoptics Scope's (reachlib.js).
// No screen code here. Everything from the radio or a server is outside input. MIT licence, see LICENSE.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace hz
{
class ZeroModel;

using PacketId = std::array<uint8_t, 8>; // MeshCore's packet hash, the same everywhere the packet goes
std::string idHex(const PacketId &h);     // "0123456789abcdef"

void aes128(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]);
// the packet hash a channel message will have, worked out as MeshCore's sendGroupMessage makes it
bool channelTextId(const uint8_t secret[16], uint32_t ts, const char *sender, const char *text, size_t len, PacketId &out);

struct Spot {
    double lat = 0, lon = 0;
    bool ok = false; // a place was shared, in range, not 0,0
    static Spot of(double la, double lo);
};
double kmApart(const Spot &a, const Spot &b);     // -1 when either is unknown
int bearingTo(const Spot &a, const Spot &b);      // degrees, 0 north

// a copy of a packet as somebody heard it, with the repeaters that carried it there
struct Report {
    std::string who, name, region; // observer key (12 hex digits); "" for this radio
    Spot at;
    double snr = 0;
    bool hasSnr = false;
    std::vector<std::string> path; // hop codes, upper-case hex, first repeater first
};
struct Place {
    std::string name, key; // key: the first 12 hex digits, "" unknown
    Spot at;
};
struct Places { // what a hop code could be
    std::vector<Place> list;
    bool sure = false;
    int n = 0; // how many there are (list may hold fewer)
};
// what a server knows of one packet
struct PacketInfo {
    int type = -1;
    bool flood = true;
    std::vector<Report> reports;
    std::map<std::string, Places> places;
    Place origin; // adverts: who sent it
};

struct Hop {
    std::string code, name;
    Spot at;
    int d = 1, up = -1; // steps from the sender; the hop before it (index), -1: straight from the sender
    bool guess = true;  // the code fits more than one repeater
};
struct Watcher { // an observer that got it
    std::string key, name, region;
    Spot at;
    std::vector<std::string> path; // its shortest route
    bool direct = false, hasSnr = false;
    double snr = 0, km = -1;
};
struct Trip {
    std::vector<Hop> hops;
    std::vector<Watcher> watchers; // farthest first
    int depth = 0;
    int codeBytes = 0;
    double farKm = -1; // the farthest place that isn't a guess
    int hop(const std::string &code) const; // index, -1
    int direct() const;                     // radios known to have heard the sender itself
};
using Look = std::function<Places(const std::string &code)>;
Trip follow(const std::vector<Report> &reports, const Look &look, const Spot &from);

double snrLimit(int sf); // the weakest SNR LoRa can still read at this spreading factor
struct Verdict {
    enum Tone { GOOD, WARN, BAD } tone = BAD;
    std::string title;
    std::vector<std::string> tips;
    bool tested = true; // false: nothing was sent, or it couldn't be followed, so there are no figures
};
Verdict judge(const Trip &t, int sf, bool server);

// one line of reach.py's answer at a time; anything malformed is skipped
struct ReachAnswer {
    std::string error, note;
    PacketInfo packet;
    bool gotPacket = false;
    std::vector<std::string> adverts; // packet hashes
    struct Link {
        Place who;
        uint32_t they = 0, we = 0; // they hear the node, the node hears them (packets)
        bool observer = false;
    };
    std::vector<Link> links;
    int days = 0;
    std::set<std::string> codes; // different ones in the routes so far
    void line(const std::string &l);
    void text(const std::string &all);
};

struct ReachServer {
    const char *area, *name, *host;
};
extern const ReachServer kReachServers[];
extern const int kReachServerCount;
bool hostOk(const std::string &h); // a plain host name, nothing else

class Reach
{
  public:
    enum Kind : uint8_t { CHANNEL, DIRECT, ADVERT };
    struct Sent {
        uint32_t no = 0, id = 0, t = 0; // its number here, the chat line's id (0: none, or the phone app's), when
        Kind kind = CHANNEL;
        std::string what, text; // "#test", "Hilltop Base"...; the message
        PacketId hash{};
        bool known = false;     // hash is set
        bool flood = true;      // false: sent along a set route, so nobody it passed is named
        uint8_t dst = 0;        // DIRECT: the first byte of who it's to
        uint32_t sentMs = 0;
        uint16_t copies = 0;
        uint8_t far = 0;
        std::vector<Report> echoes; // copies this radio heard, one per route
        PacketInfo info;
        bool asked = false; // info holds a server's answer
        std::string error;  // why it doesn't
        mutable int nHops = -1, nWatch = 0; // counted(): how many repeaters and observers, -1 not worked out yet
        int firstHops() const; // different repeaters heard passing it on straight from this radio
    };
    struct Test {
        enum State { IDLE, READY, LISTEN, HEARD, DONE } state = IDLE;
        std::string name;    // the node tested
        std::string key;     // its public key, 64 hex digits
        bool self = true;
        uint32_t no = 0;     // the Sent it follows, 0 none yet
        uint32_t until = 0;  // ms
        std::string note;
        std::vector<std::string> before; // adverts the server already had
        bool haveBefore = false, base = false, // base: the server said which adverts it had, so a new one can be told
             asked = false; // asked: this radio's advert is on its way out
        Sent other;          // another node's advert, followed as if it were a Sent
    };
    struct Leg {
        std::string from, to;
        double snr = 0;
        bool has = false;
    };
    struct Trace {
        enum State { IDLE, WAIT, DONE, LOST } state = IDLE;
        std::vector<std::string> codes; // the route out, hop codes
        std::vector<uint8_t> path;      // as it was sent, out and back
        std::vector<Leg> legs;
        uint32_t tag = 0, until = 0, at = 0;
    };
    struct Past { // a finished test, to compare the next one with
        std::string name;
        uint32_t t = 0;
        int direct = 0, repeats = 0, watchers = 0;
        double km = -1;
    };

    explicit Reach(ZeroModel &m);
    ~Reach();
    // from the model: a command that went to the radio, a packet heard, a trace that came back
    void onRefused(); // the radio didn't take what onSent was just told of
    void onSent(const std::vector<uint8_t> &frame, uint32_t id);
    void onHeard(const uint8_t *raw, size_t len, int snr4);
    void onTrace(uint32_t tag, uint8_t flags, const uint8_t *path, size_t pathLen, const int8_t *snrs, size_t n);

    const std::deque<Sent> &log() const { return sent; } // newest first
    const Sent *byNo(uint32_t no) const;
    const Sent *byChatId(uint32_t id) const;
    uint32_t version() const { return ver; } // goes up when anything changed

    const std::string &server() const { return host; } // "" none
    std::string serverName() const;
    bool setServer(const std::string &h); // "" turns it off

    void ask(uint32_t no, bool again = false); // look a packet up on the server
    bool asking() const { return job.kind != Job::NONE; }
    bool askingFor(uint32_t no) const;
    void askLinks();
    const ReachAnswer &links() const { return linkAns; }
    bool linksReady() const { return linksAt != 0; }

    bool startTest(std::string key64 = "", std::string name = ""); // "": this radio
    void stopTest();
    const Test &test() const { return tst; }
    Verdict verdict(int sf) const; // of the test that has ended
    const Sent *testSent() const;
    const std::vector<Past> &past() const { return pasts; }
    const Past *before() const; // the test before this one, of the same node

    bool startTrace(const std::vector<std::string> &codes, std::string &err);
    const Trace &trace() const { return trc; }
    int traceBytes() const; // the bytes a trace names each repeater with

    Trip trip(const Sent &s, bool places = true) const; // places false: only who, not where
    const Sent &counted(const Sent &s) const;            // with nHops and nWatch set: cheap, for a whole list
    Spot here() const; // this radio's place: its GPS, else what its adverts carry
    Places look(const PacketInfo *info, const std::string &code) const;
    void poll(uint32_t ms);
    void pollFds(std::vector<int> &out) const;

    std::string helper; // the reach.py to run (tests point it elsewhere)

  private:
    struct Job {
        enum Kind { NONE, PACKET, LINKS, ADVERTS, BEFORE } kind = NONE;
        uint32_t no = 0, since = 0;
        int pid = -1, fd = -1;
        std::string out;
    };
    bool run(Job::Kind k, const std::vector<std::string> &args, uint32_t no);
    void finished(const std::string &out, bool ok);
    void endJob();
    Sent &add(Kind k, uint32_t id);
    Sent *find(uint32_t no);
    void testPoll(uint32_t ms);
    void testDone();
    void loadPast();
    void savePast() const;
    std::string selfKey() const;
    ZeroModel &model;
    std::deque<Sent> sent;
    uint32_t nextNo = 1, ver = 1, nowMs = 0;
    std::string host;
    Job job;
    ReachAnswer linkAns;
    uint32_t linksAt = 0;
    Test tst;
    uint32_t tstPollAt = 0, lastTraceAt = 0;
    bool traced = false;
    uint32_t lastNo = 0; // what onSent added last, 0 nothing
    Trace trc;
    std::vector<Past> pasts;
};
} // namespace hz
