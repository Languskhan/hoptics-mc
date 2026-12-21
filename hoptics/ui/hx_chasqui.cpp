// Hoptics Chasqui, the runner's side (hx_chasqui.h). MIT licence, see LICENSE.
#include "hx_chasqui.h"
#include <cmath>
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
    char b[512];
    if (on()) {
        char l[96], q[300];
        chq_make_labels(l, sizeof(l), labels_);
        int k = 0;
        q[0] = 0;
        for (int i = 0; i < nq; i++)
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
    int c = h.addChannel(s, key);
    wipe(key, sizeof(key));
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
    save();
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
        else { // full: the oldest goes
            const uint32_t now = h.ms();
            uint32_t old = 0;
            k = 0;
            for (int i = 0; i < nm; i++)
                if (now - mk[i].ms >= old)
                    old = now - mk[i].ms, k = i;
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
}

void Chasqui::markDel(const char *owner, const char *id)
{
    for (int i = 0; i < nm; i++)
        if (!strcmp(mk[i].owner, owner) && !strcmp(mk[i].id, id)) {
            memmove(&mk[i], &mk[i + 1], sizeof(Mark) * (size_t)(nm - i - 1));
            nm--;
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
    u->seenMs = now;
    u->hops = hops;
    if (m.has_pos && m.type != CQ_MARK) {
        u->hasPos = true;
        u->lat = m.lat, u->lon = m.lon;
        u->posMs = now;
    }
    switch (m.type) {
    case CQ_POS:
        u->st = m.st, u->help = m.st == ST_HELP;
        break;
    case CQ_STAT:
        u->st = m.st, u->help = m.st == ST_HELP;
        copy(u->note, m.note, sizeof(u->note));
        break;
    case CQ_HELP:
        // the alarm: a new call for help, or the same caller again a minute or more later (a flood of the same
        // call can't keep waking and sounding the radio)
        if (!u->help || !u->alarmMs || after(now, u->alarmMs, kAlarmGapMs)) {
            helpN++;
            copy(helpFrom, who, sizeof(helpFrom));
            u->alarmMs = now | 1;
        }
        u->st = ST_HELP, u->help = true;
        copy(u->note, m.note, sizeof(u->note));
        break;
    case CQ_ROLL: {
        // a new roll call waits for this runner's answer; one heard again doesn't ask again, and one already
        // answered (even before another command post's) stays answered. v2: the same roll call again, by name, asks
        // the runners named (who haven't answered) once more, and nobody else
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
            roll_.count++;
        }
        break;
    }
    case CQ_ANS:
        u->st = m.st, u->help = m.st == ST_HELP, u->ansSeq = m.seq;
        break;
    case CQ_MARK:
        markPut(who, m.id, m.kind, m.lat, m.lon, m.note, false);
        break;
    case CQ_UNMARK:
        markDel(who, m.id);
        break;
    case CQ_LABELS:
        if (!memcmp(labels_, m.labels, sizeof(labels_)))
            break; // the same names again (after each roll call): no flash write
        memcpy(labels_, m.labels, sizeof(labels_));
        if (mySt >= ST_S1 && !stOffered(mySt)) // a button the command post took away: back to OK, nothing sent
            mySt = ST_OK;
        save();
        break;
    case CQ_QUICK: // a quick report: under the sender's name, and a pin on the map when it came with a position
        copy(u->note, m.note[0] ? m.note : m.key, sizeof(u->note));
        if (m.has_pos) {
            char id[4];
            quickId(m.key, id);
            markPut(who, id, quickKind(m.key), m.lat, m.lon, m.note[0] ? m.note : m.key, false);
        }
        break;
    case CQ_KNOW: {
        char me[32];
        chq_clean(h.myName(), me, sizeof(me));
        if (!strcmp(m.names, me)) {
            if (m.kind == KW_HEARD)
                heardN++;
            else if (helpOn) { // your call for help has an answer: the repeats stop, and the screen says who
                char t[48];
                snprintf(t, sizeof(t), m.kind == KW_ACK ? "%s has your call" : "%s is on the way", who);
                ackAdd(t);
            }
        } else if (m.kind == KW_ENRT)
            for (int i = 0; i < nr; i++)
                if (!strcmp(r[i].name, m.names))
                    snprintf(r[i].note, sizeof(r[i].note), "%s is on the way", who);
        break;
    }
    case CQ_QLIST: { // the team's quick reports, in parts: taken once every part of the list is in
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
        break;
    }
    default: // a report: the chat shows it
        break;
    }
    sortRunners();
    ver++;
    return true;
}

// ------------------------------------------------------------------ out
bool Chasqui::canSend(char *err, size_t n)
{
    if (!on())
        return say(err, n, "Join a team first"), false;
    chan = find(); // checked again just before anything goes out
    if (chan < 0)
        return say(err, n, "The team's channel isn't on this radio: leave the team and join again"), false;
    const uint32_t now = h.ms();
    if (sent && !after(now, lastSend, kGapMs)) {
        char b[48];
        snprintf(b, sizeof(b), "Wait %u s", (unsigned)((kGapMs - (now - lastSend) + 999) / 1000));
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
    mySt = (uint8_t)st;
    helpOn = false, nAck = 0; // OK again (or any status): the call for help is over
    save();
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
    return true;
}

bool Chasqui::help(const char *note, char *err, size_t n)
{
    if (!canSend(err, n))
        return false;
    double la = 0, lo = 0;
    bool has = h.myPos(la, lo);
    char b[120];
    chq_make_help(b, sizeof(b), has, la, lo, note);
    if (!out(b, err, n))
        return false;
    mySt = ST_HELP;
    chq_clean(note ? note : "", helpLine, sizeof(helpLine)); // the note goes again with each repeat
    helpOn = true, helpAt = h.ms(), helpTries = 1, nAck = 0;
    save();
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
    }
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
    return true;
}

bool Chasqui::mark(int kind, double la, double lo, const char *label, char *err, size_t n)
{
    if (kind < 0 || kind >= MK_N || !(la >= -90 && la <= 90 && lo >= -180 && lo <= 180))
        return say(err, n, "Bad marker"), false;
    if (!canSend(err, n))
        return false;
    static const char A[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    char id[4] = {};
    for (int tries = 0;; tries++) { // a fresh id among this runner's own markers
        uint8_t rnd[3];
        h.random(rnd, sizeof(rnd));
        for (int i = 0; i < 3; i++)
            id[i] = A[rnd[i] % 36];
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
    return true;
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
    if (!on() || chan < 0)
        return;
    char e[8];
    // v2: NEED HELP again every 30 s, three repeats at most, until someone answers it (^K) or you change status
    if (helpOn && helpRep && mySt == ST_HELP && !nAck && helpTries < 4 && after(now, helpAt, 30000u * (uint32_t)helpTries)) {
        double la = 0, lo = 0;
        const bool has = h.myPos(la, lo);
        char b[120];
        chq_make_help(b, sizeof(b), has, la, lo, helpLine);
        if (canSend(e, sizeof(e)) && out(b, e, sizeof(e)))
            helpTries++;
        else
            helpAt = now - 30000u * (uint32_t)helpTries + 3000; // too soon or busy: again in 3 s
    }
    // v2: a roll call answers itself after a minute, if you chose that
    if (autoAns && roll_.seq && roll_.open && !roll_.answered && after(now, roll_.ms, 60000)) {
        if (answerRoll(e, sizeof(e)))
            autoN++, ver++;
        else
            roll_.ms = now - 60000 + 3000;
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
