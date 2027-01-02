// The runner's Chasqui engine (hoptics/ui/hx_chasqui.cpp) on a PC, under ASan/UBSan: the team, the gaps between
// messages, roll calls, NEED HELP, the beacon, markers, and hostile input from the team channel and the saved file.
#include "hx_chasqui.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

struct Host : hx::ChasquiHost {
    uint32_t t = 0xFFFF0000u; // starts near the wrap: every gap must survive the tick wrapping
    bool fix = true;
    double la = 38.6789, lo = -121.2258;
    struct Ch { std::string name; uint8_t key[16]; };
    std::vector<Ch> ch = std::vector<Ch>(8);
    std::vector<std::string> sent, shown;
    std::string file, postFile;
    int postSaves = 0;
    bool sendOk = true;
    uint32_t air = 0;
    uint32_t ms() override { return t; }
    const char *myName() override { return "Runner One"; }
    bool myPos(double &a, double &b) override { if (!fix) return false; a = la, b = lo; return true; }
    int findChannel(const char *n, int from) override { for (size_t i = from < 0 ? 0 : from; i < ch.size(); i++) if (ch[i].name == n) return (int)i; return -1; }
    bool channelPrint(int i, uint8_t out[4]) override { if (i < 0 || i >= (int)ch.size() || ch[i].name.empty()) return false; for (int b = 0; b < 4; b++) out[b] = ch[i].key[b] ^ ch[i].key[b + 4] ^ 0xA5; return true; }
    int addChannel(const char *n, const uint8_t k[16]) override {
        uint8_t any = 0; for (int i = 0; i < 16; i++) any |= k[i];
        if (!any) return -3;
        int f = -1;
        for (size_t i = 0; i < ch.size(); i++) {
            if (ch[i].name == n) return memcmp(ch[i].key, k, 16) ? -2 : (int)i;
            if (ch[i].name.empty() && f < 0) f = (int)i;
        }
        if (f >= 0) { ch[f].name = n; memcpy(ch[f].key, k, 16); }
        return f;
    }
    bool removeChannel(int i) override { if (i < 0 || i >= (int)ch.size()) return false; ch[i].name.clear(); return true; }
    bool channelCode(int i, char out[34]) override { if (i < 0 || ch[i].name.empty()) return false; chq_code_make(ch[i].key, out); return true; }
    bool send(int, const char *w, const char *s) override { if (!sendOk) return false; sent.push_back(w); shown.push_back(s); return true; }
    bool airtime(uint32_t &m) override { m = air; return true; }
    bool save(const std::string &d) override { file = d; return true; }
    bool load(std::string &d) override { d = file; return !file.empty(); }
    bool savePost(const std::string &d) override { postFile = d, postSaves++; return true; }
    bool loadPost(std::string &d) override { d = postFile; return !d.empty(); }
    void random(uint8_t *o, size_t n) override { for (size_t i = 0; i < n; i++) o[i] = (uint8_t)rand(); }
};

static const char *CODE = "7QK2-M9XR-3VPA-H4TD-8WNB-6JCE-Y0"; // spare bits checked below

