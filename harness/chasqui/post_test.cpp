// Chasqui's command post (hoptics/ui/hx_chasqui.cpp on a host that can be one: Hoptics Zero), under ASan/UBSan: the
// console's rules and gaps, what it sends by itself, what it keeps, other command posts, and hostile input.
#include "hx_chasqui.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
using hx::Chasqui;

struct Host : hx::ChasquiHost {
    uint32_t t = 0xFFFF0000u; // near the wrap: every gap must survive it
    bool capable = true, sendOk = true;
    std::vector<std::string> ch = std::vector<std::string>(6), sent, day;
    uint8_t keys[6][16] = {};
    std::string file, postFile;
    int postSaves = 0;
    uint32_t ms() override { return t; }
    const char *myName() override { return "Zero"; }
    bool myPos(double &a, double &b) override { a = 38.68, b = -121.18; return true; }
    int findChannel(const char *n, int from) override { for (size_t i = from < 0 ? 0 : from; i < ch.size(); i++) if (ch[i] == n) return (int)i; return -1; }
    int addChannel(const char *n, const uint8_t k[16]) override { for (size_t i = 0; i < ch.size(); i++) if (ch[i].empty()) { ch[i] = n; memcpy(keys[i], k, 16); return (int)i; } return -1; }
    bool channelPrint(int i, uint8_t out[4]) override { if (i < 0 || i >= 6 || ch[i].empty()) return false; memcpy(out, keys[i], 4); return true; }
    bool removeChannel(int i) override { ch[i].clear(); return true; }
    bool channelCode(int i, char out[34]) override { chq_code_make(keys[i], out); return true; }
    bool send(int, const char *w, const char *) override { if (sendOk) sent.push_back(w); return sendOk; }
    bool airtime(uint32_t &) override { return false; }
    bool save(const std::string &d) override { file = d; return true; }
    bool load(std::string &d) override { d = file; return !d.empty(); }
    void random(uint8_t *o, size_t n) override { for (size_t i = 0; i < n; i++) o[i] = (uint8_t)rand(); }
    bool postCapable() override { return capable; }
    bool savePost(const std::string &d) override { postFile = d, postSaves++; return true; }
    bool loadPost(std::string &d) override { d = postFile; return !d.empty(); }
    void dayLog(const char *w, const char *x) override { day.push_back(std::string(w) + "\t" + x); }
};
static char err[96], sh[160];
static void in(Chasqui &c, const char *who, const char *t) { c.onMessage(c.channel(), who, t, 1, false, sh, sizeof sh); }
static const Chasqui::Runner &by(Chasqui &c, const char *n) { for (int i = 0; i < c.runnerCount(); i++) if (!strcmp(c.runner(i).name, n)) return c.runner(i); static Chasqui::Runner none{}; return none; }
#define E err, sizeof err

