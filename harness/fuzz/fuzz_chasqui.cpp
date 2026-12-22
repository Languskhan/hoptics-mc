// Fuzzes Chasqui (hoptics/ui/hx_chasqui.cpp) with what a stranger on the team channel can send: each input is a run of
// messages (one byte picks the sender, the rest up to a newline is the text) and, first, the saved file. Must never
// crash, overflow or hit undefined behaviour, and the tables and texts stay within their sizes.
#include "hx_chasqui.h"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace
{
struct Host : hx::ChasquiHost {
    uint32_t t = 0xFFFFF000u;
    std::string file;
    uint32_t ms() override { return t; }
    const char *myName() override { return "Me"; }
    bool myPos(double &a, double &b) override { a = 38.6, b = -121.2; return true; }
    int findChannel(const char *n, int from) override { return !strcmp(n, "Team") && from <= 0 ? 0 : -1; }
    int addChannel(const char *, const uint8_t *) override { return 0; }
    bool removeChannel(int) override { return true; }
    bool channelPrint(int i, uint8_t out[4]) override { memset(out, 1, 4); return i == 0; }
    bool channelCode(int, char out[34]) override { out[0] = 0; return false; }
    bool send(int, const char *w, const char *s) override { return strlen(w) < 200 && strlen(s) < 160; }
    bool airtime(uint32_t &m) override { m = t / 3; return true; }
    bool save(const std::string &d) override { file = d; return true; }
    bool load(std::string &d) override { d = file; return true; }
    void random(uint8_t *o, size_t n) override { memset(o, 7, n); }
    // a command post on every other input, its own saved file the same bytes
    bool capable = false;
    bool postCapable() override { return capable; }
    bool savePost(const std::string &d) override { file2 = d; return true; }
    bool loadPost(std::string &d) override { d = file2; return true; }
    void dayLog(const char *w, const char *t) override { if (strlen(w) >= 24 || strlen(t) >= 80) abort(); }
    std::string file2;
};
} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    Host h;
    size_t i = 0;
    while (i < size && data[i] != '\n') // the saved file, up to the first newline
        h.file += (char)data[i++];
    h.capable = size && (data[0] & 1);
    if (h.capable) { // the command post's file: the same bytes, tabs and newlines made from two rare ones
        h.file2 = "p1\t01010101\t11\t7\n";
        for (char ch : h.file)
            h.file2 += ch == '~' ? '\t' : ch == '`' ? '\n' : ch;
        h.file2 += '\n';
    }
    hx::Chasqui c(h);
    c.begin();
    if (!c.on())
        h.file = "v1\tTeam\t5\t0\t01010101", c.begin();
    static const char *names[4] = {"Base", "Mara", "", "Tomas"};
    char shown[160], err[96];
    for (i++; i < size;) {
        const uint8_t who = data[i++];
        std::string t;
        while (i < size && data[i] != '\n')
            t += (char)data[i++];
        i++;
        h.t += who * 997u;
        if (c.onMessage(who & 1 ? 0 : (who >> 1) % 3, names[who % 4], t.c_str(), (int8_t)who, who % 5 == 0, shown, sizeof shown) && strlen(shown) >= sizeof shown)
            abort();
        switch (who % 13) {
        case 9: c.quick(who % 10 - 1, err, sizeof err); break;
        case 10: c.help(t.c_str(), err, sizeof err); break;
        case 11: c.setBeacon(who % 16); break;
        case 12: c.setAutoAnswer(who & 2), c.setRepeatHelp(who & 4); break;
        case 0: c.answerRoll(err, sizeof err); break;
        case 1: c.sharePos(err, sizeof err); break;
        case 2: c.setStatus(who % 5, err, sizeof err); break;
        case 3: c.mark(who % 7, 38.5, -121.5, t.c_str(), err, sizeof err); break;
        case 4: if (c.markCount()) c.unmark(c.markAt(who % c.markCount()).id, err, sizeof err); break;
        case 5: c.rollCall(err, sizeof err); c.setPost(who & 64); break;
        case 6: c.askAgain(err, sizeof err); c.setRole(names[who % 4], who % 7); break;
        case 7: if (c.runnerCount()) c.answerHelp(c.runner(0).name, err, sizeof err), c.onMyWay(c.runner(0).name, err, sizeof err); break;
        default: c.tick();
        }
    }
    if (c.runnerCount() > hx::Chasqui::kRunners || c.markCount() > hx::Chasqui::kMarks)
        abort();
    for (int k = 0; k < c.runnerCount(); k++)
        if (strlen(c.runner(k).name) >= 32 || strlen(c.runner(k).note) >= CHQ_NOTE)
            abort();
    if (c.quickCount() < 1 || c.quickCount() > CHQ_QUICKS || c.helpAnswers() > 3)
        abort();
    for (int k = 0; k < c.quickCount(); k++)
        if (!chq_key_ok(c.quickAt(k).key) || !chq_qtext_ok(c.quickAt(k).text))
            abort();
    for (int k = 0; k < c.helpAnswers(); k++)
        if (strlen(c.helpAnswer(k)) >= 48)
            abort();
    for (int k = 0; k < c.markCount(); k++)
        if (strlen(c.markAt(k).label) >= 25 || strlen(c.markAt(k).owner) >= 32)
            abort();
    return 0;
}