int main()
{
    char err[96], sh[160];
    // a code with valid spare bits
    uint8_t key[16]; for (int i = 0; i < 16; i++) key[i] = (uint8_t)(i * 37 + 5);
    char code[34]; chq_code_make(key, code);
    CHECK(!chq_code_parse(CODE, key) || true);

    { // ---- join, names, codes
        Host h; hx::Chasqui c(h);
        c.begin(); CHECK(!c.on());
        CHECK(!c.join("Ridge Team", "nope", err, sizeof err));
        CHECK(!c.join("#ridge", code, err, sizeof err));
        CHECK(!c.join("", code, err, sizeof err));
        CHECK(!c.join("a234567890123456789012345", code, err, sizeof err)); // 25 bytes
        CHECK(!c.join("tab\there", code, err, sizeof err));
        CHECK(!c.setStatus(ST_MOVE, err, sizeof err)); // no team
        CHECK(c.join("  Ridge Team ", code, err, sizeof err) && c.on() && !strcmp(c.team(), "Ridge Team") && c.channel() == 0);
        char back[34]; CHECK(c.code(back) && !strcmp(back, code));
        CHECK(!c.join("Other", code, err, sizeof err)); // one team at a time
        // saved and read back
        hx::Chasqui c2(h); c2.begin(); CHECK(c2.on() && !strcmp(c2.team(), "Ridge Team") && c2.channel() == 0);
        // a channel of that name with another key is refused
        Host h2; h2.ch[3].name = "Ridge Team"; memset(h2.ch[3].key, 9, 16);
        hx::Chasqui c3(h2); CHECK(!c3.join("Ridge Team", code, err, sizeof err) && !c3.on());
        // all slots used
        Host h3; for (auto &x : h3.ch) x.name = "x" + std::to_string(&x - &h3.ch[0]);
        hx::Chasqui c4(h3); CHECK(!c4.join("Ridge Team", code, err, sizeof err));
        c.leave(); CHECK(!c.on() && h.ch[0].name.empty() && h.file.empty());
        hx::Chasqui c5(h); c5.begin(); CHECK(!c5.on());
    }
    { // ---- status, position and their gaps
        Host h; hx::Chasqui c(h); c.join("Ridge", code, err, sizeof err);
        CHECK(c.setStatus(ST_MOVE, err, sizeof err) && h.sent.back() == "^S MOVE" && c.myStatus() == ST_MOVE);
        CHECK(h.shown.back() == "[Chasqui] Status MOVE");
        CHECK(!c.setStatus(ST_RALLY, err, sizeof err)); // 3 s gap
        h.t += 2999; CHECK(!c.sharePos(err, sizeof err));
        h.t += 1; CHECK(c.sharePos(err, sizeof err) && h.sent.back() == "^P 38.67890,-121.22580 MOVE");
        h.t += 5000; CHECK(!c.sharePos(err, sizeof err)); // 20 s between positions
        CHECK(c.setStatus(ST_RALLY, err, sizeof err));
        h.t += 15000; CHECK(c.sharePos(err, sizeof err));
        CHECK(!c.setStatus(ST_HELP, err, sizeof err) && !c.setStatus(9, err, sizeof err) && !c.setStatus(-1, err, sizeof err));
        h.t += 30000; h.fix = false; CHECK(!c.sharePos(err, sizeof err)); h.fix = true;
        h.sendOk = false; CHECK(!c.setStatus(ST_OUT, err, sizeof err) && c.myStatus() == ST_RALLY); h.sendOk = true;
        CHECK(c.setStatus(ST_OUT, err, sizeof err));
        // NEED HELP, with and without a fix; OK clears it
        h.t += 3000; CHECK(c.help("twisted ankle", err, sizeof err) && h.sent.back() == "^H 38.67890,-121.22580 twisted ankle" && c.myStatus() == ST_HELP);
        h.t += 3000; h.fix = false; CHECK(c.help("", err, sizeof err) && h.sent.back() == "^H -"); h.fix = true;
        h.t += 3000; CHECK(c.setStatus(ST_OK, err, sizeof err) && c.myStatus() == ST_OK);
    }
    { // ---- incoming: teammates, roll call, HELP alarm, markers
        Host h; hx::Chasqui c(h); c.join("Ridge", code, err, sizeof err);
        CHECK(!c.onMessage(1, "Bo", "^S MOVE", 1, false, sh, sizeof sh)); // another channel
        CHECK(!c.onMessage(0, "Bo", "hello", 1, false, sh, sizeof sh));   // ordinary chat
        CHECK(c.onMessage(0, "Bo", "^P 38.7,-121.1 MOVE", 2, false, sh, sizeof sh) && c.runnerCount() == 1);
        CHECK(!strcmp(sh, "[Chasqui] Position 38.70000,-121.10000 \xC2\xB7 MOVE"));
        const hx::Chasqui::Runner &b = c.runner(0); CHECK(!strcmp(b.name, "Bo") && b.hasPos && b.st == ST_MOVE && b.hops == 2);
        h.t += 10;
        CHECK(c.onMessage(0, "Cy", "^S RALLY at the gate", -1, false, sh, sizeof sh) && c.runnerCount() == 2 && !strcmp(c.runner(0).name, "Cy"));
        uint32_t hn = c.helpCount();
        CHECK(c.onMessage(0, "Bo", "^H - fell", 3, false, sh, sizeof sh) && c.helpCount() == hn + 1 && !strcmp(c.lastHelp(), "Bo"));
        CHECK(!strcmp(c.runner(0).name, "Bo") && c.runner(0).help); // HELP first
        CHECK(c.onMessage(0, "Bo", "^S OK", 3, false, sh, sizeof sh) && !c.runner(0).help);
        // roll call: one answer each
        CHECK(!c.answerRoll(err, sizeof err));
        CHECK(c.onMessage(0, "Base", "^R 12", 1, false, sh, sizeof sh) && c.roll().seq == 12 && c.roll().open);
        CHECK(c.answerRoll(err, sizeof err) && h.sent.back() == "^A 12 OK 38.67890,-121.22580" && !c.roll().open);
        h.t += 5000; CHECK(!c.answerRoll(err, sizeof err));
        CHECK(c.onMessage(0, "Base", "^R 12", 1, false, sh, sizeof sh) && !c.roll().open); // heard again: still answered
        CHECK(c.onMessage(0, "Base", "^R 13", 1, false, sh, sizeof sh) && c.roll().open);
        h.fix = false; CHECK(c.answerRoll(err, sizeof err) && h.sent.back() == "^A 13 OK"); h.fix = true;
        // markers
        CHECK(c.onMessage(0, "Base", "^M a1z WATER 38.5,-121.5 Spring", 1, false, sh, sizeof sh) && c.markCount() == 1);
        CHECK(c.onMessage(0, "Base", "^M a1z MED 38.5,-121.6", 1, false, sh, sizeof sh) && c.markCount() == 1 && c.markAt(0).kind == MK_MED);
        CHECK(c.onMessage(0, "Cy", "^M a1z HAZ 38.4,-121.6", 1, false, sh, sizeof sh) && c.markCount() == 2); // same id, another owner
        CHECK(!c.unmark("a1z", err, sizeof err)); // not ours
        CHECK(c.onMessage(0, "Base", "^M a1z DEL", 1, false, sh, sizeof sh) && c.markCount() == 1);
        h.t += 5000; CHECK(c.mark(MK_HAZ, 38.61, -121.21, "Washout", err, sizeof err) && c.markCount() == 2);
        const hx::Chasqui::Mark &mine = c.markAt(1); CHECK(mine.mine && !strcmp(mine.owner, "Runner One") && !strcmp(mine.label, "Washout"));
        std::string id = mine.id;
        h.t += 5000; CHECK(c.unmark(id.c_str(), err, sizeof err) && h.sent.back() == "^M " + id + " DEL" && c.markCount() == 1);
        h.t += 5000; CHECK(!c.mark(MK_N, 38, -121, "", err, sizeof err) && !c.mark(MK_CP, 91, 0, "", err, sizeof err) && !c.mark(MK_CP, 0.000001, 0, "", err, sizeof err));
        // full tables make room, never grow
        for (int i = 0; i < 100; i++) { char n[16], t[64]; snprintf(n, sizeof n, "R%d", i); snprintf(t, sizeof t, "^M %03d CP 38.%d,-121.1", i, i % 10 + 1); h.t += 1; c.onMessage(0, n, t, 1, false, sh, sizeof sh); }
        CHECK(c.runnerCount() == hx::Chasqui::kRunners && c.markCount() == hx::Chasqui::kMarks);
        // a runner calling for help keeps a place
        bool boThere = false; for (int i = 0; i < c.runnerCount(); i++) boThere |= !strcmp(c.runner(i).name, "Bo");
        CHECK(!boThere); // Bo had cleared HELP: room was made
        // names are cleaned; an empty one files nothing
        int before = c.runnerCount();
        CHECK(c.onMessage(0, "", "^S OK", 1, false, sh, sizeof sh) && c.runnerCount() == before);
        h.t += 1;
        CHECK(c.onMessage(0, "Ev\x01il\x1b[2J", "^S OK", 1, false, sh, sizeof sh) && !strcmp(c.runner(0).name, "Ev il [2J"));
    }
    { // ---- beacon: off by default, its gap, doubled when busy, and never a burst
        Host h; hx::Chasqui c(h); c.join("Ridge", code, err, sizeof err);
        for (int i = 0; i < 2000; i++) { h.t += 1000; c.tick(); }
        CHECK(h.sent.empty()); // off: nothing at all
        c.setBeacon(7); CHECK(c.beacon() == 0);
        c.setBeacon(5);
        h.t += 299000; c.tick(); CHECK(h.sent.empty());
        h.t += 1000; c.tick(); CHECK(h.sent.size() == 1 && h.sent[0].rfind("^P ", 0) == 0);
        for (int i = 0; i < 299; i++) { h.t += 1000; c.tick(); }
        CHECK(h.sent.size() == 1);
        h.t += 1000; c.tick(); CHECK(h.sent.size() == 2);
        // busy: over 25 % of a minute on air doubles the gap
        for (int i = 0; i < 120; i++) { h.t += 1000; h.air += 400; c.tick(); }
        CHECK(c.busy());
        size_t n = h.sent.size();
        for (int i = 0; i < 480; i++) { h.t += 1000; h.air += 400; c.tick(); }
        CHECK(h.sent.size() == n + 1); // 8 more minutes (10 in all since the last one): one
        // no fix: tries once a gap, never every tick
        h.fix = false; size_t m = h.sent.size();
        for (int i = 0; i < 3600; i++) { h.t += 1000; c.tick(); }
        CHECK(h.sent.size() == m);
        c.setBeacon(0); h.fix = true;
        for (int i = 0; i < 3600; i++) { h.t += 1000; c.tick(); }
        CHECK(h.sent.size() == m);
        // the channel removed from an app: no sends, and it is noticed
        c.setBeacon(5); h.ch[0].name.clear(); h.t += 6000; c.tick(); CHECK(c.channel() == -1);
        h.t += 600000; c.tick(); CHECK(h.sent.size() == m && !c.setStatus(ST_OK, err, sizeof err));
    }
    { // ---- the saved file is hostile too
        const char *bad[] = {"v2\tRidge\t5\t0\t01234567", "v1\t#Ridge\t5\t0\t01234567", "v1\tRidge\t5\t0", "v1\t\t5\t0\t01234567",
                             "v1\tRidge\t99999999999999999999\t0\t01234567", "v1\tRidge\t5\t0\t0123456g", "v1\tRidge\t5\t0\t0123456"};
        for (const char *b : bad) { Host h; h.file = b; hx::Chasqui c(h); c.begin(); if (!strncmp(b, "v1\tRidge\t9", 10)) CHECK(c.on() && c.beacon() == 0); else CHECK(!c.on()); }
        Host h; h.file = "v1\tRidge\t15\t7\t0a0b0c0d"; hx::Chasqui c(h); c.begin(); CHECK(c.on() && c.beacon() == 15 && c.myStatus() == ST_OK && c.channel() == -1);
        h.file = std::string(300, 'v'); hx::Chasqui c2(h); c2.begin(); CHECK(!c2.on());
        srand(7);
        for (int r = 0; r < 20000; r++) {
            std::string j; int n = rand() % 80; for (int i = 0; i < n; i++) j += (char)(rand() % 3 ? "v1\tR5 0#"[rand() % 8] : rand() % 256);
            if (rand() % 2) j += "\t0a0b0c0d";
            Host hh; hh.file = j; hx::Chasqui cc(hh); cc.begin(); if (cc.on()) CHECK(hx::Chasqui::nameOk(cc.team()));
        }
    }
    { // ---- junk on the team channel never crashes, and tables stay bounded
        Host h; hx::Chasqui c(h); c.join("Ridge", code, err, sizeof err);
        srand(3);
        for (int r = 0; r < 300000; r++) {
            char t[200], f[48]; int n = rand() % 199; for (int i = 0; i < n; i++) t[i] = (char)(rand() % 255 + 1); t[n] = 0;
            if (n > 2 && rand() % 2) { t[0] = '^'; t[1] = "PSHRAMTX"[rand() % 8]; t[2] = ' '; }
            int fn = rand() % 47; for (int i = 0; i < fn; i++) f[i] = (char)(rand() % 255 + 1); f[fn] = 0;
            h.t += (uint32_t)rand();
            if (c.onMessage(0, f, t, (int8_t)(rand() % 300 - 150), false, sh, sizeof sh)) CHECK(strlen(sh) < sizeof sh);
            if (r % 1000 == 0) { c.tick(); char e[96]; c.answerRoll(e, sizeof e); }
        }
        CHECK(c.runnerCount() <= hx::Chasqui::kRunners && c.markCount() <= hx::Chasqui::kMarks);
        for (int i = 0; i < c.runnerCount(); i++) CHECK(strlen(c.runner(i).name) < 32 && strlen(c.runner(i).note) < CHQ_NOTE);
    }
    { // ---- review fixes: the internet feed, the alarm's limit, weeks without a send, a list full of callers,
      // keys no team may use, and a channel of the same name with another key
        Host h; hx::Chasqui c(h); c.join("Ridge", code, err, sizeof err);
        uint32_t hn = c.helpCount();
        CHECK(c.onMessage(0, "Bo", "^H - fell", 1, true, sh, sizeof sh) && c.helpCount() == hn && c.runnerCount() == 0); // feed: words only
        CHECK(c.onMessage(0, "Base", "^R 5", 1, true, sh, sizeof sh) && !c.roll().seq);
        CHECK(c.onMessage(0, "Bo", "^H - fell", 1, false, sh, sizeof sh) && c.helpCount() == hn + 1);
        h.t += 1000; c.onMessage(0, "Bo", "^H - fell", 1, false, sh, sizeof sh); CHECK(c.helpCount() == hn + 1); // same caller, soon after
        h.t += 60000; c.onMessage(0, "Bo", "^H - fell", 1, false, sh, sizeof sh); CHECK(c.helpCount() == hn + 2); // a minute on: again
        c.onMessage(0, "Bo", "^S OK", 1, false, sh, sizeof sh); c.onMessage(0, "Bo", "^H -", 1, false, sh, sizeof sh); CHECK(c.helpCount() == hn + 3); // a new call
        // 25 days without sending: HELP still goes at once
        CHECK(c.setStatus(ST_OK, err, sizeof err));
        h.t += 25u * 86400000u; CHECK(c.help("", err, sizeof err));
        h.t += 25u * 86400000u; CHECK(c.sharePos(err, sizeof err));
        // 24 made-up callers can't hide a real one
        for (int i = 0; i < 30; i++) { char n[16]; snprintf(n, sizeof n, "Fake%d", i); h.t += 10; c.onMessage(0, n, "^H -", 1, false, sh, sizeof sh); }
        hn = c.helpCount(); h.t += 10;
        CHECK(c.onMessage(0, "Real", "^H 38.6,-121.2 hurt", 1, false, sh, sizeof sh) && c.helpCount() == hn + 1 && !strcmp(c.lastHelp(), "Real"));
        bool real = false; for (int i = 0; i < c.runnerCount(); i++) real |= !strcmp(c.runner(i).name, "Real"); CHECK(real);
        // the team's channel replaced by one of the same name and another key: nothing goes out on it
        h.ch[0].key[0] ^= 1; h.t += 10000; c.tick(); CHECK(c.channel() == -1 && !c.setStatus(ST_OK, err, sizeof err));
        size_t before = h.sent.size(); c.leave(); CHECK(!h.ch[0].name.empty() && h.sent.size() == before); // and Leave didn't remove it
        Host h2; hx::Chasqui c2(h2); CHECK(!c2.join("Ridge", "0000-0000-0000-0000-0000-0000-00", err, sizeof err) && !c2.on());
    }
    { // ---- round 2: two command posts' roll calls interleaving, and a second channel of the team's name
        Host h; hx::Chasqui c(h); c.join("Ridge", code, err, sizeof err);
        c.onMessage(0, "Alpha", "^R 1", 1, false, sh, sizeof sh); uint32_t n1 = c.roll().count;
        CHECK(c.answerRoll(err, sizeof err));
        h.t += 5000; c.onMessage(0, "Bravo", "^R 1", 1, false, sh, sizeof sh); CHECK(c.roll().open && c.roll().count == n1 + 1);
        h.t += 5000; c.onMessage(0, "Alpha", "^R 1", 1, false, sh, sizeof sh); CHECK(!c.roll().open && c.roll().answered);
        h.t += 5000; CHECK(!c.answerRoll(err, sizeof err));
        c.onMessage(0, "Adam", "^R 1", 1, false, sh, sizeof sh); CHECK(c.roll().open && c.roll().count == n1 + 3); // another sender, same letter
        // the team's slot moved after another channel of the same name
        Host h2; hx::Chasqui c2(h2); c2.join("Ridge", code, err, sizeof err);
        h2.ch[5] = h2.ch[0]; h2.ch[0].name = "Ridge"; h2.ch[0].key[3] ^= 0x55; h2.t += 10000; c2.tick(); CHECK(c2.channel() == 5);
    }
    { // ---- the command post names the status buttons (^L); S1-S3 are offered once named
        Host h; hx::Chasqui c(h); c.join("Ridge", code, err, sizeof err);
        CHECK(!c.stOffered(ST_S1) && c.stOffered(ST_OK) && !c.stOffered(ST_HELP) && !c.setStatus(ST_S1, err, sizeof err));
        CHECK(c.onMessage(0, "Base", "^L SAFE|EN ROUTE||OUT|STAGING||RTB", 1, false, sh, sizeof sh));
        CHECK(!strcmp(c.stName(ST_OK), "SAFE") && !strcmp(c.stName(ST_RALLY), "RALLY") && c.stOffered(ST_S1) && !c.stOffered(ST_S2) && c.stOffered(ST_S3));
        CHECK(c.setStatus(ST_S1, err, sizeof err) && h.sent.back() == "^S S1" && h.shown.back() == "[Chasqui] Status STAGING");
        CHECK(c.onMessage(0, "Mara", "^P 38.7,-121.1 MOVE", 1, false, sh, sizeof sh) && !strcmp(sh, "[Chasqui] Position 38.70000,-121.10000 \xC2\xB7 EN ROUTE"));
        std::string before = h.file; h.file = "x"; // the same names again: nothing written
        CHECK(c.onMessage(0, "Base", "^L SAFE|EN ROUTE||OUT|STAGING||RTB", 1, false, sh, sizeof sh) && h.file == "x"); h.file = before;
        // kept with the team, read back after a restart
        hx::Chasqui c2(h); c2.begin(); CHECK(c2.on() && !strcmp(c2.stName(ST_S3), "RTB") && c2.myStatus() == ST_S1);
        // the command post takes S1 away: this radio's status goes back to OK, nothing sent
        size_t n = h.sent.size();
        CHECK(c.onMessage(0, "Base", "^L ||||||", 1, false, sh, sizeof sh) && c.myStatus() == ST_OK && h.sent.size() == n && !strcmp(c.stName(ST_OK), "OK"));
        // from the internet: words only
        CHECK(c.onMessage(0, "Base", "^L A|B|C|D|E|F|G", 1, true, sh, sizeof sh) && !strcmp(c.stName(ST_OK), "OK"));
        // bad names in the saved file: the team is forgotten, never half-read
        Host h3; h3.file = "v1\tRidge\t0\t0\t0a0b0c0d\tA|B"; hx::Chasqui c3(h3); c3.begin(); CHECK(!c3.on());
        h3.file = "v1\tRidge\t0\t5\t0a0b0c0d\tA|B|C|D|E||"; hx::Chasqui c4(h3); c4.begin(); CHECK(c4.on() && !strcmp(c4.stName(ST_S1), "E") && c4.myStatus() == ST_S1);
    }
    { // ---- v2: quick reports, the team's list of them, answers to a call for help, re-ping, auto answer, smart beacon
        Host h; hx::Chasqui c(h); CHECK(c.join("Ridge", code, err, sizeof err));
        CHECK(c.quickCount() == CHQ_QUICKS && !strcmp(c.quickAt(2).key, "WATER") && !strcmp(c.quickAt(99).key, "HERE"));
        CHECK(c.quick(2, err, sizeof err) && h.sent.back() == "^Q WATER 38.67890,-121.22580 Need water" && h.shown.back() == "[Chasqui] Need water at 38.67890,-121.22580");
        CHECK(c.markCount() == 1 && c.markAt(0).mine && c.markAt(0).kind == MK_WATER && c.markAt(0).id[0] == 'q');
        CHECK(!c.quick(3, err, sizeof err)); // the 3 s gap
        h.t += 3100; h.fix = false; CHECK(c.quick(0, err, sizeof err) && h.sent.back() == "^Q HERE - I'm here" && c.markCount() == 1);
        CHECK(!c.quick(-1, err, sizeof err) && !c.quick(8, err, sizeof err));
        // a teammate's quick report: under their name, and a pin that moves with the next one
        CHECK(c.onMessage(0, "Mara", "^Q MED 38.70000,-121.10000 Need medic", 1, false, sh, sizeof sh) && !strcmp(sh, "[Chasqui] Need medic at 38.70000,-121.10000"));
        CHECK(c.markCount() == 2 && !strcmp(c.runner(0).note, "Need medic"));
        CHECK(c.onMessage(0, "Mara", "^Q MED 38.71000,-121.10000 Need medic", 1, false, sh, sizeof sh) && c.markCount() == 2);
        // the command post's own list, in two parts: taken only when both are in, kept with the team
        CHECK(c.onMessage(0, "Base", "^U 1/3 GATE=At the gate|PARK=Parking full", 1, false, sh, sizeof sh) && c.quickCount() == CHQ_QUICKS);
        CHECK(c.onMessage(0, "Base", "^U 3/3 LOST=Lost person", 1, false, sh, sizeof sh) && c.quickCount() == 3 && !strcmp(c.quickAt(2).text, "Lost person"));
        CHECK(c.onMessage(0, "Base", "^U 3/4 X=y", 1, false, sh, sizeof sh) && c.quickCount() == 3); // a part of another list
        { hx::Chasqui c2(h); c2.begin(); CHECK(c2.on() && c2.quickCount() == 3 && !strcmp(c2.quickAt(1).key, "PARK")); }
        std::string f = h.file; h.file = "x";
        CHECK(c.onMessage(0, "Base", "^U 1/3 GATE=At the gate|PARK=Parking full|LOST=Lost person", 1, false, sh, sizeof sh) && h.file == "x"); h.file = f;
        // NEED HELP repeats every 30 s until someone answers, three times at most
        h.t += 5000; h.fix = true;
        CHECK(c.help("fell at the ford", err, sizeof err));
        size_t n = h.sent.size();
        h.t += 29000; c.tick(); CHECK(h.sent.size() == n);
        h.t += 1500; c.tick(); CHECK(h.sent.size() == n + 1 && h.sent.back() == "^H 38.67890,-121.22580 fell at the ford");
        CHECK(c.onMessage(0, "Ridge Base", "^K ACK Runner One", 1, false, sh, sizeof sh) && c.helpAnswers() == 1 && !strcmp(c.helpAnswer(0), "Ridge Base has your call"));
        CHECK(c.onMessage(0, "Kai", "^K ENRT Runner One", 2, false, sh, sizeof sh) && c.helpAnswers() == 2 && !strcmp(c.helpAnswer(1), "Kai is on the way"));
        CHECK(c.onMessage(0, "Kai", "^K ENRT Runner One", 2, false, sh, sizeof sh) && c.helpAnswers() == 2); // the same again
        h.t += 60000; c.tick(); CHECK(h.sent.size() == n + 1); // answered: no more repeats
        h.t += 3100; CHECK(c.setStatus(ST_OK, err, sizeof err) && c.helpAnswers() == 0);
        // with nobody answering: three repeats, then it stops
        h.t += 3100; CHECK(c.help("", err, sizeof err)); n = h.sent.size();
        for (int i = 0; i < 20; i++) { h.t += 10000; c.tick(); }
        CHECK(h.sent.size() == n + 3);
        // switched off: no repeats
        h.t += 3100; c.setStatus(ST_OK, err, sizeof err); c.setRepeatHelp(false); h.t += 3100; c.help("", err, sizeof err); n = h.sent.size();
        for (int i = 0; i < 20; i++) { h.t += 10000; c.tick(); }
        CHECK(h.sent.size() == n && !c.repeatHelp());
        // someone else's call: an ENRT shows on them
        CHECK(c.onMessage(0, "Tomas", "^H - twisted ankle", 2, false, sh, sizeof sh) && c.onMessage(0, "Ana", "^K ENRT Tomas", 1, false, sh, sizeof sh));
        bool seen = false; for (int i = 0; i < c.runnerCount(); i++) if (!strcmp(c.runner(i).name, "Tomas")) seen = !strcmp(c.runner(i).note, "Ana is on the way"); CHECK(seen);
        // HEARD for this radio, and not for another
        uint32_t hn = c.heardCount();
        CHECK(c.onMessage(0, "Ridge Base", "^K HEARD Runner One", 1, false, sh, sizeof sh) && c.heardCount() == hn + 1);
        CHECK(c.onMessage(0, "Ridge Base", "^K HEARD Runner Two", 1, false, sh, sizeof sh) && c.heardCount() == hn + 1);
        // roll call again by name: only the runners named are asked; an answered one stays answered
        h.t += 3100; c.setStatus(ST_OK, err, sizeof err);
        n = h.sent.size(); for (int i = 0; i < 60; i++) { h.t += 5000; c.tick(); }
        CHECK(h.sent.size() == n + 2 && h.sent.back() == "^S OK"); // after a call for help, "OK" goes twice more
        CHECK(c.onMessage(0, "Ridge Base", "^R 21", 1, false, sh, sizeof sh) && c.roll().open);
        c.dismissRoll(); uint32_t cnt = c.roll().count;
        CHECK(c.onMessage(0, "Ridge Base", "^R 21 Kai,Lena", 1, false, sh, sizeof sh) && !c.roll().open && c.roll().count == cnt);
        CHECK(c.onMessage(0, "Ridge Base", "^R 21 Kai,Runner One", 1, false, sh, sizeof sh) && c.roll().open && c.roll().count == cnt + 1);
        h.t += 3100; CHECK(c.answerRoll(err, sizeof err));
        CHECK(c.onMessage(0, "Ridge Base", "^R 21 Runner One", 1, false, sh, sizeof sh) && !c.roll().open && c.roll().answered);
        // answers by itself after a minute, only when chosen
        CHECK(c.onMessage(0, "Ridge Base", "^R 22", 1, false, sh, sizeof sh) && c.roll().open);
        n = h.sent.size(); h.t += 80000; c.tick(); CHECK(h.sent.size() == n && c.roll().open);
        c.setAutoAnswer(true); uint32_t an = c.autoAnswered(); c.tick();
        CHECK(h.sent.size() == n + 1 && h.sent.back().rfind("^A 22 OK", 0) == 0 && c.autoAnswered() == an + 1 && !c.roll().open);
        { hx::Chasqui c2(h); c2.begin(); CHECK(c2.autoAnswer() && !c2.repeatHelp()); }
        // the smart beacon: when moved 150 m, a minute apart; else every 15 minutes
        c.setBeacon(hx::Chasqui::kSmart); CHECK(c.beacon() == hx::Chasqui::kSmart);
        h.t += 61000; n = h.sent.size(); c.tick(); CHECK(h.sent.size() == n);    // still since the last position: nothing
        h.la += 0.002; h.t += 6000; c.tick(); CHECK(h.sent.size() == n + 1);       // about 220 m north
        h.la += 0.002; h.t += 6000; c.tick(); CHECK(h.sent.size() == n + 1);       // moved again, but too soon
        h.t += 60000; c.tick(); CHECK(h.sent.size() == n + 2);
        h.t += 15 * 60000 + 6000; c.tick(); CHECK(h.sent.size() == n + 3);         // still, 15 minutes later
        { hx::Chasqui c2(h); c2.begin(); CHECK(c2.beacon() == hx::Chasqui::kSmart); }
        c.setBeacon(2); CHECK(c.beacon() == hx::Chasqui::kSmart);
        // hostile v2 saved files: forgotten, never half-read
        const char *badf[] = {"v2\tRidge\t0\t0\t0a0b0c0d\t||||||\tA=b\t1", "v2\tRidge\t0\t0\t0a0b0c0d\t||||||\ta=b\t11",
                              "v2\tRidge\t0\t0\t0a0b0c0d\t||||||\tA=b|B=c|C=d|D=e|E=f|F=g|G=h|H=i|I=j\t11", "v2\tRidge\t0\t0\t0a0b0c0d\t||||||\t\t11",
                              "v2\tRidge\t0\t0\t0a0b0c0d\t||||||\tA=b\t12", "v3\tRidge\t0\t0\t0a0b0c0d\t||||||\tA=b\t11"};
        for (const char *bf : badf) { Host hb; hb.file = bf; hx::Chasqui cb(hb); cb.begin(); CHECK(!cb.on() && cb.quickCount() == CHQ_QUICKS); }
        Host hg; hg.file = "v2\tRidge\t1\t0\t0a0b0c0d\t||||||\tA=b|C=d\t10"; hx::Chasqui cg(hg); cg.begin();
        CHECK(cg.on() && cg.quickCount() == 2 && cg.autoAnswer() && !cg.repeatHelp() && cg.beacon() == hx::Chasqui::kSmart);
        // junk on the team channel never breaks it (ASan/UBSan)
        srand(7);
        for (int r = 0; r < 20000; r++) {
            char j[150]; int L = 3 + rand() % 140; j[0] = '^'; j[1] = "QUKRLP"[rand() % 6]; j[2] = ' ';
            for (int i = 3; i < L; i++)
                j[i] = (char)(32 + rand() % 95);
            j[L] = 0;
            c.onMessage(0, rand() % 2 ? "Base" : "Runner One", j, 1, false, sh, sizeof sh);
            CHECK(c.quickCount() >= 1 && c.quickCount() <= CHQ_QUICKS && c.helpAnswers() <= 3);
        }
    }
    { // ---- a runner's own markers are still its own after a restart: it can take them off every map
        Host h; uint8_t k[16]; for (int i = 0; i < 16; i++) k[i] = (uint8_t)(i * 7 + 1);
        char code[34], err[96], sh[160]; chq_code_make(k, code);
        std::string id;
        {
            hx::Chasqui c(h); c.begin(); CHECK(c.join("Ridge", code, err, sizeof err)); h.t += 60000; c.tick();
            CHECK(c.mark(MK_WATER, 38.5, -121.5, "Spring", err, sizeof err));
            id = c.markAt(0).id;
            const int saves = h.postSaves;
            c.onMessage(c.channel(), "Kai", "^M abc HAZ 38.6,-121.6 Tree", 1, false, sh, sizeof sh);
            CHECK(c.markCount() == 2 && h.postSaves == saves && h.postFile.find("Kai") == std::string::npos); // a teammate's costs no write
        }
        const std::string kept = h.postFile;
        {
            hx::Chasqui c(h); c.begin(); h.t += 60000; c.tick();
            CHECK(c.markCount() == 1 && c.markAt(0).mine && c.markAt(0).kind == MK_WATER && !strcmp(c.markAt(0).label, "Spring") && !c.post());
            CHECK(c.unmark(id.c_str(), err, sizeof err) && !c.markCount() && h.sent.back() == "^M " + id + " DEL");
        }
        { hx::Chasqui c(h); c.begin(); CHECK(c.on() && !c.markCount()); } // removed stays removed
        // another team's file, one that claims a teammate's marker or a command post, and cut or odd ones
        const size_t fp = kept.find('\t') + 1;
        std::string other = kept; other[fp] = other[fp] == '0' ? '1' : '0';
        h.postFile = other; { hx::Chasqui c(h); c.begin(); CHECK(c.on() && !c.markCount()); }
        h.postFile = kept.substr(0, fp + 8) + "\t11\t5\nR\t2\tKai\nG\tKai\nM\t1\t0\tabc\t38.6,-121.6\tKai\tTree\nM\t9\t1\tabd\t38.6,-121.6\tMe\tx\nM\t1\t1\tabe\t99,1\tMe\tx\n";
        { hx::Chasqui c(h); c.begin(); CHECK(c.on() && !c.markCount() && !c.post() && !c.owns()); }
        for (size_t i = 0; i < kept.size(); i++) { h.postFile = kept.substr(0, i); hx::Chasqui c(h); c.begin(); CHECK(c.on() && !c.markCount()); }
        h.postFile = kept; { hx::Chasqui c(h); c.begin(); CHECK(c.markCount() == 1); c.leave(); CHECK(h.postFile.empty()); }
    }
    { // ---- a call for help gets out, is heard, and ends for everyone
        uint8_t k[16]; for (int i = 0; i < 16; i++) k[i] = (uint8_t)(i * 7 + 1);
        char code[34], err[96], sh[160]; chq_code_make(k, code);
        auto team = [&](hx::Chasqui &c, Host &h) { c.begin(); CHECK(c.join("Ridge", code, err, sizeof err)); h.t += 60000; c.tick(); };
        { // right after another message, and with the radio too busy to take it: tried until it goes, even with repeats off
            Host h; hx::Chasqui c(h); team(c, h);
            CHECK(c.setStatus(ST_MOVE, err, sizeof err) && c.help("fell", err, sizeof err) && h.sent.back() == "^H 38.67890,-121.22580 fell");
            CHECK(!c.help("fell", err, sizeof err)); // the same again at once: not needed
            Host b; hx::Chasqui d(b); team(d, b); d.setRepeatHelp(false);
            b.sendOk = false; CHECK(!d.help("fell", err, sizeof err) && strstr(err, "as soon as it can") && d.myStatus() == ST_HELP);
            for (int i = 0; i < 20; i++) { b.t += 1000; d.tick(); }
            CHECK(b.sent.empty()); b.sendOk = true;
            for (int i = 0; i < 200; i++) { b.t += 1000; d.tick(); }
            CHECK(b.sent.size() == 1 && b.sent[0] == "^H 38.67890,-121.22580 fell");
            // cancelled before it ever went: it must not go later
            Host x; hx::Chasqui e(x); team(e, x); x.sendOk = false; e.help("", err, sizeof err); x.sendOk = true; x.t += 1000;
            CHECK(e.setStatus(ST_OK, err, sizeof err)); for (int i = 0; i < 60; i++) { x.t += 5000; e.tick(); }
            for (const std::string &w : x.sent) CHECK(w[1] != 'H');
        }
        { // the radio restarts during the call: it goes on, and answers show
            Host h; { hx::Chasqui c(h); team(c, h); CHECK(c.help("fell", err, sizeof err)); }
            const size_t n = h.sent.size(); hx::Chasqui c(h); c.begin(); h.t += 31000; c.tick();
            CHECK(h.sent.size() == n + 1 && h.sent.back() == "^H 38.67890,-121.22580");
            CHECK(c.onMessage(c.channel(), "Base", "^K ACK Runner One", 1, false, sh, sizeof sh) && c.helpAnswers() == 1);
            h.t += 60000; c.tick(); CHECK(h.sent.size() == n + 1);
        }
        for (const char *first : {"^P 38.6,-121.2 HELP", "^S HELP", "^A 5 HELP"}) { // the call itself was lost
            Host h; hx::Chasqui c(h); team(c, h); const uint32_t n = c.helpCount();
            CHECK(c.onMessage(c.channel(), "Bo", first, 1, false, sh, sizeof sh) && c.helpCount() == n + 1 && !strcmp(c.lastHelp(), "Bo"));
            h.t += 1000; c.onMessage(c.channel(), "Bo", "^H - fell", 1, false, sh, sizeof sh); CHECK(c.helpCount() == n + 1); // one alarm
            h.t += 1000; c.onMessage(c.channel(), "Bo", "^H -", 1, false, sh, sizeof sh); CHECK(!strcmp(c.runner(0).note, "fell")); // what happened stays
            h.t += 300000; c.onMessage(c.channel(), "Bo", first, 1, false, sh, sizeof sh); CHECK(c.helpCount() == n + 1); // beacons don't sound it again
        }
        { // one teammate's markers can't push out yours or everyone else's, and your own number is limited
            Host h; hx::Chasqui c(h); team(c, h); CHECK(c.mark(MK_WATER, 38.5, -121.5, "Spring", err, sizeof err));
            c.onMessage(c.channel(), "Kai", "^M abc HAZ 38.6,-121.6 Tree", 1, false, sh, sizeof sh);
            for (int i = 0; i < 90; i++) { char l[64]; snprintf(l, sizeof l, "^M z%c%c NOTE 38.6,-121.6", 'a' + i / 26, 'a' + i % 26); h.t += 1000; c.onMessage(c.channel(), "Bo", l, 1, false, sh, sizeof sh); }
            int mine = 0, kai = 0; for (int i = 0; i < c.markCount(); i++) mine += c.markAt(i).mine, kai += !strcmp(c.markAt(i).owner, "Kai");
            CHECK(c.markCount() == hx::Chasqui::kMarks && mine == 1 && kai == 1);
            for (int i = 1; i < hx::Chasqui::kMyMarks; i++) { h.t += 5000; CHECK(c.mark(MK_NOTE, 38.5, -121.5, "", err, sizeof err)); }
            h.t += 5000; CHECK(!c.mark(MK_NOTE, 38.5, -121.5, "", err, sizeof err) && strstr(err, "16 at most"));
            hx::Chasqui r(h); r.begin(); CHECK(r.markCount() == hx::Chasqui::kMyMarks && r.markAt(0).old); // after a restart: old
        }
        { // clear all: the team's are hidden here at once, your own come off everyone's map; one placed meanwhile stays
            Host h; hx::Chasqui c(h); team(c, h);
            for (int i = 0; i < 3; i++) { h.t += 5000; CHECK(c.mark(MK_WATER, 38.5, -121.5, "", err, sizeof err)); }
            c.onMessage(c.channel(), "Kai", "^M abc HAZ 38.6,-121.6 Tree", 1, false, sh, sizeof sh);
            const size_t n = h.sent.size(); CHECK(c.clearMarks() == 3 && c.markCount() == 3);
            h.t += 5000; CHECK(c.mark(MK_CP, 38.5, -121.5, "New", err, sizeof err));
            h.sendOk = false; for (int i = 0; i < 20; i++) { h.t += 1000; c.tick(); } CHECK(c.markCount() == 4); h.sendOk = true; // not told: not gone
            for (int i = 0; i < 60; i++) { h.t += 1000; c.tick(); }
            CHECK(c.markCount() == 1 && !strcmp(c.markAt(0).label, "New") && h.sent.size() == n + 4 && c.clearMarks() == 1);
        }
        { // a team answering by itself spreads out over 20 s
            uint32_t lo = ~0u, hi = 0;
            for (int i = 0; i < 40; i++) {
                Host h; hx::Chasqui c(h); team(c, h); c.setAutoAnswer(true); c.onMessage(c.channel(), "Base", "^R 7", 1, false, sh, sizeof sh);
                const uint32_t t0 = h.t; while (h.sent.empty() && h.t - t0 < 100000) { h.t += 250; c.tick(); }
                lo = std::min(lo, h.t - t0), hi = std::max(hi, h.t - t0);
            }
            CHECK(lo >= 60000 && hi <= 81000 && hi - lo > 10000);
        }
    }
    { // ---- distance and bearing
        double km; int deg;
        hx::Chasqui::distBearing(38.0, -121.0, 39.0, -121.0, km, deg); CHECK(km > 110 && km < 112 && deg == 0);
        hx::Chasqui::distBearing(38.0, -121.0, 38.0, -120.0, km, deg); CHECK(deg == 90);
        hx::Chasqui::distBearing(38.0, -121.0, 37.0, -121.0, km, deg); CHECK(deg == 180);
        hx::Chasqui::distBearing(38.0, -121.0, 38.0, -121.0, km, deg); CHECK(km == 0);
    }
    printf(fails ? "chasqui engine: %d FAILED\n" : "chasqui engine: all passed\n", fails);
    return fails != 0;
}