int main()
{
    uint8_t key[16]; for (int i = 0; i < 16; i++) key[i] = (uint8_t)(i * 37 + 5);
    char code[34]; chq_code_make(key, code);
    { // a handheld can't be a command post, and sends nothing by itself
        Host h; h.capable = false; Chasqui c(h); c.begin(); CHECK(c.join("Ridge", code, E));
        CHECK(!c.create("X", E) && !c.rollCall(E) && !c.askAgain(E) && !c.answerHelp("Kai", E)); c.setPost(true); c.setRole("Kai", 1);
        CHECK(!c.post() && !c.owns() && !c.logCount() && h.postFile.empty());
        in(c, "Kai", "^S OK"); for (int i = 0; i < 60; i++) h.t += 1000, c.tick();
        CHECK(h.sent.empty());
        // on the way (^K ENRT) works from any radio, once for each call
        CHECK(!c.onMyWay("Kai", E) && !c.onMyWay(nullptr, E)); in(c, "Kai", "^H - ankle");
        CHECK(c.onMyWay("Kai", E) && h.sent.back() == "^K ENRT Kai"); h.t += 5000; CHECK(!c.onMyWay("Kai", E));
        in(c, "Kai", "^H - ankle"); CHECK(by(c, "Kai").going); // the same call again
        in(c, "Lena", "^K ENRT Kai"); CHECK(!strcmp(by(c, "Kai").by, "Lena"));
        in(c, "Kai", "^S OK"); CHECK(!by(c, "Kai").going && !by(c, "Kai").by[0]);
        in(c, "Kai", "^H -"); CHECK(c.onMyWay("Kai", E)); // a new call
    }
    { // create, greet, roll call, ask again, answer a call for help, another command post, names and reports, restart
        Host h; Chasqui c(h); c.begin(); h.ch[2] = "Taken";
        CHECK(!c.create("#x", E) && !c.create(" ", E) && !c.create("Taken", E));
        CHECK(c.create(" Ridge ", E) && c.post() && c.owns() && !strcmp(c.team(), "Ridge")); CHECK(!c.create("Two", E));
        char cd[34]; uint8_t k2[16]; CHECK(c.code(cd) && chq_code_parse(cd, k2) && !memcmp(k2, h.keys[c.channel()], 16));
        CHECK(!c.askAgain(E));
        in(c, "Kai", "^P 38.70120,-121.18050 MOVE"); in(c, "Lena", "^S OK"); CHECK(h.sent.empty());
        c.tick(); CHECK(h.sent.size() == 1 && h.sent[0] == "^K HEARD Kai");
        h.t += 9999; c.tick(); CHECK(h.sent.size() == 1); h.t += 1; c.tick(); CHECK(h.sent.size() == 2 && h.sent[1] == "^K HEARD Lena");
        CHECK(!c.rollCall(E)); h.t += 1000; CHECK(c.rollCall(E) && h.sent.back() == "^R 1"); // a tap waits 1 s behind it, not 3
        CHECK(c.rollTotal() == 2 && c.rollMissing() == 2); h.t += 3000; CHECK(!c.rollCall(E));
        in(c, "Kai", "^A 1 OK"); CHECK(c.rollMissing() == 1 && c.answered(by(c, "Kai")) && !c.answered(by(c, "Lena")));
        CHECK(c.askAgain(E) && h.sent.back() == "^R 1 Lena"); h.t += 29999; CHECK(!c.askAgain(E)); h.t += 1; CHECK(c.askAgain(E));
        in(c, "Lena", "^A 1 OK"); h.t += 31000; CHECK(!c.askAgain(E));
        CHECK(!c.answerHelp("Kai", E)); in(c, "Kai", "^H - fell"); CHECK(c.answerHelp("Kai", E) && h.sent.back() == "^K ACK Kai");
        in(c, "Kai", "^H - fell"); CHECK(by(c, "Kai").acked); in(c, "Kai", "^S OK"); CHECK(!by(c, "Kai").acked);
        const size_t n = h.sent.size();
        in(c, "Console", "^R 57"); CHECK(c.rollSeq() == 57 && c.rollTotal() == 2 && c.rollMissing() == 2 && !c.roll().open);
        h.t += 60000; c.tick(); CHECK(h.sent.size() == n); // a command post isn't greeted
        CHECK(c.rollCall(E) && h.sent.back() == "^R 58"); in(c, "Console", "^R 999"); h.t += 60000; CHECK(c.rollCall(E) && h.sent.back() == "^R 1");
        const char nm[CHQ_LABELS][CHQ_LABEL + 1] = {"SAFE", " EN ROUTE", "", "", "AT CP", "", ""}, no[CHQ_LABELS][CHQ_LABEL + 1] = {"A|B"};
        h.t += 60000; CHECK(c.setLabels(nm, E) && !c.setLabels(no, E) && c.stOffered(ST_S1)); c.tick(); CHECK(h.sent.back() == "^L SAFE|EN ROUTE|||AT CP||");
        in(c, "Mallory", "^L X|X|X|X|X|X|X"); in(c, "Mallory", "^U 1/1 BAD=Go home"); CHECK(!strcmp(c.stName(ST_OK), "SAFE") && c.quickCount() == CHQ_QUICKS);
        chq_quick_t q[2] = {{"WATER", "Need water"}, {"WATER", "Again"}}; CHECK(!c.setQuicks(q, 2, E) && !c.setQuicks(q, 0, E) && !c.setQuicks(q, 9, E) && !c.setQuicks(nullptr, 1, E));
        q[1] = {"bad", "x"}; CHECK(!c.setQuicks(q, 2, E)); q[1] = {"FUEL", "a=b"}; CHECK(!c.setQuicks(q, 2, E)); q[1] = {"FUEL", "Need fuel"}; CHECK(c.setQuicks(q, 2, E));
        c.setRole("Kai", Chasqui::RL_MEDIC); c.setRole("Kai", 77); CHECK(by(c, "Kai").role == Chasqui::RL_MEDIC);
        h.t += 11000; c.tick(); CHECK(h.sent.back() == "^U 1/2 WATER=Need water|FUEL=Need fuel"); h.t += 60000;
        CHECK(c.mark(MK_WATER, 38.7, -121.2, "Spring", E)); h.t += 6000; c.tick(); CHECK(c.logCount() && !h.day.empty());
        Chasqui d(h); d.begin(); CHECK(d.post() && d.owns() && d.rollSeq() == c.rollSeq() && d.markCount() == 1 && d.markAt(0).mine && d.quickCount() == 2);
        const size_t n0 = h.sent.size(); in(d, "Kai", "^S OK"); CHECK(by(d, "Kai").role == Chasqui::RL_MEDIC && !d.queued());
        in(d, "Zoe", "^S OK"); CHECK(d.queued() == 3); for (int i = 0; i < 25; i++) h.t += 1000, d.tick(); // and the team's settings, 10 s apart
        CHECK(h.sent.size() == n0 + 3 && h.sent[n0] == "^K HEARD Zoe" && !h.sent[n0 + 1].rfind("^L ", 0) && !h.sent[n0 + 2].rfind("^U 1/2 ", 0));
        in(d, "Yan", "^S OK"); CHECK(d.queued() == 1); // not the settings again within 10 minutes
        h.sendOk = false; h.t += 20000; d.tick(); CHECK(d.queued() == 1); h.sendOk = true; d.tick(); CHECK(!d.queued()); // a busy radio: later
        d.setPost(false); CHECK(!d.post() && !d.rollCall(E)); in(d, "Console", "^R 60"); CHECK(d.roll().open && d.answerRoll(E) == false);
        h.t += 4000; CHECK(d.answerRoll(E)); d.leave(); CHECK(h.postFile.empty() && !d.post());
    }
    { // joined, then made a command post: the creator's names count; ten messages a minute at most; few writes
        Host h; Chasqui c(h); c.begin(); CHECK(c.join("Ridge", code, E) && !c.post()); c.setPost(true); CHECK(c.post() && !c.owns());
        in(c, "Console", "^L SAFE||||||"); const char nm[CHQ_LABELS][CHQ_LABEL + 1] = {"NO"}; CHECK(!strcmp(c.stName(ST_OK), "SAFE") && !c.setLabels(nm, E));
        for (int i = 0; i < 200; i++) in(c, ("Bot " + std::to_string(i)).c_str(), "^S OK");
        CHECK(c.queued() <= Chasqui::kQueue); h.postSaves = 0;
        for (int i = 0; i < 59; i++) h.t += 1000, c.setStatus(i % 2 ? ST_OK : ST_MOVE, E), in(c, "Kai", "^M abc CP 38.1,-121.1"), c.tick();
        CHECK(h.sent.size() == 10 && h.postSaves <= 12);
    }
    { // the log knows which marker a line is about; a teammate's can be hidden here, with nothing sent
        Host h; Chasqui c(h); c.begin(); c.create("Ridge", E); h.t += 6000;
        CHECK(c.mark(MK_WATER, 38.7, -121.2, "Spring", E) && c.logAt(0).id[0] && c.markFor(c.logAt(0).owner, c.logAt(0).id) == &c.markAt(0));
        in(c, "Kai", "^M abc CP 38.1,-121.1 gate"); in(c, "Rosa", "^M abc HAZ 38.2,-121.1");
        CHECK(c.markCount() == 3 && !strcmp(c.logAt(1).owner, "Kai") && !strcmp(c.logAt(1).id, "abc"));
        const size_t sent = h.sent.size();
        CHECK(!c.hideMark(c.markAt(0).owner, c.markAt(0).id) && !c.hideMark("Kai", "zzz") && !c.hideMark(nullptr, nullptr) && c.markCount() == 3); // your own is unmark()'s
        CHECK(c.hideMark(c.markAt(1).owner, c.markAt(1).id) && c.markCount() == 2 && !c.markFor("Kai", "abc") && c.markFor("Rosa", "abc") && h.sent.size() == sent);
        CHECK(!c.logAt(0).id[0]); // a line about nothing on the map
        in(c, "Kai", "^M abc CP 38.1,-121.1 gate"); CHECK(c.markFor("Kai", "abc"));
        in(c, "Kai", "^Q WATER 38.1,-121.1"); CHECK(c.logAt(0).id[0] == 'q' && c.markFor("Kai", c.logAt(0).id));
        in(c, "Kai", "^Q WATER -"); CHECK(!c.logAt(0).id[0]);
    }
    { // a hostile or broken file
        Host h; Chasqui c(h); c.begin(); c.create("Ridge", E); const std::string good = h.postFile;
        for (const std::string &bad : {std::string("p1"), std::string("p1\t00000000\t11\t5\n"), std::string(20000, 'x'), std::string("\0\0\n", 3)}) { h.postFile = bad; Chasqui d(h); d.begin(); CHECK(d.on() && !d.post()); }
        h.postFile = good + "R\t9\tKai\nR\t2\nR\t2\t\nM\t9\t1\tabc\t1.0,2.0\tme\tx\nM\t1\t1\tABC\t1.0,2.0\tme\tx\nM\t1\t1\tabc\t91.0,2.0\tme\tx\nM\t1\t1\tabc\t1.0,2.0\t\tx\nM\t1\t1\tabd\t1.0,2.0\tme\tcut";
        { Chasqui d(h); d.begin(); CHECK(d.post() && !d.markCount()); }
        const std::string full = good + "R\t2\tKai\nG\tKai\nM\t1\t1\tabc\t1.0,2.0\tme\tx\n";
        for (int k = 0; k < 20000; k++) { std::string f = full; for (int j = rand() % 6; j >= 0; j--) f[(size_t)rand() % f.size()] = (char)rand(); h.postFile = f.substr(0, (size_t)rand() % (f.size() + 1)); Chasqui d(h); d.begin(); d.tick(); CHECK(d.markCount() <= 1); }
    }
    printf(fails ? "chasqui command post: %d FAILED\n" : "chasqui command post: all passed\n", fails);
    return fails != 0;
}
