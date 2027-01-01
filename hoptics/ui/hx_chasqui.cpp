// Hoptics Chasqui, the runner's side and the command post's (hx_chasqui.h). MIT licence, see LICENSE.
#include "hx_chasqui.h"
#include <new>
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace hx
{
namespace
{
void say(char *err, size_t n, const char *t)
{
    if (err && n)
        snprintf(err, n, "%s", t);
}
// a and b are ticks: has `gap` passed since a? Unsigned, so it survives the tick wrapping, and a stamp weeks old
// (more than 2^31 ms) reads as long ago, not as the future
bool after(uint32_t now, uint32_t a, uint32_t gap) { return now - a >= gap; }
// strlcpy for the host too
void copy(char *d, const char *s, size_t n)
{
    size_t i = 0;
    for (; s && s[i] && i + 1 < n; i++)
        d[i] = s[i];
    d[i] = 0;
}
// a key is wiped with writes the compiler can't drop
void wipe(void *p, size_t n)
{
    volatile uint8_t *v = (volatile uint8_t *)p;
    while (n--)
        *v++ = 0;
}
// a quick report's pin on the map: one per sender and report (a new one moves it), with an id like the markers'
void quickId(const char *key, char id[4])
{
    static const char A[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    uint32_t hsh = 2166136261u;
    for (const char *p = key; *p; p++)
        hsh = (hsh ^ (uint8_t)*p) * 16777619u;
    id[0] = 'q', id[1] = A[hsh % 36], id[2] = A[(hsh / 36) % 36], id[3] = 0;
}
int quickKind(const char *key)
{
    return !strcmp(key, "WATER") ? MK_WATER : !strcmp(key, "MED") ? MK_MED : !strcmp(key, "HAZ") ? MK_HAZ : !strcmp(key, "CP") ? MK_CP
         : !strcmp(key, "RALLY") ? MK_RALLY : MK_NOTE;
}
} // namespace

void Chasqui::defaults(void)
{
    memcpy(quick_, CHQ_QDEF, sizeof(quick_));
    nq = CHQ_QUICKS;
    qPendTotal = qPendMask = 0;
    autoAns = false, helpRep = true, helpOn = false;
    clearLeft = 0, autoWait = 60000;
    helpLine[0] = 0;
    helpTries = nAck = 0;
    posHave = false;
}

void Chasqui::ackAdd(const char *t)
{
    for (int i = 0; i < nAck; i++)
        if (!strcmp(ack[i], t))
            return;
    if (nAck < 3)
        copy(ack[nAck++], t, sizeof(ack[0]));
}

bool Chasqui::nameOk(const char *t)
{
    size_t n = t ? strlen(t) : 0;
    if (n < 1 || n > 23 || t[0] == '#' || t[0] == ' ' || t[n - 1] == ' ')
        return false;
    for (size_t i = 0; i < n; i++)
        if ((uint8_t)t[i] < 0x20 || t[i] == 0x7F || t[i] == '\t')
            return false;
    return true;
}

void Chasqui::begin(void)
{
    if (!p && h.postCapable())
        p.reset(new Post);
    defaults();
    std::string d;
    if (!h.load(d) || d.size() > 512)
        return;
    // "v1\tteam name\tbeacon minutes\tstatus\tkey fingerprint[\tstatus button names, as ^L carries them]", or v2:
    // the same and the status button names, then the quick reports as ^U carries them, then "<auto answer><repeat
    // help>" as two 0/1. Anything else and the team is forgotten (the channel stays in the radio)
    char b[513];
    memcpy(b, d.data(), d.size());
    b[d.size()] = 0;
    char *f[8] = {};
    int k = 0;
    for (char *p = b; k < 8 && p;) {
        f[k++] = p;
        char *t = strchr(p, '\t');
        if (t)
            *t = 0;
        p = t ? t + 1 : nullptr;
    }
    const bool v2 = k == 8 && !strcmp(f[0], "v2");
    if (!v2 && ((k != 5 && k != 6) || strcmp(f[0], "v1")))
        return;
    if (!nameOk(f[1]) || strlen(f[4]) != 8)
        return;
    chq_msg_t lm, qm;
    char line[200];
    snprintf(line, sizeof(line), "^L %s", k >= 6 ? f[5] : "");
    if (k >= 6 && (!chq_parse(line, &lm) || lm.type != CQ_LABELS))
        return;
    if (v2) {
        int total = 1;
        for (const char *p = f[6]; *p; p++)
            total += *p == '|';
        snprintf(line, sizeof(line), "^U 1/%d %s", total, f[6]);
        if (total > CHQ_QUICKS || !chq_parse(line, &qm) || qm.type != CQ_QLIST || qm.qn != total)
            return;
        if (strlen(f[7]) != 2 || (f[7][0] != '0' && f[7][0] != '1') || (f[7][1] != '0' && f[7][1] != '1'))
            return;
    }
    uint8_t fp[4];
    for (int i = 0; i < 8; i++) {
        const char c = f[4][i];
        const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0)
            return;
        fp[i / 2] = (uint8_t)(i % 2 ? (fp[i / 2] << 4) | v : v);
    }
    memcpy(print_, fp, 4);
    if (k >= 6)
        memcpy(labels_, lm.labels, sizeof(labels_));
    if (v2) {
        memcpy(quick_, qm.quick, sizeof(quick_));
        nq = qm.qn;
        autoAns = f[7][0] == '1', helpRep = f[7][1] == '1';
    }
    copy(team_, f[1], sizeof(team_));
    beaconMin = !strcmp(f[2], "1") ? kSmart : !strcmp(f[2], "5") ? 5 : !strcmp(f[2], "10") ? 10 : !strcmp(f[2], "15") ? 15 : 0;
    mySt = (f[3][0] >= '0' && f[3][0] < '0' + ST_N && !f[3][1]) ? (uint8_t)(f[3][0] - '0') : (uint8_t)ST_OK;
    if (mySt != ST_HELP && !stOffered(mySt)) // S1-S3 without a name from the command post
        mySt = ST_OK;
    chan = find();
    lastFind = beaconAt = h.ms();
    // the radio restarted during your call for help: it is still open, so it goes again and answers still show
    if (mySt == ST_HELP)
        helpOn = true, helpTries = 1, helpAt = h.ms();
    loadPost();
    ver++;
}

int Chasqui::find(void)
{
    uint8_t fp[4];
    for (int c = h.findChannel(team_, 0), n = 0; c >= 0 && n < 256; c = h.findChannel(team_, c + 1), n++) // every slot of that name
        if (h.channelPrint(c, fp) && !memcmp(fp, print_, 4))
            return c;
    return -1;
}

void Chasqui::save(void)
{
    // Off the stack: save() runs inside an LVGL event handler (joining a team from More > Messages), where the UI
    // task's stack is already deep; nearly a kilobyte of locals here was enough to run it out. The UI is
    // single-threaded, and save() does not call itself, so one copy is all that is needed.
    static char b[512];
    if (on()) {
        static char l[96], q[300];
        chq_make_labels(l, sizeof(l), labels_);
        int k = 0;
        q[0] = 0;
        // snprintf returns what it *would* have written: without this guard a long quick list would walk past q
        for (int i = 0; i < nq && k >= 0 && (size_t)k < sizeof(q); i++)
            k += snprintf(q + k, sizeof(q) - (size_t)k, "%s%s=%s", i ? "|" : "", quick_[i].key, quick_[i].text);
        snprintf(b, sizeof(b), "v2\t%s\t%u\t%u\t%02x%02x%02x%02x\t%s\t%s\t%c%c", team_, beaconMin, mySt, print_[0], print_[1],
                 print_[2], print_[3], l + 3, q, autoAns ? '1' : '0', helpRep ? '1' : '0');
    } else
        b[0] = 0;
    h.save(b);
}

bool Chasqui::join(const char *name, const char *code, char *err, size_t n)
{
    if (on())
        return say(err, n, "Leave the current team first"), false;
    char typed[32];
    copy(typed, name, sizeof(typed));
    // the keyboards add spaces either side easily: those go; inside, the name is as typed
    char *s = typed;
    while (*s == ' ')
        s++;
    for (size_t l = strlen(s); l && s[l - 1] == ' ';)
        s[--l] = 0;
    if (!nameOk(s))
        return say(err, n, "Team name: 1 to 23 letters, numbers or spaces, not starting with #"), false;
    uint8_t key[16];
    if (!code || !chq_code_parse(code, key))
        return say(err, n, "That isn't a team code (26 characters, like 7QK2-...)"), false;
    const bool ok = begin(s, key, false, err, n);
    wipe(key, sizeof(key));
    return ok;
}

bool Chasqui::create(const char *name, char *err, size_t n)
{
    if (!p)
        return say(err, n, "This radio can't be a command post"), false;
    if (on())
        return say(err, n, "Leave the current team first"), false;
    char typed[32];
    copy(typed, name, sizeof(typed));
    char *s = typed;
    while (*s == ' ')
        s++;
    for (size_t l = strlen(s); l && s[l - 1] == ' ';)
        s[--l] = 0;
    if (!nameOk(s))
        return say(err, n, "Team name: 1 to 23 letters, numbers or spaces, not starting with #"), false;
    // a channel of that name may be there already (even with the same key, were the dice that odd): never taken over
    if (h.findChannel(s, 0) >= 0)
        return say(err, n, "A channel with that name is already on this radio"), false;
    uint8_t key[16];
    h.random(key, sizeof(key));
    const bool ok = begin(s, key, true, err, n);
    wipe(key, sizeof(key));
    return ok;
}

bool Chasqui::begin(const char *s, const uint8_t key[16], bool own, char *err, size_t n)
{
    int c = h.addChannel(s, key);
    if (c == -2)
        return say(err, n, "A channel with that name is already on this radio"), false;
    if (c == -3)
        return say(err, n, "That code can't be a team's (it's in use, or a public key)"), false;
    if (c < 0)
        return say(err, n, "All channel slots are used: remove one first"), false;
    if (!h.channelPrint(c, print_)) // can't happen: it was just added
        return h.removeChannel(c), say(err, n, "Couldn't add the team's channel"), false;
    copy(team_, s, sizeof(team_));
    chan = c;
    mySt = ST_OK;
    beaconMin = 0;
    nr = nm = 0;
    roll_ = Roll{};
    memset(answered_, 0, sizeof(answered_));
    memset(labels_, 0, sizeof(labels_));
    helpFrom[0] = 0;
    sent = posSent = false;
    defaults();
    if (p) {
        p->clear();
        p->on = p->own = own;
        savePost();
    }
    save();
    logAdd(LG_TEAM, "You", own ? "Team \"%s\" set up on this radio" : "Joined team \"%s\"", team_);
    ver++;
    return true;
}

void Chasqui::leave(void)
{
    if (!on())
        return;
    chan = find(); // the slot as it is now (a phone app may have moved it): never another channel
    if (chan >= 0)
        h.removeChannel(chan);
    team_[0] = 0;
    memset(print_, 0, sizeof(print_));
    chan = -1;
    beaconMin = 0;
    mySt = ST_OK;
    nr = nm = 0;
    roll_ = Roll{};
    memset(answered_, 0, sizeof(answered_));
    memset(labels_, 0, sizeof(labels_));
    helpFrom[0] = 0;
    defaults();
    if (p)
        p->clear();
    savePost();
    save();
    ver++;
}

bool Chasqui::code(char out[34]) const
{
    out[0] = 0;
    const int c = const_cast<Chasqui *>(this)->find();
    return on() && c >= 0 && h.channelCode(c, out);
}

// ------------------------------------------------------------------ in
Chasqui::Runner *Chasqui::runnerFor(const char *name, bool help)
{
    for (int i = 0; i < nr; i++)
        if (!strcmp(r[i].name, name))
            return &r[i];
    int k = nr < kRunners ? nr++ : -1;
    if (k < 0) { // full: the longest-silent runner who isn't calling for help makes room; for a new call for help,
                 // the longest-silent of all (a list filled with made-up callers must not hide a real one)
        const uint32_t now = h.ms();
        uint32_t old = 0;
        for (int pass = 0; pass < 2 && k < 0; pass++)
            for (int i = 0; i < nr; i++)
                if ((pass || !r[i].help) && now - r[i].seenMs >= old)
                    old = now - r[i].seenMs, k = i;
        if (k < 0 || (r[k].help && !help))
            return nullptr;
    }
    r[k] = Runner{};
    copy(r[k].name, name, sizeof(r[k].name));
    r[k].hops = -1;
    for (int i = 0; p && i < p->nroles; i++)
        if (!strcmp(p->roles[i].name, r[k].name))
            r[k].role = p->roles[i].role;
    return &r[k];
}

void Chasqui::sortRunners(void)
{
    for (int i = 0; i < nr; i++)
        order[i] = (uint8_t)i;
    const uint32_t now = h.ms();
    for (int i = 1; i < nr; i++) // insertion sort, 24 at most: HELP first, then the most recently heard
        for (int j = i; j > 0; j--) {
            const Runner &a = r[order[j]], &b = r[order[j - 1]];
            bool before = a.help != b.help ? a.help : now - a.seenMs < now - b.seenMs;
            if (!before)
                break;
            uint8_t t = order[j];
            order[j] = order[j - 1];
            order[j - 1] = t;
        }
}

void Chasqui::markPut(const char *owner, const char *id, int kind, double la, double lo, const char *label, bool mine)
{
    int k = -1;
    for (int i = 0; i < nm; i++)
        if (!strcmp(mk[i].owner, owner) && !strcmp(mk[i].id, id))
            k = i;
    if (k < 0) {
        if (nm < kMarks)
            k = nm++;
        else { // full: the oldest of whoever has the most gives way, so one busy teammate can't push out everyone
               // else's. Never your own: the others would keep it with nobody to remove it
            const uint32_t now = h.ms();
            uint32_t old = 0;
            int most = 0;
            for (int i = 0; i < nm; i++) {
                int c = 0;
                for (int j = 0; j < nm; j++)
                    c += !strcmp(mk[i].owner, mk[j].owner);
                if (!mk[i].mine && (c > most || (c == most && now - mk[i].ms >= old)))
                    most = c, old = now - mk[i].ms, k = i;
            }
            if (k < 0)
                return;
        }
    }
    Mark &m = mk[k];
    m = Mark{};
    copy(m.owner, owner, sizeof(m.owner));
    copy(m.id, id, sizeof(m.id));
    copy(m.label, label, sizeof(m.label));
    m.kind = (uint8_t)kind;
    m.lat = la, m.lon = lo;
    m.ms = h.ms();
    m.mine = mine;
    if (p)
        p->dirty = true;
}

void Chasqui::markDel(const char *owner, const char *id)
{
    for (int i = 0; i < nm; i++)
        if (!strcmp(mk[i].owner, owner) && !strcmp(mk[i].id, id)) {
            memmove(&mk[i], &mk[i + 1], sizeof(Mark) * (size_t)(nm - i - 1));
            nm--;
            if (p)
                p->dirty = true;
            return;
        }
}

bool Chasqui::describe(int channel, const char *text, char *shown, size_t n) const
{
    if (!on() || channel < 0 || channel != chan || !text || !shown || n < 2)
        return false;
    chq_msg_t m;
    if (!chq_parse(text, &m))
        return false;
    named(m, shown, n);
    return true;
}

// chq_describe, with the team's names for the statuses
void Chasqui::named(const chq_msg_t &m, char *shown, size_t n) const
{
    char ll[32] = "";
    if (m.has_pos)
        chq_ll(ll, sizeof(ll), m.lat, m.lon);
    switch (m.type) {
    case CQ_POS:
        snprintf(shown, n, "[Chasqui] Position %s \xC2\xB7 %s", ll, stName(m.st));
        break;
    case CQ_STAT:
        snprintf(shown, n, "[Chasqui] Status %s%s%s", stName(m.st), m.note[0] ? ": " : "", m.note);
        break;
    case CQ_ANS:
        snprintf(shown, n, "[Chasqui] Roll call #%u answer: %s", m.seq, stName(m.st));
        break;
    default:
        chq_describe(&m, shown, n);
    }
}

bool Chasqui::onMessage(int channel, const char *from, const char *text, int8_t hops, bool viaNet, char *shown, size_t n,
                        int *type)
{
    if (!describe(channel, text, shown, n))
        return false;
    chq_msg_t m;
    chq_parse(text, &m); // describe() just checked it
    if (type)
        *type = m.type;
    char who[32];
    chq_clean(from ? from : "", who, sizeof(who));
    if (!who[0] || viaNet)
        return true; // no name to file it under, or from the internet: shown as words, nothing more
    Runner *u = runnerFor(who, m.type == CQ_HELP);
    if (!u)
        return true;
    const uint32_t now = h.ms();
    const bool wasHelp = u->help;
    u->seenMs = now;
    u->hops = hops;
    char ll[32] = "";
    if (m.has_pos)
        chq_ll(ll, sizeof(ll), m.lat, m.lon);
    if (m.has_pos && m.type != CQ_MARK) {
        u->hasPos = true;
        u->lat = m.lat, u->lon = m.lon;
        u->posMs = now;
    }
    switch (m.type) {
    case CQ_POS:
        u->st = m.st, u->help = m.st == ST_HELP;
        logAdd(LG_POS, who, "Position %s, %s", ll, stName(m.st));
        break;
    case CQ_STAT:
        u->st = m.st, u->help = m.st == ST_HELP;
        copy(u->note, m.note, sizeof(u->note));
        logAdd(LG_STAT, who, "Status %s%s%s", stName(m.st), m.note[0] ? ": " : "", m.note);
        break;
    case CQ_HELP:
        if (!wasHelp) // a new call; a repeat of one that was answered stays answered
            u->acked = u->going = false, u->by[0] = 0;
        u->st = ST_HELP, u->help = true;
        if (!wasHelp || m.note[0]) // a repeat without the words (its radio restarted): what happened stays
            copy(u->note, m.note, sizeof(u->note));
        logAdd(LG_HELP, who, "NEEDS HELP%s%s%s%s", ll[0] ? " at " : " (no position)", ll, m.note[0] ? ": " : "", m.note);
        break;
    case CQ_ROLL: {
        // a new roll call waits for this runner's answer; one heard again doesn't ask again, and one already
        // answered (even before another command post's) stays answered. v2: the same roll call again, by name, asks
        // the runners named (who haven't answered) once more, and nobody else
        u->post = true; // another command post: its roll call is the one answers count for now, and ours go on from it
        if (p) {
            if (m.seq != p->seq)
                p->seq = m.seq, p->dirty = true;
            logAdd(LG_ROLL, who, m.names[0] ? "Roll call #%u again (%s)" : "Roll call #%u%s", m.seq, m.names);
        }
        if (post())
            break; // command posts don't answer each other's
        char me[32];
        chq_clean(h.myName(), me, sizeof(me));
        if (m.names[0] && !chq_named(m.names, me))
            break;
        const bool same = m.seq == roll_.seq && !strcmp(roll_.from, who);
        if (same && m.names[0] && !roll_.answered) {
            roll_.open = true;
            roll_.ms = now;
            roll_.count++;
        }
        if (!same) {
            bool done = false;
            for (const Answered &a : answered_)
                done |= a.seq == m.seq && !strcmp(a.from, who);
            roll_.seq = m.seq;
            copy(roll_.from, who, sizeof(roll_.from));
            roll_.ms = now;
            roll_.answered = done;
            roll_.open = !done;
            autoWait = 60000 + jitter(20000);
            roll_.count++;
        }
        break;
    }
    case CQ_ANS:
        u->st = m.st, u->help = m.st == ST_HELP, u->ansSeq = m.seq;
        logAdd(LG_ANS, who, "Answered roll call #%u: %s", m.seq, stName(m.st));
        break;
    case CQ_MARK:
        markPut(who, m.id, m.kind, m.lat, m.lon, m.note, false);
        logAdd(LG_MARK, who, "Marker %s %s%s%s", CHQ_MK[m.kind], ll, m.note[0] ? " " : "", m.note);
        logMark(who, m.id);
        break;
    case CQ_UNMARK:
        markDel(who, m.id);
        logAdd(LG_MARK, who, "Removed a marker");
        break;
    case CQ_LABELS:
        if (owns()) { // only the team's creator sets these two, as on the console and in Scope
            logAdd(LG_TEAM, who, "Sent status button names: ignored (this radio sets them)");
            break;
        }
        if (!memcmp(labels_, m.labels, sizeof(labels_)))
            break; // the same names again (after each roll call): no flash write
        memcpy(labels_, m.labels, sizeof(labels_));
        if (mySt >= ST_S1 && !stOffered(mySt)) // a button the command post took away: back to OK, nothing sent
            mySt = ST_OK;
        save();
        logAdd(LG_TEAM, who, "Status button names from the command post");
        break;
    case CQ_QUICK: // a quick report: under the sender's name, and a pin on the map when it came with a position
        copy(u->note, m.note[0] ? m.note : m.key, sizeof(u->note));
        if (m.has_pos) {
            char id[4];
            quickId(m.key, id);
            markPut(who, id, quickKind(m.key), m.lat, m.lon, m.note[0] ? m.note : m.key, false);
        }
        logAdd(LG_REPORT, who, "%s%s%s", m.note[0] ? m.note : m.key, ll[0] ? " at " : "", ll);
        if (m.has_pos) {
            char id[4];
            quickId(m.key, id);
            logMark(who, id);
        }
        break;
    case CQ_KNOW: {
        char me[32];
        chq_clean(h.myName(), me, sizeof(me));
        if (!strcmp(m.names, me)) {
            if (m.kind == KW_HEARD)
                heardN += !post(); // from another command post: nothing to say to one
            else if (helpOn) { // your call for help has an answer: the repeats stop, and the screen says who
                char t[48];
                snprintf(t, sizeof(t), m.kind == KW_ACK ? "%s has your call" : "%s is on the way", who);
                ackAdd(t);
            }
        } else if (m.kind == KW_ENRT)
            for (int i = 0; i < nr; i++)
                if (!strcmp(r[i].name, m.names)) {
                    snprintf(r[i].note, sizeof(r[i].note), "%s is on the way", who);
                    copy(r[i].by, who, sizeof(r[i].by));
                }
        if (m.kind != KW_HEARD)
            logAdd(LG_HELP, who, m.kind == KW_ACK ? "Has the call for help from %s" : "On the way to %s", m.names);
        break;
    }
    case CQ_QLIST: { // the team's quick reports, in parts: taken once every part of the list is in
        if (owns()) {
            if (m.qfirst == 1)
                logAdd(LG_TEAM, who, "Sent quick reports: ignored (this radio sets them)");
            break;
        }
        if (m.qfirst == 1)
            qPendTotal = m.qtotal, qPendMask = 0;
        if (m.qtotal != qPendTotal || !qPendTotal)
            break;
        for (int i = 0; i < m.qn; i++) {
            qPend[m.qfirst - 1 + i] = m.quick[i];
            qPendMask |= (uint8_t)(1u << (m.qfirst - 1 + i));
        }
        const uint8_t all = (uint8_t)((1u << qPendTotal) - 1);
        if (qPendMask != all)
            break;
        qPendMask = 0;
        if (nq == qPendTotal && !memcmp(quick_, qPend, sizeof(chq_quick_t) * (size_t)nq))
            break; // the same list again: no flash write
        memset(quick_, 0, sizeof(quick_));
        memcpy(quick_, qPend, sizeof(chq_quick_t) * qPendTotal);
        nq = qPendTotal;
        save();
        logAdd(LG_TEAM, who, "Quick reports from the command post");
        break;
    }
    case CQ_REPORT:
        logAdd(LG_REPORT, who, "%s report: %s", CHQ_RP[m.kind], m.note);
        break;
    default:
        break;
    }
    if (!u->help)
        u->acked = u->going = false, u->by[0] = 0;
    // the alarm: a new call for help, whichever line brings it (the call itself can be lost, and a position or an answer
    // that says HELP be the first heard), or the same call again a minute or more later (a flood of it can't keep waking
    // and sounding the radio)
    else if (!wasHelp || (m.type == CQ_HELP && (!u->alarmMs || after(now, u->alarmMs, kAlarmGapMs)))) {
        helpN++;
        copy(helpFrom, who, sizeof(helpFrom));
        u->alarmMs = now | 1;
    }
    if (post() && !u->post && (m.type <= CQ_REPORT || m.type == CQ_QUICK))
        greetNew(who);
    sortRunners();
    ver++;
    return true;
}

// ------------------------------------------------------------------ out
bool Chasqui::canSend(char *err, size_t n, bool urgent)
{
    if (!on())
        return say(err, n, "Join a team first"), false;
    chan = find(); // checked again just before anything goes out
    if (chan < 0)
        return say(err, n, "The team's channel isn't on this radio: leave the team and join again"), false;
    if (urgent)
        return true;
    const uint32_t now = h.ms();
    uint32_t wait = 0;
    // the 3 s between Chasqui messages. A command post's tap needn't wait behind a line it sent by itself: NEED HELP
    // above all goes first
    if (sent && !(p && p->lastAuto) && !after(now, lastSend, kGapMs))
        wait = kGapMs - (now - lastSend);
    if (post()) { // the console's chat limits: 1 s apart, 10 a minute
        if (sent && !after(now, lastSend, 1000))
            wait = std::max(wait, 1000 - (now - lastSend));
        if (p->hn == kPerMinute && !after(now, p->hist[p->hh], 60000))
            wait = std::max(wait, 60000 - (now - p->hist[p->hh]));
    }
    if (wait) {
        char b[48];
        snprintf(b, sizeof(b), "Wait %u s", (unsigned)((wait + 999) / 1000));
        return say(err, n, b), false;
    }
    return true;
}

bool Chasqui::out(const char *wire, char *err, size_t n)
{
    chq_msg_t m;
    char shown[160];
    if (!chq_parse(wire, &m)) // everything sent must read back exactly as the console will read it
        return say(err, n, "Couldn't make that message"), false;
    named(m, shown, sizeof(shown));
    if (!h.send(chan, wire, shown))
        return say(err, n, "Radio busy: try again"), false;
    lastSend = h.ms();
    sent = true;
    if (p) {
        p->lastAuto = false;
        p->hist[p->hh] = lastSend; // the oldest of the ten gives way
        p->hh = (p->hh + 1) % kPerMinute;
        p->hn = std::min(p->hn + 1, kPerMinute);
    }
    ver++;
    return true;
}

bool Chasqui::setStatus(int st, char *err, size_t n)
{
    if (!stOffered(st)) // HELP goes through help(), which asks first; S1-S3 once the command post names them
        return say(err, n, "Not a status"), false;
    if (!canSend(err, n))
        return false;
    char b[96];
    chq_make_stat(b, sizeof(b), st, "");
    if (!out(b, err, n))
        return false;
    clearLeft = mySt == ST_HELP ? 2 : clearLeft;
    clearAt = h.ms(), clearWait = 15000 + jitter(10000);
    mySt = (uint8_t)st;
    helpOn = false, nAck = 0; // OK again (or any status): the call for help is over
    save();
    logAdd(LG_STAT, "You", "Status %s", stName(st));
    return true;
}

bool Chasqui::sharePos(char *err, size_t n)
{
    double la, lo;
    if (!h.myPos(la, lo))
        return say(err, n, "No GPS fix yet"), false;
    const uint32_t now = h.ms();
    if (posSent && !after(now, lastPos, kPosGapMs))
        return say(err, n, "Position sent a moment ago"), false;
    if (!canSend(err, n))
        return false;
    char b[96];
    chq_make_pos(b, sizeof(b), la, lo, mySt);
    if (!out(b, err, n))
        return false;
    lastPos = beaconAt = now;
    posSent = true;
    posLa = la, posLo = lo, posHave = true;
    logAdd(LG_POS, "You", "Shared position");
    return true;
}

bool Chasqui::help(const char *note, char *err, size_t n)
{
    // the first call waits for no gap; the same again soon after does
    if (!canSend(err, n, !helpOn || !helpTries))
        return false;
    double la = 0, lo = 0;
    bool has = h.myPos(la, lo);
    char b[120];
    chq_make_help(b, sizeof(b), has, la, lo, note);
    const bool ok = out(b, err, n), again = helpOn && helpTries;
    if (!ok && again)
        return false; // the call that went out still stands, with its answers
    mySt = ST_HELP;
    chq_clean(note ? note : "", helpLine, sizeof(helpLine)); // the note goes again with each repeat
    helpOn = true, helpAt = h.ms(), helpTries = ok, nAck = 0, clearLeft = 0; // no tries yet: tick() keeps at it
    save();
    ver++;
    if (!ok)
        return say(err, n, "Radio busy: NEED HELP goes as soon as it can"), false;
    logAdd(LG_HELP, "You", "Sent NEED HELP");
    return true;
}

bool Chasqui::quick(int i, char *err, size_t n)
{
    if (i < 0 || i >= nq)
        return say(err, n, "Not a quick report"), false;
    if (!canSend(err, n))
        return false;
    double la = 0, lo = 0;
    const bool has = h.myPos(la, lo);
    char b[96];
    chq_make_quick(b, sizeof(b), quick_[i].key, has, la, lo, quick_[i].text);
    chq_msg_t m;
    if (!chq_parse(b, &m))
        return say(err, n, "Couldn't make that report"), false;
    if (!out(b, err, n))
        return false;
    if (m.has_pos) { // your own pin, which you can take away again like a marker (^M DEL takes it off every map)
        char id[4], me[32];
        quickId(m.key, id);
        chq_clean(h.myName(), me, sizeof(me));
        markPut(me, id, quickKind(m.key), m.lat, m.lon, quick_[i].text, true);
        lastPos = beaconAt = h.ms(), posSent = true; // it carried your position
        posLa = m.lat, posLo = m.lon, posHave = true;
        logAdd(LG_REPORT, "You", "%s", quick_[i].text);
        logMark(me, id);
    } else
        logAdd(LG_REPORT, "You", "%s", quick_[i].text);
    return true;
}

bool Chasqui::answerRoll(char *err, size_t n)
{
    if (!roll_.seq)
        return say(err, n, "No roll call to answer"), false;
    if (roll_.answered)
        return say(err, n, "Already answered"), false;
    if (!canSend(err, n))
        return false;
    double la = 0, lo = 0;
    bool has = h.myPos(la, lo);
    char b[96];
    chq_make_ans(b, sizeof(b), roll_.seq, mySt, has, la, lo);
    if (!out(b, err, n))
        return false;
    roll_.answered = true;
    roll_.open = false;
    answered_[answeredAt].seq = roll_.seq;
    copy(answered_[answeredAt].from, roll_.from, sizeof(answered_[answeredAt].from));
    answeredAt = (answeredAt + 1) % 4;
    logAdd(LG_ANS, "You", "Answered roll call #%u: %s", roll_.seq, stName(mySt));
    return true;
}

bool Chasqui::mark(int kind, double la, double lo, const char *label, char *err, size_t n)
{
    if (kind < 0 || kind >= MK_N || !(la >= -90 && la <= 90 && lo >= -180 && lo <= 180))
        return say(err, n, "Bad marker"), false;
    int byHand = 0;
    for (int i = 0; i < nm; i++)
        byHand += mk[i].mine && mk[i].id[0] != 'q'; // (a quick report's pin starts with q)
    if (byHand >= kMyMarks)
        return say(err, n, "Remove one of your markers first (16 at most)"), false;
    if (!canSend(err, n))
        return false;
    static const char A[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    char id[4] = {};
    for (int tries = 0;; tries++) { // a fresh id among this runner's own markers
        uint8_t rnd[3];
        h.random(rnd, sizeof(rnd));
        for (int i = 0; i < 3; i++)
            id[i] = A[rnd[i] % 36];
        if (id[0] == 'q') // the quick reports' own
            id[0] = 'm';
        bool used = false;
        for (int i = 0; i < nm; i++)
            used |= mk[i].mine && !strcmp(mk[i].id, id);
        if (!used || tries > 20)
            break;
    }
    char b[120];
    chq_make_mark(b, sizeof(b), id, kind, la, lo, label);
    chq_msg_t m;
    if (!chq_parse(b, &m)) // the coordinates rounded to 0,0, or the like
        return say(err, n, "Bad marker"), false;
    if (!out(b, err, n))
        return false;
    char me[32];
    chq_clean(h.myName(), me, sizeof(me));
    markPut(me, id, kind, m.lat, m.lon, m.note, true);
    if (!p) // (a command post saves on its tick)
        savePost();
    logAdd(LG_MARK, "You", "Marker %s%s%s", CHQ_MK[kind], m.note[0] ? " " : "", m.note);
    logMark(me, id);
    return true;
}

int Chasqui::clearMarks(void)
{
    int mine = 0, hid = 0;
    for (int i = nm - 1; i >= 0; i--) {
        if (mk[i].mine) {
            mk[i].going = true, mine++;
            continue;
        }
        const Mark was = mk[i];
        markDel(was.owner, was.id);
        hid++;
    }
    if (hid)
        logAdd(LG_MARK, "You", "Hid %d of the team's markers here", hid);
    ver++;
    return mine;
}

const Chasqui::Mark *Chasqui::markFor(const char *owner, const char *id) const
{
    for (int i = 0; owner && id && i < nm; i++)
        if (!strcmp(mk[i].owner, owner) && !strcmp(mk[i].id, id))
            return &mk[i];
    return nullptr;
}

bool Chasqui::hideMark(const char *owner, const char *id)
{
    const Mark *k = markFor(owner, id);
    if (!k || k->mine) // your own comes off every map (unmark), or it would stay on the others' with nobody to remove it
        return false;
    const Mark was = *k; // (owner and id may be the marker's own)
    markDel(was.owner, was.id);
    logAdd(LG_MARK, "You", "Hid %s's marker here", was.owner);
    ver++;
    return true;
}

bool Chasqui::unmark(const char *id, char *err, size_t n)
{
    int k = -1;
    for (int i = 0; i < nm; i++)
        if (mk[i].mine && id && !strcmp(mk[i].id, id))
            k = i;
    if (k < 0)
        return say(err, n, "Only markers you placed can be removed"), false;
    if (!canSend(err, n))
        return false;
    char b[24];
    chq_make_unmark(b, sizeof(b), mk[k].id);
    if (!out(b, err, n))
        return false;
    char owner[32];
    copy(owner, mk[k].owner, sizeof(owner));
    markDel(owner, id);
    if (!p)
        savePost();
    logAdd(LG_MARK, "You", "Removed a marker");
    return true;
}

uint32_t Chasqui::jitter(uint32_t most)
{
    uint8_t r[2];
    h.random(r, sizeof(r));
    return (uint32_t)(((uint64_t)(r[0] << 8 | r[1]) * most) >> 16);
}

void Chasqui::setBeacon(uint8_t minutes)
{
    if (minutes != 0 && minutes != kSmart && minutes != 5 && minutes != 10 && minutes != 15)
        return;
    beaconMin = minutes;
    beaconAt = h.ms(); // the first beacon goes a whole gap after it is switched on
    save();
    ver++;
}

void Chasqui::tick(void)
{
    const uint32_t now = h.ms();
    // the team's channel slot, looked up again now and then (a phone app may have moved or removed it)
    if (on() && after(now, lastFind, 5000)) {
        lastFind = now;
        int c = find();
        if (c != chan)
            chan = c, ver++;
    }
    // how busy the channel is: airtime heard and sent over the last minute or so
    uint32_t air;
    if (!busyHave) {
        if (h.airtime(air))
            busyAt = now, busyAir = air, busyHave = true;
    } else if (after(now, busyAt, 60000) && h.airtime(air)) {
        uint32_t span = now - busyAt, used = air - busyAir;
        busyPct = (uint8_t)(span ? (used >= span ? 100 : (uint64_t)used * 100 / span) : 0);
        busyAt = now, busyAir = air;
    }
    if (p)
        postTick(now);
    if (!on() || chan < 0)
        return;
    char e[8];
    // v2: NEED HELP again every 30 s, three repeats at most, until someone answers it (^K) or you change status. One
    // the radio was too busy to send at all is tried every 3 s until it goes, repeats switched on or not
    if (helpOn && mySt == ST_HELP && !nAck && (!helpTries || (helpRep && helpTries < 4)) &&
        after(now, helpAt, helpTries ? 30000u * (uint32_t)helpTries : 3000u)) {
        double la = 0, lo = 0;
        const bool has = h.myPos(la, lo);
        char b[120];
        chq_make_help(b, sizeof(b), has, la, lo, helpLine);
        if (canSend(e, sizeof(e), true) && out(b, e, sizeof(e))) {
            if (!helpTries++)
                helpAt = now, logAdd(LG_HELP, "You", "Sent NEED HELP");
        } else if (!helpTries)
            helpAt = now;
        else
            helpAt = now - 30000u * (uint32_t)helpTries + 3000; // too soon or busy: again in 3 s
    }
    // after a call for help your new status goes twice more: nobody confirms it, and a lost one leaves you red
    if (clearLeft && mySt != ST_HELP && after(now, clearAt, clearWait)) {
        char b[96];
        chq_make_stat(b, sizeof(b), mySt, "");
        clearAt = now, clearWait = 3000;
        if (canSend(e, sizeof(e)) && out(b, e, sizeof(e)))
            clearLeft--, clearWait = 35000 + jitter(20000);
    }
    // v2: a roll call answers itself after a minute, if you chose that (and up to 20 s more, each radio its own: a whole
    // team answering at the same moment would drown itself out)
    if (autoAns && roll_.seq && roll_.open && !roll_.answered && after(now, roll_.ms, autoWait)) {
        if (answerRoll(e, sizeof(e)))
            autoN++, ver++;
        else
            roll_.ms = now - autoWait + 3000;
    }
    // clearMarks: your own, each as soon as the gap between messages lets it
    for (int i = 0; i < nm; i++)
        if (mk[i].going) {
            const Mark was = mk[i];
            if (canSend(e, sizeof(e)))
                unmark(was.id, e, sizeof(e));
            break;
        }
    // the beacon: only when switched on; its gap doubled while the channel is busy. A share by hand counts too
    if (!beaconMin)
        return;
    const uint32_t slow = busy() ? 2 : 1;
    if (beaconMin == kSmart) { // when you've moved 150 m (and a minute after the last), else every 15 minutes
        if (!after(now, smartAt, 5000))
            return;
        smartAt = now;
        double la, lo, km = 0;
        int deg;
        bool moved = false;
        if (h.myPos(la, lo)) {
            if (posHave)
                distBearing(posLa, posLo, la, lo, km, deg), moved = km >= 0.15;
            else
                moved = true;
        }
        if (!(moved && (!posSent || after(now, lastPos, 60000u * slow))) && !after(now, beaconAt, 15u * 60000u * slow))
            return;
        beaconAt = now;
        sharePos(e, sizeof(e));
        return;
    }
    if (!after(now, beaconAt, beaconMin * 60000u * slow))
        return;
    beaconAt = now; // no fix (or too soon): the next try is a whole gap later, never a burst
    sharePos(e, sizeof(e));
}

// ------------------------------------------------------------------ on the way, and the command post
bool Chasqui::onMyWay(const char *name, char *err, size_t n)
{
    Runner *u = nullptr;
    for (int i = 0; i < nr; i++)
        if (name && !strcmp(r[i].name, name))
            u = &r[i];
    if (!u || !u->help)
        return say(err, n, "They aren't calling for help"), false;
    if (u->going)
        return say(err, n, "They know you're on the way"), false;
    if (!canSend(err, n))
        return false;
    char b[64];
    chq_make_know(b, sizeof(b), KW_ENRT, u->name);
    if (!out(b, err, n))
        return false;
    u->going = true;
    logAdd(LG_HELP, "You", "On the way to %s", u->name);
    return true;
}

void Chasqui::logAdd(uint8_t kind, const char *who, const char *fmt, ...)
{
    if (!p)
        return;
    Log &e = p->log[p->lh];
    p->lh = (p->lh + 1) % kLog;
    p->ln = std::min(p->ln + 1, kLog);
    e.ms = h.ms(), e.kind = kind;
    e.owner[0] = e.id[0] = 0;
    chq_clean(who, e.who, sizeof(e.who));
    char t[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof(t), fmt, ap);
    va_end(ap);
    chq_clean(t, e.text, sizeof(e.text)); // cut on a whole character
    if (post())
        h.dayLog(e.who, e.text);
}

void Chasqui::logMark(const char *owner, const char *id)
{
    if (!p || !p->ln)
        return;
    Log &e = p->log[(p->lh - 1 + kLog) % kLog];
    copy(e.owner, owner, sizeof(e.owner));
    copy(e.id, id, sizeof(e.id));
}

const char *Chasqui::roleName(uint8_t role)
{
    static const char *N[RL_N] = {"", "Lead", "Medic", "Sweep", "Driver"};
    return role < RL_N ? N[role] : "";
}

bool Chasqui::named(void) const
{
    for (const auto &l : labels_)
        if (l[0])
            return true;
    return false;
}

bool Chasqui::quickCustom(void) const { return nq != CHQ_QUICKS || memcmp(quick_, CHQ_QDEF, sizeof(quick_)); }

void Chasqui::setPost(bool want)
{
    if (!p || !on() || p->on == want)
        return;
    p->on = want;
    p->qn = p->qh = 0; // what was waiting to go by itself doesn't
    p->lastAuto = false;
    if (want)
        roll_.open = false;
    logAdd(LG_TEAM, "You", want ? "This radio is a command post" : "This radio is a runner");
    savePost();
    ver++;
}

int Chasqui::rollTotal(void) const
{
    int n = 0;
    for (int i = 0; i < nr; i++)
        n += !r[i].post;
    return n;
}

int Chasqui::rollMissing(void) const
{
    int n = 0;
    for (int i = 0; p && p->seq && i < nr; i++)
        n += !r[i].post && r[i].ansSeq != p->seq;
    return n;
}

bool Chasqui::rollCall(char *err, size_t n)
{
    if (!post())
        return say(err, n, "Only a command post calls the roll"), false;
    const uint32_t now = h.ms();
    if (p->rolled && !after(now, p->rollAt, kRollGapMs))
        return say(err, n, "One roll call a minute"), false;
    if (!canSend(err, n))
        return false;
    const uint16_t seq = (uint16_t)(p->seq % 999 + 1);
    char b[24];
    chq_make_roll(b, sizeof(b), seq);
    if (!out(b, err, n))
        return false;
    p->seq = seq, p->rolled = true, p->rollAt = now, p->again = false, p->dirty = true;
    if (owns() && named()) { // the names follow, for runners who missed them
        char l[120];
        chq_make_labels(l, sizeof(l), labels_);
        push(l);
    }
    logAdd(LG_ROLL, "You", "Roll call #%u", seq);
    return true;
}

bool Chasqui::askAgain(char *err, size_t n)
{
    if (!post())
        return say(err, n, "Only a command post calls the roll"), false;
    if (!p->seq)
        return say(err, n, "Call the roll first"), false;
    const uint32_t now = h.ms();
    if (p->again && !after(now, p->againAt, kAgainGapMs))
        return say(err, n, "Asked again a moment ago"), false;
    const char *names[kRunners];
    int c = 0, done = 0;
    for (int i = 0; i < nr; i++)
        if (!r[i].post && r[i].ansSeq != p->seq)
            names[c++] = r[i].name;
    if (!c)
        return say(err, n, "Everyone has answered"), false;
    if (!canSend(err, n))
        return false;
    char b[150];
    chq_make_reroll(b, sizeof(b), p->seq, names, c, &done);
    if (!done)
        return say(err, n, "Their names can't be asked by name: call a new roll"), false;
    if (!out(b, err, n))
        return false;
    p->again = true, p->againAt = now;
    logAdd(LG_ROLL, "You", "Roll call #%u again for %d not answered", p->seq, done);
    return true;
}

bool Chasqui::answerHelp(const char *name, char *err, size_t n)
{
    if (!post())
        return say(err, n, "Only a command post answers for the team"), false;
    Runner *u = nullptr;
    for (int i = 0; i < nr; i++)
        if (name && !strcmp(r[i].name, name))
            u = &r[i];
    if (!u || !u->help)
        return say(err, n, "They aren't calling for help"), false;
    if (!canSend(err, n))
        return false;
    char b[64];
    chq_make_know(b, sizeof(b), KW_ACK, u->name);
    if (!out(b, err, n))
        return false;
    u->acked = true;
    logAdd(LG_HELP, "You", "Answered the call for help from %s", u->name);
    return true;
}

void Chasqui::setRole(const char *name, uint8_t role)
{
    if (!p || !on() || !name || !name[0] || role >= RL_N)
        return;
    int k = -1;
    for (int i = 0; i < p->nroles; i++)
        if (!strcmp(p->roles[i].name, name))
            k = i;
    if (k >= 0 && role == RL_NONE) {
        memmove(&p->roles[k], &p->roles[k + 1], sizeof(p->roles[0]) * (size_t)(p->nroles - k - 1));
        p->nroles--;
    } else if (role != RL_NONE) {
        if (k < 0) {
            if (p->nroles == kRunners) { // full: the oldest goes
                memmove(&p->roles[0], &p->roles[1], sizeof(p->roles[0]) * (size_t)(kRunners - 1));
                p->nroles--;
            }
            k = p->nroles++;
        }
        copy(p->roles[k].name, name, sizeof(p->roles[k].name));
        p->roles[k].role = role;
    }
    for (int i = 0; i < nr; i++)
        if (!strcmp(r[i].name, name))
            r[i].role = role;
    p->dirty = true;
    ver++;
}

bool Chasqui::setLabels(const char in[CHQ_LABELS][CHQ_LABEL + 1], char *err, size_t n)
{
    if (!owns())
        return say(err, n, "The command post that created the team sets these"), false;
    char nl[CHQ_LABELS][CHQ_LABEL + 1] = {}, b[120];
    for (int i = 0; i < CHQ_LABELS; i++) { // spaces either side go; the rest must be ^L's
        const char *s = in[i];
        while (*s == ' ')
            s++;
        copy(nl[i], s, sizeof(nl[i]));
        for (size_t l = strlen(nl[i]); l && nl[i][l - 1] == ' ';)
            nl[i][--l] = 0;
    }
    chq_make_labels(b, sizeof(b), nl);
    chq_msg_t m;
    if (!chq_parse(b, &m) || m.type != CQ_LABELS)
        return say(err, n, "Names: up to 10 letters, numbers or spaces, no |"), false;
    memcpy(labels_, m.labels, sizeof(labels_));
    if (mySt >= ST_S1 && !stOffered(mySt))
        mySt = ST_OK;
    save();
    push(b);
    logAdd(LG_TEAM, "You", "Status names sent to the team");
    ver++;
    return true;
}

bool Chasqui::setQuicks(const chq_quick_t *in, int count, char *err, size_t n)
{
    if (!owns())
        return say(err, n, "The command post that created the team sets these"), false;
    if (!in || count < 1 || count > CHQ_QUICKS)
        return say(err, n, "One to eight quick reports"), false;
    for (int i = 0; i < count; i++) {
        if (!chq_key_ok(in[i].key))
            return say(err, n, "Each report's word: 1 to 8 capital letters or numbers"), false;
        if (!chq_qtext_ok(in[i].text))
            return say(err, n, "Each report's text: 1 to 18 letters, no | or ="), false;
        for (int j = 0; j < i; j++)
            if (!strcmp(in[i].key, in[j].key))
                return say(err, n, "Two reports have the same word"), false;
    }
    chq_quick_t q[CHQ_QUICKS] = {};
    memcpy(q, in, sizeof(chq_quick_t) * (size_t)count);
    memcpy(quick_, q, sizeof(quick_));
    nq = count;
    save();
    char b[150];
    for (int part = 0; part < 4 && chq_make_qlist(b, sizeof(b), quick_, nq, part); part++)
        push(b);
    logAdd(LG_TEAM, "You", "Quick reports sent to the team");
    ver++;
    return true;
}

void Chasqui::push(const char *line)
{
    if (p->qn == kQueue) // full: the oldest goes
        p->qh = (p->qh + 1) % kQueue, p->qn--;
    copy(p->q[(p->qh + p->qn) % kQueue], line, sizeof(p->q[0]));
    p->qn++;
}

void Chasqui::sendCfg(void)
{
    char b[150];
    if (named()) {
        chq_make_labels(b, sizeof(b), labels_);
        push(b);
    }
    if (quickCustom())
        for (int part = 0; part < 4 && chq_make_qlist(b, sizeof(b), quick_, nq, part); part++)
            push(b);
    p->cfg = true, p->cfgAt = h.ms();
}

// a runner heard for the first time on this team: "the command post hears you", and the team's settings, which they
// may have missed
void Chasqui::greetNew(const char *who)
{
    for (int i = 0; i < p->ngreet; i++)
        if (!strcmp(p->greet[i], who))
            return;
    if (p->ngreet == kRunners) {
        memmove(p->greet[0], p->greet[1], sizeof(p->greet[0]) * (size_t)(kRunners - 1));
        p->ngreet--;
    }
    copy(p->greet[p->ngreet++], who, sizeof(p->greet[0]));
    char b[64];
    chq_make_know(b, sizeof(b), KW_HEARD, who);
    push(b);
    if (owns() && (named() || quickCustom()) && (!p->cfg || after(h.ms(), p->cfgAt, kCfgGapMs)))
        sendCfg();
    p->dirty = true;
}

void Chasqui::postTick(uint32_t now)
{
    if (p->dirty && after(now, p->saveAt, 5000)) // a busy team never means a write per message
        savePost();
    if (!post() || !p->qn || chan < 0)
        return;
    if ((sent && !after(now, lastSend, kGapMs)) || (p->autoSent && !after(now, p->autoAt, kAutoGapMs)))
        return;
    char e[8];
    if (!canSend(e, sizeof(e)))
        return;
    char line[150];
    copy(line, p->q[p->qh], sizeof(line));
    chq_msg_t m;
    const bool good = chq_parse(line, &m); // one that doesn't read back (a name of odd bytes) never holds up the rest
    if (good && !out(line, e, sizeof(e)))
        return; // the radio is busy: again on a later tick
    p->qh = (p->qh + 1) % kQueue, p->qn--;
    if (good)
        p->autoSent = p->lastAuto = true, p->autoAt = now;
}

// A runner's file has the same form, with only the markers it placed itself: without it, a restart left them on every
// other map with nobody able to remove them.
// "p1 <fingerprint> <on><own> <roll call>" and then a line each: R role name, G name (greeted), M a marker. Only for
// the team it was written for; anything malformed is left out
void Chasqui::savePost(void)
{
    if (p)
        p->dirty = false, p->saveAt = h.ms();
    if (!on()) {
        h.savePost("");
        return;
    }
    static char b[160]; // as in save(): called from the same deep UI-event stack
    snprintf(b, sizeof(b), "p1\t%02x%02x%02x%02x\t%d%d\t%u\n", print_[0], print_[1], print_[2], print_[3], p && p->on, p && p->own, p ? (unsigned)p->seq : 0u);
    std::string o = b;
    for (int i = 0; p && i < p->nroles; i++) {
        snprintf(b, sizeof(b), "R\t%u\t%s\n", p->roles[i].role, p->roles[i].name);
        o += b;
    }
    for (int i = 0; p && i < p->ngreet; i++)
        o += std::string("G\t") + p->greet[i] + "\n";
    for (int i = 0; i < nm; i++) {
        if (!p && !mk[i].mine)
            continue;
        snprintf(b, sizeof(b), "M\t%u\t%d\t%s\t%.5f,%.5f\t%s\t%s\n", mk[i].kind, mk[i].mine, mk[i].id, mk[i].lat, mk[i].lon,
                 mk[i].owner, mk[i].label);
        o += b;
    }
    h.savePost(o);
}

void Chasqui::loadPost(void)
{
    std::string d;
    if (!h.loadPost(d) || d.size() > 16384)
        return;
    char fp[12];
    snprintf(fp, sizeof(fp), "%02x%02x%02x%02x", print_[0], print_[1], print_[2], print_[3]);
    bool head = false;
    for (size_t at = 0; at < d.size();) {
        size_t end = d.find('\n', at);
        if (end == std::string::npos)
            break; // a line cut short is left out
        std::string l = d.substr(at, end - at);
        at = end + 1;
        if (l.size() > 158 || l.find('\0') != std::string::npos)
            continue;
        std::string f[7];
        int k = 0;
        for (size_t a = 0; k < 7; k++) {
            const size_t t = k < 6 ? l.find('\t', a) : std::string::npos;
            f[k] = l.substr(a, t == std::string::npos ? std::string::npos : t - a);
            if (t == std::string::npos) {
                k++;
                break;
            }
            a = t + 1;
        }
        auto digit = [](const std::string &s, int max) { return s.size() == 1 && s[0] >= '0' && s[0] <= '0' + max ? s[0] - '0' : -1; };
        if (!head) { // the first line says whose file it is
            if (k != 4 || f[0] != "p1" || f[1] != fp || f[2].size() != 2 || f[3].empty() || f[3].size() > 3 ||
                f[3].find_first_not_of("0123456789") != std::string::npos)
                return;
            head = true;
            if (!p)
                continue;
            p->on = f[2][0] == '1', p->own = f[2][1] == '1';
            p->seq = (uint16_t)atoi(f[3].c_str());
        } else if (p && f[0] == "R" && k == 3) {
            const int role = digit(f[1], RL_N - 1);
            if (role > 0 && !f[2].empty() && p->nroles < kRunners) {
                chq_clean(f[2].c_str(), p->roles[p->nroles].name, sizeof(p->roles[0].name));
                p->roles[p->nroles++].role = (uint8_t)role;
            }
        } else if (p && f[0] == "G" && k == 2) {
            if (!f[1].empty() && p->ngreet < kRunners)
                chq_clean(f[1].c_str(), p->greet[p->ngreet++], sizeof(p->greet[0]));
        } else if (f[0] == "M" && k == 7) {
            const int kind = digit(f[1], MK_N - 1), mine = digit(f[2], 1);
            double la, lo;
            char owner[32], lab[25];
            chq_clean(f[5].c_str(), owner, sizeof(owner));
            chq_clean(f[6].c_str(), lab, sizeof(lab));
            if (kind >= 0 && mine >= (p ? 0 : 1) && chq_id_ok(f[3].c_str()) && chq_parse_ll(f[4].c_str(), &la, &lo) && owner[0] && nm < kMarks)
                markPut(owner, f[3].c_str(), kind, la, lo, lab, mine == 1), mk[nm - 1].old = true;
        }
    }
    if (p)
        p->dirty = false;
}

void Chasqui::distBearing(double la1, double lo1, double la2, double lo2, double &km, int &deg)
{
    const double R = 6371.0088, d2r = M_PI / 180.0;
    double p1 = la1 * d2r, p2 = la2 * d2r, dp = (la2 - la1) * d2r, dl = (lo2 - lo1) * d2r;
    double a = sin(dp / 2) * sin(dp / 2) + cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
    km = 2 * R * atan2(sqrt(a), sqrt(1 - a));
    double y = sin(dl) * cos(p2), x = cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl);
    double b = atan2(y, x) / d2r;
    deg = ((int)lround(b) % 360 + 360) % 360;
}
} // namespace hx
