// Hoptics Zero: the screens' model, backed by a MeshCore companion over a link. One command is in flight at a
// time (the companion answers in order), so each answer belongs to the command that is waiting. MIT licence.
#include "zero_model.h"
#include "chq_fmt.h"
#include <algorithm>
#include <climits>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <ctime>
#include <dirent.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <strings.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

namespace hz
{

namespace
{
// companion protocol (MeshCore examples/companion_radio/MyMesh.cpp)
enum : uint8_t {
    CMD_APP_START = 1, CMD_SEND_TXT_MSG = 2, CMD_SEND_CHANNEL_TXT_MSG = 3, CMD_GET_CONTACTS = 4, CMD_SEND_SELF_ADVERT = 7,
    CMD_SET_ADVERT_NAME = 8, CMD_SYNC_NEXT_MESSAGE = 10, CMD_SET_RADIO_PARAMS = 11, CMD_SET_RADIO_TX_POWER = 12,
    CMD_RESET_PATH = 13, CMD_SET_ADVERT_LATLON = 14, CMD_DEVICE_QUERY = 22, CMD_GET_CONTACT_BY_KEY = 30, CMD_GET_CHANNEL = 31, CMD_SET_CHANNEL = 32,
    CMD_SET_OTHER_PARAMS = 38, CMD_GET_STATS = 56, CMD_SET_AUTOADD_CONFIG = 58, CMD_GET_AUTOADD_CONFIG = 59,
    CMD_ADD_UPDATE_CONTACT = 9, CMD_REMOVE_CONTACT = 15, CMD_IMPORT_CONTACT = 18, RESP_CONTACT_MSG_RECV = 7, RESP_CHANNEL_MSG_RECV = 8,
    CMD_SEND_TRACE_PATH = 36, CMD_SET_PATH_HASH_MODE = 61, CMD_SEND_LOGIN = 26, CMD_SEND_STATUS_REQ = 27, CMD_SEND_BINARY_REQ = 50,
    RESP_OK = 0, RESP_ERR = 1, RESP_CONTACTS_START = 2, RESP_CONTACT = 3, RESP_END_OF_CONTACTS = 4, RESP_SELF_INFO = 5,
    RESP_SENT = 6, RESP_NO_MORE_MESSAGES = 10, RESP_DEVICE_INFO = 13, RESP_CONTACT_MSG_RECV_V3 = 16,
    RESP_CHANNEL_MSG_RECV_V3 = 17, RESP_CHANNEL_INFO = 18, RESP_STATS = 24, RESP_AUTOADD_CONFIG = 25,
    PUSH_ADVERT = 0x80, PUSH_PATH_UPDATED = 0x81, PUSH_SEND_CONFIRMED = 0x82, PUSH_MSG_WAITING = 0x83,
    PUSH_LOG_RX_DATA = 0x88, PUSH_TRACE_DATA = 0x89, PUSH_NEW_ADVERT = 0x8A, PUSH_CONTACT_DELETED = 0x8F,
    PUSH_LOGIN_OK = 0x85, PUSH_LOGIN_FAIL = 0x86, PUSH_STATUS = 0x87, PUSH_BINARY = 0x8C,
};
constexpr uint8_t APP_VER = 3; // the V3 message frames (with SNR)
// remote admin: what the one waiting request is, and the request types a repeater or room server answers
// (the same ones hoptics/roles/companion/UITask.cpp sends)
enum : uint8_t { R_NONE, R_LOGIN, R_STATUS, R_NEIGH, R_TELEM, R_ACL };
constexpr uint8_t REQ_STATUS = 0x01, REQ_TELEMETRY = 0x03, REQ_ACCESS_LIST = 0x05, REQ_NEIGHBOURS = 0x06;
constexpr uint8_t TXT_CLI = 1; // a text message that is a command line (and its reply)
template <typename T> T rdAt(const uint8_t *p, size_t at)
{
    T v;
    memcpy(&v, p + at, sizeof(T));
    return v;
}
void randomBytes(uint8_t *out, size_t n) // only to keep two requests' packets apart, not for secrets
{
    if (getrandom(out, n, GRND_NONBLOCK) == (ssize_t)n)
        return;
    uint32_t x = (uint32_t)time(nullptr) ^ (uint32_t)(uintptr_t)out ^ 0x9E3779B9u;
    for (size_t i = 0; i < n; i++)
        x = x * 1664525u + 1013904223u, out[i] = (uint8_t)(x >> 24);
}
// the companion's contact auto-add bits (MeshCore's autoadd_config) and its telemetry answer modes
constexpr uint8_t ADD_OVERWRITE = 1 << 0, ADD_CHAT = 1 << 1, ADD_REP = 1 << 2, ADD_ROOM = 1 << 3, ADD_SENSOR = 1 << 4;
constexpr uint8_t ADD_TYPES = ADD_CHAT | ADD_REP | ADD_ROOM | ADD_SENSOR;
constexpr uint8_t TEL_MAX = 2; // deny, favourites only, anyone
uint8_t addBit(const char *k)
{
    return !strcmp(k, "add_chat") ? ADD_CHAT : !strcmp(k, "add_rep") ? ADD_REP : !strcmp(k, "add_room") ? ADD_ROOM : !strcmp(k, "add_sensor") ? ADD_SENSOR : 0;
}

uint32_t timeoutFor(uint8_t kind) { return kind == 2 /*K_CONTACTS*/ ? 15000 : 4000; }

std::vector<uint8_t> frame(std::initializer_list<uint8_t> head) { return std::vector<uint8_t>(head); }
void put32(std::vector<uint8_t> &f, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        f.push_back((uint8_t)(v >> (8 * i)));
}

bool safeName(const char *n) // a data file name: letters, digits, '_', '-', '.', never a path
{
    if (!n || !*n || n[0] == '.' || strlen(n) > 64)
        return false;
    for (const char *p = n; *p; p++)
        if (!(isalnum((unsigned char)*p) || *p == '_' || *p == '-' || *p == '.'))
            return false;
    return true;
}

std::string readSmall(const std::string &p, size_t max = 64)
{
    FILE *f = fopen(p.c_str(), "re");
    if (!f)
        return "";
    char b[128] = {};
    size_t n = fread(b, 1, std::min(max, sizeof(b) - 1), f);
    fclose(f);
    b[n] = 0;
    return b;
}

// first /sys/class/power_supply entry of a type ("Battery"), "" when none
std::string supply(const char *type)
{
    DIR *d = opendir("/sys/class/power_supply");
    if (!d)
        return "";
    std::string found;
    for (dirent *e; (e = readdir(d));) {
        if (e->d_name[0] == '.')
            continue;
        std::string base = std::string("/sys/class/power_supply/") + e->d_name;
        if (readSmall(base + "/type").rfind(type, 0) == 0) {
            found = base;
            break;
        }
    }
    closedir(d);
    return found;
}
} // namespace

ZeroModel::ZeroModel(std::string dataDir) : dir(std::move(dataDir))
{
    mkdir(dir.c_str(), 0700);
    loadPrefs();
    std::string d; // the noise history (see poll): only if recent, whole readings, and sane values
    if (loadData("noise.bin", d) && d.size() >= 4 && d.size() <= 4 + sizeof(noise) && (d.size() - 4) % 2 == 0) {
        uint32_t t;
        memcpy(&t, d.data(), 4);
        const uint32_t n = now();
        if (n && t <= n && n - t < 86400) { // within the chart's 24 hours: kept, with the time it was off as a gap
            int16_t tmp[288];
            const int cnt = (int)((d.size() - 4) / 2);
            memcpy(tmp, d.data() + 4, (size_t)cnt * 2);
            noiseN = 0;
            for (int i = 0; i < cnt; i++)
                if ((tmp[i] <= -20 && tmp[i] >= -150) || tmp[i] == 0) // 0: a gap, kept as one
                    noise[noiseN++] = tmp[i];
            // one empty reading per 5 minutes it was off (the next real one comes in at start), oldest dropped
            int gaps = std::min<int>(288, (int)((n - t) / 300));
            if (gaps > 0) {
                const int keep = std::max(0, std::min(noiseN, 288 - gaps));
                memmove(noise, noise + (noiseN - keep), sizeof(noise[0]) * (size_t)keep);
                noiseN = keep;
                while (gaps-- > 0 && noiseN < 288)
                    noise[noiseN++] = 0;
            }
        }
    }
}

void ZeroModel::addLink(const std::string &name, const std::string &target)
{
    if (target.rfind("mt-", 0) == 0) { // a Meshtastic radio: mt-serial:/dev/ttyACM0 or mt-tcp:IP:4403
        const size_t idx = mtLinks.size();
        mtLinks.emplace_back(new MtLink(name, target));
        MtLink::Events e;
        e.packet = [this, idx](const MtPacket &p) { onMtPacket(idx, p); };
        e.node = [this, idx](const MtNodeInfo &n) { onMtNode(idx, n); };
        e.myNode = [this](uint32_t n) { mtSelf = n; };
        e.state = [this, name](bool up) {
            if (ui)
                ui->toast(up ? "Meshtastic radio connected" : "Meshtastic radio lost");
            cver++;
        };
        mtLinks.back()->setEvents(e);
        cver++;
        return;
    }
    const size_t idx = links.size();
    links.emplace_back(new CompanionLink(name, target));
    CompanionLink::Events e;
    e.frame = [this, idx](const uint8_t *p, size_t n) { onFrame(idx, p, n); };
    e.state = [this, idx](bool up) { onState(idx, up); };
    links.back()->setEvents(e);
}

const char *ZeroModel::linkSummary()
{
    summary.clear();
    for (auto &l : mtLinks) {
        if (!summary.empty())
            summary += "  ";
        summary += l->name() + (l->up() ? ": up" : everUp.count("mt:" + l->name()) && everUp["mt:" + l->name()] ? ": down" : ": not connected");
    }
    for (auto &l : links) {
        if (!summary.empty())
            summary += "  ";
        summary += l->name() + (l->up() ? ": up" : ": down");
    }
    return summary.c_str();
}

std::string ZeroModel::linksDown(bool meshtastic, bool droppedOnly) const
{
    std::string s;
    auto check = [&](const std::string &name, bool up) {
        bool &seen = everUp[(meshtastic ? "mt:" : "mc:") + name];
        seen = seen || up;
        if (!up && (seen || !droppedOnly))
            s += (s.empty() ? "" : ", ") + name;
    };
    if (meshtastic)
        for (auto &l : mtLinks)
            check(l->name(), l->up());
    else
        for (auto &l : links)
            check(l->name(), l->up());
    return s;
}

void ZeroModel::pollFds(std::vector<int> &out) const
{
    for (auto &l : links)
        if (l->up())
            out.push_back(l->fdForPoll());
    if (gps && gps->fd() >= 0)
        out.push_back(gps->fd());
    for (auto &l : mtLinks)
        if (l->up())
            out.push_back(l->fdForPoll());
    if (appListen >= 0)
        out.push_back(appListen);
    if (appFd >= 0)
        out.push_back(appFd);
}

ZeroModel::~ZeroModel() // the links first: closing one tells this object, whose queue must still be there
{
    ui = nullptr;
    links.clear(), mtLinks.clear();
}

void ZeroModel::onState(size_t link, bool up)
{
    if (link != 0) {
        if (up) { // a second radio: start it so it sends what it hears
            std::vector<uint8_t> f = frame({CMD_APP_START, APP_VER, 0, 0, 0, 0, 0, 0});
            const char *n = "Hoptics Zero";
            f.insert(f.end(), n, n + strlen(n));
            links[link]->send(f.data(), f.size());
        }
        if (ui)
            ui->toast(up ? "Second radio connected" : "Second radio lost");
        return;
    }
    if (!up && ui) { // what was still waiting to go never went
        if (inFlight && (flightKind == K_DM || flightKind == K_CHAN))
            ui->onDelivered(flightId, false);
        for (const Cmd &c : q)
            if (c.kind == K_DM || c.kind == K_CHAN)
                ui->onNotSent(c.id);
    }
    q.clear();
    inFlight = false;
    if (up) {
        requestAll();
    } else {
        for (auto &a : acks) // nothing will come back for these now
            if (ui)
                ui->onDelivered(a.id, false);
        acks.clear();
        if (ui)
            ui->toast("Radio link lost: reconnecting");
    }
}

void ZeroModel::requestAll()
{
    queue(K_DEVQ, frame({CMD_DEVICE_QUERY, APP_VER}));
    std::vector<uint8_t> s = frame({CMD_APP_START, APP_VER, 0, 0, 0, 0, 0, 0});
    const char *n = "Hoptics Zero";
    s.insert(s.end(), n, n + strlen(n));
    queue(K_START, s);
    if (now() && links[0]->target().rfind("serial:", 0) == 0) { // most USB boards forget the time without power, and the mesh
        std::vector<uint8_t> t = frame({6});                     // ignores adverts older than the last. It only moves forward
        put32(t, now());
        queue(K_OK, t);
    }
    queue(K_AUTOADD, frame({CMD_GET_AUTOADD_CONFIG})); // an older radio answers ERR: its auto-add rows stay hidden
    queue(K_CONTACTS, frame({CMD_GET_CONTACTS}));
    for (uint8_t i = 0; i < maxChannels && i < 40; i++)
        queue(K_CHANNEL, frame({CMD_GET_CHANNEL, i}), i);
    queue(K_SYNC, frame({CMD_SYNC_NEXT_MESSAGE}));
    statsAt = 0;
}

void ZeroModel::queue(Kind k, std::vector<uint8_t> f, uint32_t id)
{
    if (q.size() > 200) // never grow without end if the radio stops answering
        return;
    q.push_back({std::move(f), k, id});
}

void ZeroModel::done()
{
    inFlight = false;
}

void ZeroModel::pump(uint32_t ms)
{
    if (links.empty() || !links[0]->up())
        return;
    // the app reading the contacts waits as long as the screens do: with an app that asks only for what changed, the
    // radio can go through hundreds of them before it has anything to send
    const uint8_t waitAs = flightKind == K_APP && !appFrame.empty() && appFrame[0] == CMD_GET_CONTACTS ? (uint8_t)K_CONTACTS : (uint8_t)flightKind;
    if (inFlight && (int32_t)(ms - flightAt) > (int32_t)timeoutFor(waitAs)) {
        // no answer (a phone app may own the companion, or it dropped the command): give up on this one
        if ((flightKind == K_DM || flightKind == K_CHAN) && ui)
            ui->onDelivered(flightId, false);
        if (flightKind == K_DELCHAN) // hidden already: ask whether the radio still has it
            queue(K_CHANNEL, frame({CMD_GET_CHANNEL, (uint8_t)flightId}), flightId);
        inFlight = false;
    }
    while (!inFlight && !q.empty() && q.front().kind == K_APP && q.front().frame[0] == CMD_SYNC_NEXT_MESSAGE) {
        q.pop_front(); // in turn, so the app's answers stay in the order it asked
        appFetch();
    }
    if (inFlight || q.empty())
        return;
    Cmd c = std::move(q.front());
    q.pop_front();
    if (c.kind == K_APP && c.frame[0] == CMD_DEVICE_QUERY && c.frame.size() > 1) {
        appVer = c.frame[1];
        c.frame[1] = std::max(appVer, APP_VER); // the radio keeps one version for everyone: never below the screens'
    }
    // the radio's private key and a factory reset are never reachable over the network: do those on USB.
    // Refused in turn, so the app's answers stay in the order it asked
    if (c.kind == K_APP && (c.frame[0] == 23 || c.frame[0] == 24 || c.frame[0] == 51)) {
        const uint8_t err[2] = {RESP_ERR, 6};
        appSend(err, 2);
        return;
    }
    if (!links[0]->send(c.frame.data(), c.frame.size())) {
        if ((c.kind == K_DM || c.kind == K_CHAN) && ui)
            ui->onNotSent(c.id);
        return;
    }
    flightTapped = !c.frame.empty() && (c.frame[0] == CMD_SEND_TXT_MSG || c.frame[0] == CMD_SEND_CHANNEL_TXT_MSG || c.frame[0] == CMD_SEND_SELF_ADVERT);
    if (sentTap && flightTapped)
        sentTap(c.frame, c.kind == K_DM || c.kind == K_CHAN ? c.id : 0);
    inFlight = true;
    if (c.kind == K_APP)
        appFrame = c.frame;
    flightKind = c.kind;
    flightId = c.id;
    if (c.kind == K_RADIO)
        flightFrame = c.frame;
    flightAt = ms;
    if (c.kind == K_CONTACTS)
        incoming.clear();
}

void ZeroModel::poll(uint32_t ms)
{
    nowMs = ms;
    for (auto &l : links)
        l->poll(ms);
    if (gps)
        gps->poll(ms);
    pushPosition(ms);
    for (auto &l : mtLinks)
        l->poll(ms);
    appPoll();
    if (radioUp() && (statsAt == 0 || (int32_t)(ms - statsAt) > 10000)) {
        statsAt = ms | 1;
        for (uint8_t t = 0; t < 3; t++)
            queue(K_STATS, frame({CMD_GET_STATS, t}));
    }
    for (size_t i = 0; i < mtAcks.size();) { // Meshtastic DMs never answered
        if ((int32_t)(ms - mtAcks[i].deadline) > 0) {
            if (ui)
                ui->onDelivered(mtAcks[i].id, false);
            mtAcks.erase(mtAcks.begin() + (long)i);
        } else {
            i++;
        }
    }
    for (size_t i = 0; i < acks.size();) { // DMs whose ACK never came
        if ((int32_t)(ms - acks[i].deadline) > 0) {
            if (ui)
                ui->onDelivered(acks[i].id, false);
            acks.erase(acks.begin() + (long)i);
        } else {
            i++;
        }
    }
    if (st.noiseFloor && (noiseAt == 0 || (int32_t)(ms - noiseAt) > 300000)) {
        noiseAt = ms | 1;
        if (noiseN == 288) {
            memmove(noise, noise + 1, sizeof(noise) - sizeof(noise[0]));
            noiseN--;
        }
        noise[noiseN++] = st.noiseFloor;
        // kept on the card (time of the newest + readings), so the 24-hour chart survives a restart
        std::string d(reinterpret_cast<const char *>(noise), sizeof(noise[0]) * (size_t)noiseN);
        const uint32_t t = now();
        d.insert(0, reinterpret_cast<const char *>(&t), 4);
        saveData("noise.bin", d);
    }
    pump(ms);
}

ZeroModel::Full *ZeroModel::byPrefix(const uint8_t key[6])
{
    for (auto &f : contacts)
        if (!memcmp(f.pub, key, 6))
            return &f;
    return nullptr;
}
ZeroModel::Full *ZeroModel::repeaterByHash(const uint8_t *h, size_t n)
{
    Full *found = nullptr;
    for (auto &f : contacts)
        if (f.c.type == hx::NodeType::Repeater && n && n <= 6 && !memcmp(f.c.key, h, n)) {
            if (found)
                return nullptr; // two repeaters share it: can't say which
            found = &f;
        }
    return found;
}

const ZeroModel::Full *ZeroModel::byPrefix(const uint8_t key[6]) const
{
    return const_cast<ZeroModel *>(this)->byPrefix(key);
}

void ZeroModel::parseContact(Reader &r, bool saved)
{
    Full f;
    f.saved = saved;
    const uint8_t *const rec = r.p + r.i; // the record as it came: key 32, type, flags, path length, path 64, name 32, last advert, lat, lon
    constexpr size_t kRec = 32 + 3 + 64 + 32 + 12;
    r.bytes(f.pub, 32);
    const uint8_t type = r.u8(), flags = r.u8(), opl = r.u8();
    r.skip(64);
    uint8_t name[32];
    r.bytes(name, 32);
    const uint32_t lastAdv = r.u32();
    if (!r.ok)
        return; // too short: not a contact
    int32_t la = (int32_t)r.u32(), lo = (int32_t)r.u32();
    const uint32_t lastMod = r.u32();
    memcpy(f.c.key, f.pub, 6);
    safeText(f.c.name, sizeof(f.c.name), name, 32);
    f.c.type = type <= 4 ? (hx::NodeType)type : hx::NodeType::Unknown;
    f.c.pathLen = opl == 0xFF ? -1 : (int8_t)(opl & 63);
    f.c.lastAdvert = lastAdv;
    f.c.lastHeard = r.ok ? lastMod : 0;
    f.c.favourite = flags & 1;
    if (r.ok && (la || lo) && la >= -90000000 && la <= 90000000 && lo >= -180000000 && lo <= 180000000) {
        f.c.hasPos = true;
        f.c.lat = la;
        f.c.lon = lo;
    }
    for (size_t i = 0; r.ok && saved && i < favs.size(); i++) {
        if (memcmp(favs[i].pub, f.pub, 32) || (inFlight && flightKind == K_CONTACTS))
            continue;
        const bool on = favs[i].on, late = (int32_t)(nowMs - favs[i].until) >= 0;
        favs.erase(favs.begin() + (long)i);
        if (late || f.c.favourite == on)
            break;
        std::vector<uint8_t> u = frame({CMD_ADD_UPDATE_CONTACT});
        u.insert(u.end(), rec, rec + kRec);
        u[1 + 33] = (uint8_t)(on ? flags | 1 : flags & ~1);
        put32(u, lastMod);
        queue(K_OK, u);
        std::vector<uint8_t> g = frame({CMD_GET_CONTACT_BY_KEY}); // and read back: what shows is what the radio kept
        g.insert(g.end(), f.pub, f.pub + 32);
        queue(K_CONTACT, g);
        f.c.favourite = on;
        break;
    }
    if (inFlight && flightKind == K_CONTACTS) {
        if (incoming.size() < 2000)
            incoming.push_back(f);
        return;
    }
    if (Full *old = byPrefix(f.pub)) {
        f.c.lastHeard = std::max(f.c.lastHeard, old->c.lastHeard);
        *old = f;
    } else if (contacts.size() < 2000) {
        contacts.push_back(f);
    }
    cver++;
    if (ui)
        ui->onContactsChanged();
}

void ZeroModel::onMessageFrame(Reader &r, uint8_t code)
{
    const uint8_t *p = r.p;
    const bool dm = code == RESP_CONTACT_MSG_RECV_V3;
    hx::Message m;
    m.snr4 = r.s8();
    r.skip(2);
    m.conv.dm = dm;
    if (dm)
        r.bytes(m.conv.key, 6);
    else
        m.conv.channel = r.u8();
    if (!dm && m.conv.channel >= 40)
        return; // MeshCore has slots 0-39 only (40 and up are the Zero's own chats, e.g. Meshtastic)
    const uint8_t pl = r.u8(), type = r.u8();
    m.time = r.u32();
    uint8_t author[4] = {};
    if (dm && type == 2)
        r.bytes(author, 4); // a room server post: who wrote it
    if (!r.ok)
        return; // too short
    if (type == TXT_CLI) { // a repeater's (or room server's) command line answering: the Manage screen's
        if (dm && ui) {
            char text[180];
            safeText(text, sizeof(text), p + r.i, r.left());
            ui->onRemoteReply(m.conv.key, text);
        }
        return;
    }
    m.pathLen = pl == 0xFF ? -1 : (int8_t)(pl & 63);
    char text[180];
    safeText(text, sizeof(text), p + r.i, r.left());
    std::string body = text;
    if (dm) {
        const Full *c = byPrefix(m.conv.key);
        snprintf(m.from, sizeof(m.from), "%s", c ? c->c.name : "Unknown");
        if (type == 2)
            for (auto &f : contacts)
                if (!memcmp(f.pub, author, 4)) {
                    snprintf(m.from, sizeof(m.from), "%s", f.c.name);
                    break;
                }
    } else { // "Name: text"
        const size_t sep = body.find(": ");
        if (sep != std::string::npos && sep < sizeof(m.from)) {
            snprintf(m.from, sizeof(m.from), "%.*s", (int)sep, body.c_str());
            body = body.substr(sep + 2);
        }
    }
    m.text = body.c_str();
    if (ui)
        ui->onMessage(m);
}

void ZeroModel::onFrame(size_t link, const uint8_t *p, size_t n)
{
    if (!n || link >= links.size())
        return;
    Reader r(p, n);
    const uint8_t code = r.u8();

    if (link == 0 && code >= 0x80 && code != PUSH_MSG_WAITING)
        appSend(p, n); // the phone app gets every push, as if it were talking to the radio itself (a message is
                       // announced once the Zero has it: appKeep)
    if (code == PUSH_LOG_RX_DATA) { // every packet the radio heard: the Live tab
        const int8_t snr4 = r.s8();
        const int8_t rssi = r.s8();
        if (!r.ok || !r.left())
            return;
        hx::Packet pk;
        if (!decodePacket(p + r.i, r.left(), pk))
            return;
        pk.time = now();
        pk.rssi = rssi;
        pk.snr4 = snr4;
        if (link != 0) // a second radio: say which one heard it
            snprintf(pk.via, sizeof(pk.via), "%s", links[link]->name().c_str());
        if (link == 0 && pk.type == hx::PktType::Advert && pk.hasFromKey)
            if (Full *c = byPrefix(pk.fromKey)) {
                c->c.lastHeard = pk.time;
                cver++;
            }
        // a flood came through a repeater: what we heard was that repeater's own transmission, so it was heard
        // just now. Only a hash of two or more bytes that matches one known repeater counts (one byte is too often
        // shared to say whose it was)
        if (link == 0 && !pk.direct && pk.type != hx::PktType::Trace && pk.pathLen > 0 && pk.hashSize >= 2 &&
            pk.hashSize <= 3) { // (a TRACE's path is the SNRs each hop measured, not hashes)
            const size_t at = (size_t)(pk.pathLen - 1) * pk.hashSize;
            if (at + pk.hashSize <= sizeof(pk.path))
                if (Full *c = repeaterByHash(pk.path + at, pk.hashSize)) {
                    c->c.lastHeard = pk.time;
                    cver++;
                }
        }
        tapRaw = p + r.i, tapRawLen = r.left(); // the bytes as heard, for the TV's Packets page (this call only)
        logPacket(pk, links[link]->name());
        tapRaw = nullptr, tapRawLen = 0;
        if (ui)
            ui->onPacket(pk);
        return;
    }
    if (link != 0)
        return; // the second radios only feed the Live tab (for now)

    switch (code) {
    case PUSH_MSG_WAITING:
        queue(K_SYNC, frame({CMD_SYNC_NEXT_MESSAGE}));
        return;
    case PUSH_SEND_CONFIRMED: {
        const uint32_t ack = r.u32();
        if (!r.ok)
            return;
        for (size_t i = 0; i < acks.size(); i++)
            if (acks[i].ack == ack) {
                if (ui)
                    ui->onDelivered(acks[i].id, true);
                acks.erase(acks.begin() + (long)i);
                break;
            }
        return;
    }
    case PUSH_NEW_ADVERT:
        if (!(inFlight && flightKind == K_CONTACTS)) {
            parseContact(r, false); // the radio tells of it, but left it out of its list
        }
        return;
    case PUSH_ADVERT:
    case PUSH_PATH_UPDATED: {
        uint8_t key[32];
        if (!r.bytes(key, 32))
            return;
        std::vector<uint8_t> f = frame({CMD_GET_CONTACT_BY_KEY});
        f.insert(f.end(), key, key + 32);
        queue(K_CONTACT, f);
        if (code == PUSH_ADVERT)
            if (Full *c = byPrefix(key)) {
                c->c.lastHeard = now();
                cver++;
            }
        return;
    }
    case PUSH_TRACE_DATA: { // [reserved, path length, flags, tag 4, auth 4, the path, an SNR per step, the last step's SNR]
        r.u8();
        const uint8_t len = r.u8(), flags = r.u8(), sz = flags & 3;
        const uint32_t tag = r.u32();
        r.u32();
        uint8_t path[255];
        int8_t snrs[256];
        const size_t steps = (size_t)(len >> sz) + 1;
        if (!r.bytes(path, len) || !r.bytes(snrs, steps))
            return;
        if (traceTap)
            traceTap(tag, flags, path, len, snrs, steps);
        return;
    }
    case PUSH_LOGIN_OK:
    case PUSH_LOGIN_FAIL:
    case PUSH_STATUS:
    case PUSH_BINARY:
        onRemoteFrame(code, p, n);
        return;
    case PUSH_CONTACT_DELETED: {
        uint8_t key[32];
        if (!r.bytes(key, 32))
            return;
        contacts.erase(std::remove_if(contacts.begin(), contacts.end(), [&](const Full &f) { return !memcmp(f.pub, key, 32); }),
                       contacts.end());
        cver++;
        if (ui)
            ui->onContactsChanged();
        return;
    }
    default:
        break;
    }
    if (code >= 0x80)
        return; // other pushes: not used yet

    // answers: they belong to the command in flight
    if (!inFlight)
        return; // an answer to someone else's command (a phone app on the same companion)
    if (code == RESP_ERR && flightTapped && refusedTap)
        refusedTap();
    if (flightKind == K_APP) { // the phone app's command: its answers go back to it
        appSend(p, n);
        if (code == RESP_OK)
            appChanged();
        if (code == RESP_OK || code == RESP_SENT)
            appAnswered();
        if (appFrame[0] == CMD_GET_CONTACTS && (code == RESP_CONTACTS_START || code == RESP_CONTACT)) {
            flightAt = nowMs; // still coming: a long list isn't a radio that stopped answering
            return;           // more follow
        }
        done();
        return;
    }
    switch (code) {
    case RESP_DEVICE_INFO: {
        r.u8(); // firmware version code
        r.u8(); // max contacts / 2
        const uint8_t ch = r.u8();
        if (r.ok && ch >= 1 && ch <= 40 && ch != maxChannels) {
            // more (or fewer) channel slots than first asked for: ask for the rest
            for (uint8_t i = maxChannels; i < ch; i++)
                queue(K_CHANNEL, frame({CMD_GET_CHANNEL, i}), i);
            maxChannels = ch;
        }
        r.skip(4 + 12 + 40); // BLE pin (never kept), build date, maker
        uint8_t ver[20];
        if (r.bytes(ver, 20)) {
            char v[21];
            safeText(v, sizeof(v), ver, 20);
            snprintf(fwVersion, sizeof(fwVersion), "Hoptics Zero " HZ_VERSION " / MeshCore %s", v);
        }
        clientRepeat = r.u8() != 0;
        const uint8_t hm = r.u8();
        if (r.ok)
            hashMode = hm;
        break;
    }
    case RESP_SELF_INFO: {
        r.u8(); // advert type
        const int8_t tx = r.s8();
        r.u8(); // max tx
        uint8_t pub[32];
        r.bytes(pub, 32);
        const int32_t lat = (int32_t)r.u32(), lon = (int32_t)r.u32(); // the position its adverts carry, degrees * 1e6
        Other o;
        o.multiAcks = r.u8(), o.locPolicy = r.u8(), o.telemetry = r.u8(), o.manualAdd = r.u8();
        const uint32_t freq = r.u32(), bw = r.u32();
        const uint8_t sf = r.u8(), cr = r.u8();
        if (!r.ok)
            break;
        o.known = true;
        other = o;
        memcpy(self.pub, pub, 32);
        // kept only when it is a place on Earth (0,0 is MeshCore's "none"; anything past +-90 / +-180 is junk)
        const bool posOk = (lat || lon) && lat >= -90000000 && lat <= 90000000 && lon >= -180000000 && lon <= 180000000;
        self.lat = posOk ? lat : 0;
        self.lon = posOk ? lon : 0;
        self.radio.freq = freq / 1000.0f;
        self.radio.bw = bw / 1000.0f;
        self.radio.sf = sf;
        self.radio.cr = cr;
        self.radio.txPower = tx;
        safeText(self.name, sizeof(self.name), p + r.i, r.left());
        cver++;
        if (ui)
            ui->onContactsChanged(); // the header shows the name
        break;
    }
    case RESP_CONTACTS_START:
        return; // the contacts follow; still in flight
    case RESP_CONTACT:
        parseContact(r);
        if (flightKind == K_CONTACTS)
            return; // more follow
        break;
    case RESP_END_OF_CONTACTS:
        if (flightKind != K_CONTACTS)
            break;
        for (auto &f : incoming) // keep what we heard ourselves since
            if (const Full *old = byPrefix(f.pub))
                f.c.lastHeard = std::max(f.c.lastHeard, old->c.lastHeard);
        contacts.swap(incoming);
        incoming.clear();
        cver++;
        if (ui)
            ui->onContactsChanged();
        break;
    case RESP_CHANNEL_INFO: {
        const uint8_t idx = r.u8();
        uint8_t name[32], secret[16];
        r.bytes(name, 32);
        r.bytes(secret, 16);
        if (!r.ok || idx >= 40)
            break;
        ChannelSlot &s = channels[idx];
        const ChannelSlot was = s;
        safeText(s.name, sizeof(s.name), name, 32);
        memcpy(s.secret, secret, 16);
        s.set = s.name[0] != 0;
        const bool gone = was.set && (!s.set || memcmp(was.secret, s.secret, 16)); // left or replaced in the phone app
        if (ui && (gone || was.set != s.set || strcmp(was.name, s.name)))
            ui->onChannelChanged(idx, gone);
        cver++;
        if (ui)
            ui->onContactsChanged();
        break;
    }
    case RESP_CONTACT_MSG_RECV_V3:
    case RESP_CHANNEL_MSG_RECV_V3:
        appKeep(p, n);
        onMessageFrame(r, code);
        queue(K_SYNC, frame({CMD_SYNC_NEXT_MESSAGE})); // there may be more
        break;
    case RESP_NO_MORE_MESSAGES:
        break;
    case RESP_SENT: {
        r.u8(); // flood
        const uint32_t ack = r.u32(), est = r.u32();
        if (r.ok && flightKind == K_DM) {
            if (acks.size() < 64)
                acks.push_back({ack, flightId, nowMs + std::min<uint32_t>(est ? est : 15000, 120000) + 5000});
        }
        if (r.ok && flightKind == K_REMOTE && rq.kind && flightId == rq.kind)
            rq.tag = ack, rq.tagKnown = true; // a binary answer carries this tag
        break;
    }
    case RESP_STATS: {
        const uint8_t t = r.u8();
        if (t == 0) {
            r.u16();
            st.uptimeS = r.u32();
        } else if (t == 1) {
            const int16_t nf = (int16_t)r.u16();
            const int8_t rs = r.s8(), sn = r.s8();
            const uint32_t txs = r.u32();
            if (r.ok) {
                st.noiseFloor = nf;
                // the last packet's levels: until one is heard the chip's status register holds leftovers
                // (SNR +29 dB after a reboot), so nothing counts before then (rx comes in the frame after)
                st.lastRssi = st.rx ? rs : 0;
                st.lastSnr4 = st.rx ? sn : 0;
                st.airtimeTxMs = txs > 4000000 ? 0xFFFFFFFFu : txs * 1000;
                // and the time it spent receiving packets (MeshCore's companion sends it after the transmit time;
                // firmware that doesn't leaves it unknown)
                const uint32_t rxs = r.u32();
                rxAirMs = !r.ok || rxs > 4000000 ? 0xFFFFFFFFu : rxs * 1000;
            }
        } else if (t == 2) {
            const uint32_t rx = r.u32(), tx = r.u32();
            r.u32();
            r.u32();
            const uint32_t rf = r.u32(), rd = r.u32();
            if (r.ok) {
                st.rx = rx;
                if (!rx)
                    st.lastRssi = 0, st.lastSnr4 = 0;
                st.tx = tx;
                st.rxFlood = rf;
                st.rxDirect = rd;
            }
        }
        break;
    }
    case RESP_AUTOADD_CONFIG: {
        if (flightKind != K_AUTOADD)
            return; // not ours: leave the command in flight waiting
        const uint8_t cfg = r.u8(), hops = r.u8();
        if (r.ok) {
            autoCfg = cfg;
            autoHops = std::min<uint8_t>(hops, 64);
            autoKnown = true;
        }
        break;
    }
    case RESP_OK:
        if (flightKind == K_RADIO) // the id is the repeat byte that frame carried
            clientRepeat = flightId != 0;
        if ((flightKind == K_SETCHAN || flightKind == K_DELCHAN) && flightId < 40) {
            queue(K_CHANNEL, frame({CMD_GET_CHANNEL, (uint8_t)flightId}), flightId);
            if (appFd >= 0 && ui) // MeshCore has no way to tell an app that the channels changed
                ui->toast(flightKind == K_SETCHAN ? "Joined. The phone app shows it after it reconnects."
                                                  : "Left. The phone app shows it until it reconnects.");
        }
        break;
    case RESP_ERR:
        if ((flightKind == K_DM || flightKind == K_CHAN) && ui)
            ui->onNotSent(flightId);
        else if (flightKind == K_CHANNEL && flightId < 40)
            channels[flightId] = ChannelSlot(); // no such slot
        else if (flightKind == K_DELCHAN) {
            if (flightId < 40) // still there: read it back so it shows again
                queue(K_CHANNEL, frame({CMD_GET_CHANNEL, (uint8_t)flightId}), flightId);
            if (ui)
                ui->toast("The radio didn't remove that channel");
        } else if (flightKind == K_SETCHAN) {
            if (flightId < 40) {
                channels[flightId] = ChannelSlot(); // shown at once when asked: not there after all
                cver++;
            }
            if (ui) {
                ui->toast("Couldn't join that channel");
                ui->onContactsChanged();
            }
        }
        else if (flightKind == K_RADIO && flightId && flightFrame.size() == 12) {
            // refused with repeat on (not a frequency repeating is allowed on): the radio settings still go, repeat off
            std::vector<uint8_t> f = flightFrame;
            f[11] = 0; // [cmd, freq 4, bw 4, sf, cr, repeat]
            queue(K_RADIO, f, 0);
            if (ui)
                ui->toast("Repeating is off: the radio doesn't allow it on this frequency");
        } else if (flightKind == K_RADIO && ui)
            ui->toast("The radio refused those settings");
        else if (flightKind == K_REMOTE && rq.kind && flightId == rq.kind) {
            rq.kind = R_NONE; // the radio didn't send it (not a contact, or its queue is full): the screen times out
            if (ui)
                ui->toast("The radio couldn't send that request");
        }
        break;
    default:
        return; // not an answer we know: leave the command waiting (it times out)
    }
    done();
}

// ---- hx::Model ----
uint32_t ZeroModel::now() const
{
    const time_t t = time(nullptr);
    return t > 1700000000 ? (uint32_t)t : 0; // before Nov 2023: the clock isn't set
}

int ZeroModel::batteryPercent() const
{
    const std::string b = supply("Battery");
    if (b.empty())
        return -1;
    const std::string status = readSmall(b + "/status");
    if (status.rfind("Charging", 0) == 0 || status.rfind("Full", 0) == 0)
        return 101;
    const std::string c = readSmall(b + "/capacity");
    if (c.empty())
        return -1;
    const int v = atoi(c.c_str());
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

uint16_t ZeroModel::batteryMv() const
{
    const std::string b = supply("Battery");
    if (b.empty())
        return 0;
    const long uv = atol(readSmall(b + "/voltage_now").c_str());
    return uv > 0 && uv < 10000000 ? (uint16_t)(uv / 1000) : 0;
}

bool ZeroModel::gpsFix(int32_t &lat, int32_t &lon) const
{
    if (!gps || !gps->state().fix || !uiPref("gps_on", 1)) // GPS off in Settings > Location: no position from it
        return false;
    lat = gps->state().lat;
    lon = gps->state().lon;
    return true;
}

int ZeroModel::gpsSatellites(bool &on, bool &fix) const
{
    if (!gps)
        return -1;
    on = gps->state().present;
    fix = gps->state().fix;
    return gps->state().sats < 0 ? 0 : gps->state().sats;
}

static const char *typeName(hx::PktType t)
{
    static const char *n[] = {"REQ", "RESP", "TEXT", "ACK", "ADVERT", "GROUP_TEXT", "GROUP_DATA", "ANON_REQ", "PATH",
                              "TRACE", "MULTIPART", "CONTROL", "RAW", "OTHER"};
    const unsigned i = (unsigned)t;
    return i < sizeof(n) / sizeof(n[0]) ? n[i] : "OTHER";
}

// ---- packet log: every packet heard, one JSON line each, a file a day, 30 days kept ----
void ZeroModel::logPacket(const hx::Packet &pk, const std::string &via, const char *kind)
{
    if (!kind)
        kind = typeName(pk.type);
    if (packetTap)
        packetTap(pk, via.c_str(), kind, tapRaw, tapRawLen);
    if (!logOn)
        return;
    const time_t t = time(nullptr);
    const long day = (long)(t / 86400);
    if (day != logDay) {
        if (logF)
            fclose(logF);
        logF = nullptr;
        logDay = day;
        logBytes = 0;
        const std::string d = dir + "/packets";
        mkdir(d.c_str(), 0700);
        tm g;
        gmtime_r(&t, &g);
        char name[32], cutoff[32];
        strftime(name, sizeof(name), "%Y-%m-%d.jsonl", &g);
        const time_t old = t - 30 * 86400;
        gmtime_r(&old, &g);
        strftime(cutoff, sizeof(cutoff), "%Y-%m-%d.jsonl", &g);
        if (DIR *dd = opendir(d.c_str())) { // drop the days older than 30
            for (dirent *e; (e = readdir(dd));)
                if (strlen(e->d_name) == 16 && isdigit((unsigned char)e->d_name[0]) && strcmp(e->d_name, cutoff) < 0)
                    unlinkat(dirfd(dd), e->d_name, 0);
            closedir(dd);
        }
        int fd = ::open((d + "/" + name).c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd >= 0)
            logF = fdopen(fd, "a");
        struct stat sb;
        if (logF && fstat(fd, &sb) == 0)
            logBytes = (size_t)sb.st_size;
    }
    if (!logF || logBytes > (64u << 20)) // 64 MB a day at most
        return;
    auto esc = [](const char *in) {
        std::string o;
        for (const char *c = in; *c; c++) {
            if (*c == '"' || *c == '\\')
                o += '\\';
            if ((unsigned char)*c >= 0x20)
                o += *c;
        }
        return o;
    };
    char path[3 * 64 + 1] = {};
    const int pb = std::min(pk.pathLen * pk.hashSize, (int)sizeof(pk.path));
    for (int i = 0; i < pb; i++)
        snprintf(path + 2 * i, 3, "%02x", pk.path[i]);
    char hash[17] = {};
    for (int i = 0; i < 8 && pk.hasHash; i++)
        snprintf(hash + 2 * i, 3, "%02x", pk.hash[i]);
    char from[13] = {};
    for (int i = 0; i < 6 && pk.hasFromKey; i++)
        snprintf(from + 2 * i, 3, "%02x", pk.fromKey[i]);
    const int w = fprintf(logF,
                          "{\"t\":%u,\"via\":\"%s\",\"type\":\"%s\",\"route\":\"%s\",\"hops\":%u,\"hs\":%u,\"path\":\"%s\","
                          "\"rssi\":%d,\"snr\":%.2f,\"len\":%u,\"hash\":\"%s\",\"key\":\"%s\",\"name\":\"%s\"",
                          (unsigned)pk.time, esc(via.c_str()).c_str(), kind, pk.direct ? "direct" : "flood",
                          pk.pathLen, pk.hashSize, path, pk.rssi, pk.snr4 / 4.0, pk.len, hash, from, esc(pk.from).c_str());
    const int w2 = pk.hasPos ? fprintf(logF, ",\"lat\":%.6f,\"lon\":%.6f}\n", pk.lat / 1e6, pk.lon / 1e6) : fprintf(logF, "}\n");
    fflush(logF);
    if (w > 0 && w2 > 0)
        logBytes += (size_t)(w + w2);
}

// ---- the phone-app relay ----
bool ZeroModel::listenApp(int port, bool lan)
{
    if (port <= 0 || port > 65535)
        return false;
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0)
        return false;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(lan ? INADDR_ANY : INADDR_LOOPBACK);
    if (bind(fd, (sockaddr *)&a, sizeof(a)) != 0 || listen(fd, 2) != 0) {
        ::close(fd);
        return false;
    }
    appListen = fd;
    appLan = lan;
    appPort = port;
    std::string known;
    if (loadData("app-allowed", known))
        gate.load(known);
    return true;
}

void ZeroModel::appClose()
{
    if (appFd >= 0)
        ::close(appFd);
    appFd = -1;
    appFramer.reset();
    appOut.clear();
    appIn.clear();
}

void ZeroModel::appSend(const uint8_t *p, size_t n)
{
    if (appFd < 0)
        return;
    if (appOut.size() > (256u << 10)) { // an app that stopped reading
        appClose();
        return;
    }
    std::vector<uint8_t> f = Framer::wrap(p, n, '>');
    appOut.insert(appOut.end(), f.begin(), f.end());
}

void ZeroModel::again(Kind k, std::vector<uint8_t> f, uint32_t id)
{
    for (const Cmd &c : q)
        if (c.kind == k && c.id == id && c.frame == f)
            return;
    queue(k, std::move(f), id);
}

void ZeroModel::appKeep(const uint8_t *p, size_t n)
{
    // a repeater's answer to a command typed on the Zero is of no use to an app that comes along later
    const bool cli = p[0] == RESP_CONTACT_MSG_RECV_V3 && n > 11 && p[11] == TXT_CLI;
    if (appListen < 0 || (cli && appFd < 0))
        return;
    if (appBox.size() >= 256) // as many as MeshCore's own radios keep: the oldest goes
        appBox.pop_front();
    appBox.emplace_back(p, p + n);
    const uint8_t waiting = PUSH_MSG_WAITING;
    appSend(&waiting, 1);
}

void ZeroModel::appFetch()
{
    if (appFd < 0)
        return; // it left with the question still waiting: the messages stay for the next one
    if (appBox.empty()) {
        const uint8_t none = RESP_NO_MORE_MESSAGES;
        return appSend(&none, 1);
    }
    std::vector<uint8_t> f = std::move(appBox.front());
    appBox.pop_front();
    if (appVer < 3 && f.size() > 4) { // the older frames: no SNR and no two spare bytes, and codes of their own
        f.erase(f.begin() + 1, f.begin() + 4);
        f[0] = f[0] == RESP_CONTACT_MSG_RECV_V3 ? RESP_CONTACT_MSG_RECV : RESP_CHANNEL_MSG_RECV;
    }
    appSend(f.data(), f.size());
}

// the radio said OK to the app: whatever that changed is read back, so the screens show it too
void ZeroModel::appAnswered()
{
    const std::vector<uint8_t> &f = appFrame;
    hx::ConvKey k;
    if (f[0] == CMD_SEND_CHANNEL_TXT_MSG && f.size() > 7 && f[2] < 40) {
        k.channel = f[2];
    } else if (f[0] == CMD_SEND_TXT_MSG && f.size() > 13 && f[1] == 0) { // plain text, not a command to a repeater
        k.dm = true;
        memcpy(k.key, f.data() + 7, 6);
    } else
        return;
    if (ui)
        ui->onAnsweredElsewhere(k);
}

void ZeroModel::appChanged()
{
    const std::vector<uint8_t> &f = appFrame;
    switch (f[0]) {
    case CMD_SET_CHANNEL:
        if (f.size() > 1 && f[1] < 40)
            again(K_CHANNEL, frame({CMD_GET_CHANNEL, f[1]}), f[1]);
        break;
    case CMD_SET_ADVERT_NAME:
    case CMD_SET_RADIO_PARAMS:
    case CMD_SET_RADIO_TX_POWER:
    case CMD_SET_ADVERT_LATLON:
    case CMD_SET_OTHER_PARAMS:
        again(K_START, frame({CMD_APP_START, APP_VER, 0, 0, 0, 0, 0, 0}));
        if (f[0] == CMD_SET_RADIO_PARAMS) // whether it repeats is in the device's answer
            again(K_DEVQ, frame({CMD_DEVICE_QUERY, APP_VER}));
        break;
    case CMD_SET_PATH_HASH_MODE:
        again(K_DEVQ, frame({CMD_DEVICE_QUERY, APP_VER}));
        break;
    case CMD_SET_AUTOADD_CONFIG:
        again(K_AUTOADD, frame({CMD_GET_AUTOADD_CONFIG}));
        break;
    case CMD_ADD_UPDATE_CONTACT:
    case CMD_RESET_PATH:
        if (f.size() >= 33) {
            std::vector<uint8_t> g = frame({CMD_GET_CONTACT_BY_KEY});
            g.insert(g.end(), f.begin() + 1, f.begin() + 33);
            again(K_CONTACT, g);
        }
        break;
    case CMD_REMOVE_CONTACT:
    case CMD_IMPORT_CONTACT:
        again(K_CONTACTS, frame({CMD_GET_CONTACTS}));
        break;
    default:
        break;
    }
}

// a connection waits here until it has spoken like the MeshCore app and its address is allowed; the app that is
// connected keeps the radio until then
void ZeroModel::appDoor()
{
    sockaddr_in peer{};
    socklen_t pl = sizeof(peer);
    const int c = accept4(appListen, (sockaddr *)&peer, &pl, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (c >= 0) {
        const uint32_t ip = ntohl(peer.sin_addr.s_addr);
        if (peer.sin_family != AF_INET || !(appLan ? AppGate::isPrivate(ip) : (ip >> 24) == 127) || appWaits.size() >= 8)
            ::close(c); // only this Zero, or the home network: never the internet
        else
            appWaits.push_back({c, ip, nowMs});
    }
    gate.tick(nowMs);
    for (size_t i = 0; i < appWaits.size();) {
        const AppWait w = appWaits[i];
        uint8_t first = 0;
        const ssize_t n = recv(w.fd, &first, 1, MSG_PEEK);
        const bool gone = n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR);
        const AppGate::Act act = gone ? AppGate::DROP : gate.look(w.ip, n == 1 ? first : -1, nowMs - w.since, nowMs);
        if (act == AppGate::WAIT) {
            i++;
            continue;
        }
        appWaits.erase(appWaits.begin() + (long)i);
        if (act == AppGate::DROP) {
            ::close(w.fd);
            continue;
        }
        appClose(); // one app at a time, like the radio itself: the newest wins
        appFd = w.fd;
        appVer = APP_VER;
        int one = 1;
        setsockopt(appFd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        if (ui)
            ui->toast("Phone app connected");
    }
}

void ZeroModel::appAnswer(uint32_t ip, bool yes)
{
    if (gate.answer(ip, yes) && yes && !saveData("app-allowed", gate.save()) && ui)
        ui->toast("Allowed until Hoptics restarts: couldn't save it");
}

void ZeroModel::appPoll()
{
    if (appListen < 0)
        return;
    appDoor();
    if (appFd < 0)
        return;
    uint8_t b[1024];
    for (int r = 0; r < 4 && appFd >= 0; r++) {
        ssize_t n = ::read(appFd, b, sizeof(b));
        if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            appClose();
            if (ui)
                ui->toast("Phone app disconnected");
            return;
        }
        if (n < 0)
            break;
        appFramer.feed(b, (size_t)n, [&](const uint8_t *f, size_t len) {
            if (appIn.size() < 256) // apps ask for all 40 channels in one go
                appIn.emplace_back(f, f + len);
        });
        if (appFramer.bad()) { // not the MeshCore app: nothing it sent is used
            fprintf(stderr, "[zero] phone app relay: dropped a connection that doesn't speak MeshCore\n");
            appClose();
            return;
        }
    }
    // the app's commands go ahead of the screens' background requests (the app feels as quick as ever), in order
    size_t at = 0;
    while (at < q.size() && q[at].kind == K_APP)
        at++;
    for (auto &f : appIn)
        if (q.size() < 456) // on top of the screens' own 200
            q.insert(q.begin() + (long)at++, Cmd{f, K_APP, 0});
    appIn.clear();
    while (appFd >= 0 && !appOut.empty()) {
        ssize_t w = ::write(appFd, appOut.data(), appOut.size());
        if (w > 0) {
            appOut.erase(appOut.begin(), appOut.begin() + w);
            continue;
        }
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            break;
        appClose();
        break;
    }
}

bool ZeroModel::contactAt(size_t i, hx::Contact &out) const
{
    if (i < contacts.size()) {
        out = contacts[i].c;
        return true;
    }
    i -= contacts.size();
    if (i >= mtNodes.size())
        return false;
    out = mtNodes[i].c;
    return true;
}

bool ZeroModel::findContact(const uint8_t key[6], hx::Contact &out) const
{
    if (const Full *f = byPrefix(key)) {
        out = f->c;
        return true;
    }
    if (const MtNode *n = mtByKey(key)) {
        out = n->c;
        return true;
    }
    return false;
}

bool ZeroModel::channelAt(size_t i, hx::Channel &out) const
{
    if (i == kMtChan && !mtLinks.empty()) {
        out.index = kMtChan;
        snprintf(out.name, sizeof(out.name), "Meshtastic");
        return true;
    }
    if (i >= 40 || !channels[i].set)
        return false;
    out.index = (uint8_t)i;
    snprintf(out.name, sizeof(out.name), "%s", channels[i].name);
    return true;
}

uint32_t ZeroModel::sendText(const hx::ConvKey &to, const char *text)
{
    if (!text)
        return 0;
    const size_t len = strnlen(text, 200);
    if (!len || len > 150) // MeshCore's own limit is a little over this; the screens cap typing well below
        return 0;
    const uint32_t id = nextId++ | 0x80000000u; // never 0
    if (to.dm) // a Meshtastic node: straight to it, on the radio that heard it, asking for a delivery answer
        if (const MtNode *n = mtByKey(to.key)) {
            const uint32_t pid = n->link < mtLinks.size() ? mtLinks[n->link]->sendText(std::string(text, len), n->num, 0) : 0;
            if (!pid)
                return 0;
            if (mtAcks.size() < 64)
                mtAcks.push_back({pid, id, nowMs + 60000});
            return id;
        }
    if (!to.dm && to.channel == kMtChan && !mtLinks.empty())
        return mtLinks[0]->sendText(std::string(text, len), 0xFFFFFFFFu, 0) ? id : 0;
    if (!radioUp())
        return 0;
    uint32_t ts = now();
    if (!ts)
        ts = (uint32_t)time(nullptr);
    std::vector<uint8_t> f;
    if (to.dm) {
        const Full *who = byPrefix(to.key);
        if (!who)
            return 0;
        if (!who->saved) { // the radio only sends to its own list
            if (ui)
                ui->toast("Not in your contacts yet: open it in Nodes, then Add contact");
            return 0;
        }
        f = frame({CMD_SEND_TXT_MSG, 0 /*plain*/, 0 /*attempt*/});
        put32(f, ts);
        f.insert(f.end(), to.key, to.key + 6);
        f.insert(f.end(), text, text + len);
        queue(K_DM, f, id);
    } else if (to.channel == kMtChan && !mtLinks.empty()) { // the Meshtastic primary channel, on the first MT radio
        return mtLinks[0]->sendText(std::string(text, len), 0xFFFFFFFFu, 0) ? id : 0;
    } else {
        if (to.channel >= 40 || !channels[to.channel].set)
            return 0;
        f = frame({CMD_SEND_CHANNEL_TXT_MSG, 0, to.channel});
        put32(f, ts);
        f.insert(f.end(), text, text + len);
        queue(K_CHAN, f, id);
    }
    return id;
}

void ZeroModel::mtKey(uint32_t num, uint8_t out[6])
{
    out[0] = 'M';
    out[1] = 'T';
    out[2] = (uint8_t)(num >> 24);
    out[3] = (uint8_t)(num >> 16);
    out[4] = (uint8_t)(num >> 8);
    out[5] = (uint8_t)num;
}

ZeroModel::MtNode *ZeroModel::mtFind(uint32_t num)
{
    for (auto &n : mtNodes)
        if (n.num == num)
            return &n;
    return nullptr;
}

const ZeroModel::MtNode *ZeroModel::mtByKey(const uint8_t key[6]) const
{
    if (key[0] != 'M' || key[1] != 'T')
        return nullptr;
    const uint32_t num = (uint32_t)key[2] << 24 | (uint32_t)key[3] << 16 | (uint32_t)key[4] << 8 | key[5];
    return const_cast<ZeroModel *>(this)->mtFind(num);
}

ZeroModel::MtNode *ZeroModel::mtUpsert(uint32_t num, size_t link)
{
    if (num == 0 || num == 0xFFFFFFFFu || num == mtSelf)
        return nullptr;
    if (MtNode *n = mtFind(num))
        return n;
    if (mtNodes.size() >= 3000)
        return nullptr;
    MtNode n;
    n.num = num;
    n.link = (uint8_t)link;
    mtKey(num, n.c.key);
    snprintf(n.c.name, sizeof(n.c.name), "MT !%08x", num);
    n.c.type = hx::NodeType::Chat;
    mtNodes.push_back(n);
    cver++;
    return &mtNodes.back();
}

static hx::NodeType mtType(int role)
{
    return role == 2 || role == 3 || role == 4 || role == 11 ? hx::NodeType::Repeater
           : role == 6                                        ? hx::NodeType::Sensor
                                                              : hx::NodeType::Chat;
}

void ZeroModel::onMtNode(size_t link, const MtNodeInfo &ni)
{
    MtNode *n = mtUpsert(ni.num, link);
    if (!n)
        return;
    const std::string &nm = ni.longName.empty() ? ni.shortName : ni.longName;
    if (!nm.empty())
        snprintf(n->c.name, sizeof(n->c.name), "MT %s", utf8Cut(nm.c_str(), sizeof(n->c.name) - 4).c_str());
    n->c.type = mtType(ni.role);
    if (ni.hasPos) {
        n->c.hasPos = true;
        n->c.lat = ni.lat;
        n->c.lon = ni.lon;
    }
    if (ni.lastHeard)
        n->c.lastHeard = std::max(n->c.lastHeard, ni.lastHeard);
    if (ni.hopsAway >= 0)
        n->c.pathLen = (int8_t)ni.hopsAway;
    cver++;
    if (ui)
        ui->onContactsChanged();
}

void ZeroModel::onMtPacket(size_t link, const MtPacket &p)
{
    if (link >= mtLinks.size())
        return;
    if (p.port == 5 && p.requestId && p.to == mtSelf) // the answer to a DM we sent: delivered, or why not
        for (size_t i = 0; i < mtAcks.size(); i++)
            if (mtAcks[i].ack == p.requestId) {
                if (ui)
                    ui->onDelivered(mtAcks[i].id, p.routingError == 0);
                mtAcks.erase(mtAcks.begin() + (long)i);
                break;
            }
    // the attached node's own packets (its telemetry, position, status): not something heard over the air, so they
    // stay out of Live and the dashboard. Only its text (sent from another app on it) is shown
    if (p.from == mtSelf && mtSelf && p.port != 1) {
        if (p.port == 67) { // its own telemetry: kept for the dashboard, field by field (each packet has one part)
            const MtStats &t = p.tele;
            if (t.device) {
                mtStats.device = true;
                mtStats.battery = t.battery;
                mtStats.voltage = t.voltage;
                if (t.chUtil >= 0) mtStats.chUtil = t.chUtil;
                if (t.airTx >= 0) mtStats.airTx = t.airTx;
                mtStats.uptime = t.uptime;
            }
            if (t.local) {
                const bool dev = mtStats.device;
                const int bat = mtStats.battery;
                const float volt = mtStats.voltage;
                mtStats = t;
                mtStats.device = dev, mtStats.battery = bat, mtStats.voltage = volt;
            }
        }
        return;
    }
    // the sender joins the node list (or is brought up to date)
    MtNode *node = p.viaMqtt ? mtFind(p.from) : mtUpsert(p.from, link);
    if (node) {
        node->c.lastHeard = now();
        if (p.hops >= 0)
            node->c.pathLen = (int8_t)p.hops;
        if (p.hasPos) {
            node->c.hasPos = true;
            node->c.lat = p.lat;
            node->c.lon = p.lon;
        }
        if (p.port == 4 && !(p.longName.empty() && p.shortName.empty())) {
            snprintf(node->c.name, sizeof(node->c.name), "MT %s",
                     utf8Cut((p.longName.empty() ? p.shortName : p.longName).c_str(), sizeof(node->c.name) - 4).c_str());
            node->c.type = mtType(p.role);
        }
        cver++;
        if (ui)
            ui->onContactsChanged();
    }
    char who[sizeof(hx::Contact::name)];
    if (node)
        snprintf(who, sizeof(who), "%s", node->c.name + 3); // without the "MT "
    else
        snprintf(who, sizeof(who), "!%08x", p.from);
    // the Live tab: Meshtastic packets next to the MeshCore ones, marked "MT"
    hx::Packet pk;
    pk.time = now();
    pk.type = p.port == 1 ? (p.to == 0xFFFFFFFFu ? hx::PktType::GroupText : hx::PktType::Text)
              : p.port == 4 ? hx::PktType::Advert
                            : hx::PktType::Other;
    pk.pathLen = 0; // Meshtastic doesn't carry the route; the hop count goes after the name instead
    pk.rssi = (int16_t)(p.rssi < -200 || p.rssi > 50 ? 0 : p.rssi);
    const float s4 = p.snr * 4.0f;
    pk.snr4 = (int8_t)(s4 > 127 ? 127 : s4 < -128 ? -128 : s4);
    pk.len = (uint16_t)(p.payloadLen > 0xffff ? 0xffff : p.payloadLen);
    if (p.hops > 0)
        snprintf(pk.from, sizeof(pk.from), "MT %s %uh", utf8Cut(who, 14).c_str(), (unsigned)(p.hops & 7));
    else
        snprintf(pk.from, sizeof(pk.from), "MT %s", utf8Cut(who, 20).c_str());
    snprintf(pk.via, sizeof(pk.via), "%s", mtLinks[link]->name().c_str());
    if (p.hasPos) {
        pk.hasPos = true;
        pk.lat = p.lat;
        pk.lon = p.lon;
    }
    const char *kind = p.port == 1 ? "TEXT" : p.port == 3 ? "POSITION" : p.port == 4 ? "NODEINFO" : p.port == 5 ? "ROUTING"
                       : p.port == 67 ? "TELEMETRY" : p.port == 70 ? "TRACEROUTE" : p.port == 71 ? "NEIGHBORINFO"
                       : p.port < 0 ? "ENCRYPTED" : "OTHER";
    logPacket(pk, mtLinks[link]->name(), kind);
    if (ui)
        ui->onPacket(pk);
    // text on the primary channel goes to the Meshtastic chat; text to us, to that node's own direct chat
    if (p.port == 1 && !p.text.empty() && p.from != mtSelf && (p.to == 0xFFFFFFFFu ? p.channel == 0 : p.to == mtSelf)) {
        hx::Message m;
        if (p.to == 0xFFFFFFFFu || !node) {
            m.conv.channel = kMtChan;
        } else {
            m.conv.dm = true;
            memcpy(m.conv.key, node->c.key, 6);
        }
        snprintf(m.from, sizeof(m.from), "%s", who);
        std::string body = p.text;
        m.text = body.c_str();
        m.time = now();
        m.pathLen = (int8_t)p.hops;
        const float m4 = p.snr * 4.0f;
        m.snr4 = (int8_t)(m4 > 127 ? 127 : m4 < -128 ? -128 : m4);
        if (ui)
            ui->onMessage(m);
    }
}

bool ZeroModel::sendAdvert(bool flood)
{
    if (!radioUp())
        return false;
    queue(K_OK, frame({CMD_SEND_SELF_ADVERT, (uint8_t)(flood ? 1 : 0)}));
    return true;
}

bool ZeroModel::sendTrace(uint32_t tag, uint8_t flags, const std::vector<uint8_t> &path)
{
    if (!radioUp() || path.empty() || path.size() > 64 || (path.size() & ((1u << (flags & 3)) - 1)))
        return false;
    std::vector<uint8_t> f = frame({CMD_SEND_TRACE_PATH});
    put32(f, tag);
    put32(f, 0); // no auth code
    f.push_back(flags);
    f.insert(f.end(), path.begin(), path.end());
    queue(K_OK, f);
    return true;
}

bool ZeroModel::channelSecret(uint8_t index, uint8_t out[16]) const
{
    if (index >= 40 || !channels[index].set)
        return false;
    memcpy(out, channels[index].secret, 16);
    return true;
}

void ZeroModel::repeated(uint32_t id, uint8_t copies, uint8_t far)
{
    if (ui && id)
        ui->onRepeated(id, copies, far);
}

bool ZeroModel::resetPath(const uint8_t key[6])
{
    const Full *c = byPrefix(key);
    if (!c || !radioUp())
        return false;
    std::vector<uint8_t> f = frame({CMD_RESET_PATH});
    f.insert(f.end(), c->pub, c->pub + 32);
    queue(K_OK, f);
    std::vector<uint8_t> g = frame({CMD_GET_CONTACT_BY_KEY});
    g.insert(g.end(), c->pub, c->pub + 32);
    queue(K_CONTACT, g);
    return true;
}

bool ZeroModel::setNodeName(const char *name)
{
    if (!radioUp() || !name)
        return false;
    const size_t len = strnlen(name, 32);
    if (!len || len > 31)
        return false;
    std::vector<uint8_t> f = frame({CMD_SET_ADVERT_NAME});
    f.insert(f.end(), name, name + len);
    queue(K_OK, f);
    snprintf(self.name, sizeof(self.name), "%.*s", (int)len, name);
    return true;
}

bool ZeroModel::setRadio(const hx::Radio &r)
{
    if (!radioUp())
        return false;
    // the same limits the companion checks; anything else never leaves the Zero
    const uint32_t freq = (uint32_t)(r.freq * 1000.0f + 0.5f), bw = (uint32_t)(r.bw * 1000.0f + 0.5f);
    if (freq < 300000 || freq > 2500000 || bw < 7000 || bw > 500000 || r.sf < 5 || r.sf > 12 || r.cr < 5 || r.cr > 8 ||
        r.txPower < -9 || r.txPower > 30)
        return false;
    // the repeat byte goes too: without it the companion turns client repeat off (MyMesh.cpp, CMD_SET_RADIO_PARAMS)
    sendRadioParams(freq, bw, r.sf, r.cr, clientRepeat);
    queue(K_OK, frame({CMD_SET_RADIO_TX_POWER, (uint8_t)r.txPower}));
    self.radio = r;
    std::vector<uint8_t> s = frame({CMD_APP_START, APP_VER, 0, 0, 0, 0, 0, 0}); // read back what it took
    const char *n = "Hoptics Zero";
    s.insert(s.end(), n, n + strlen(n));
    queue(K_START, s);
    return true;
}

void ZeroModel::sendRadioParams(uint32_t freq, uint32_t bw, uint8_t sf, uint8_t cr, bool repeat)
{
    std::vector<uint8_t> f = frame({CMD_SET_RADIO_PARAMS});
    put32(f, freq);
    put32(f, bw);
    f.push_back(sf);
    f.push_back(cr);
    f.push_back(repeat ? 1 : 0); // index 11 (MyMesh.cpp reads it after cr)
    queue(K_RADIO, f, repeat ? 1 : 0);
}

bool ZeroModel::setRepeat(bool on)
{
    if (!radioUp())
        return false;
    const hx::Radio &r = self.radio;
    const uint32_t freq = (uint32_t)(r.freq * 1000.0f + 0.5f), bw = (uint32_t)(r.bw * 1000.0f + 0.5f);
    if (freq < 300000 || freq > 2500000 || bw < 7000 || bw > 500000 || r.sf < 5 || r.sf > 12 || r.cr < 5 || r.cr > 8)
        return false; // the radio's settings aren't known yet
    sendRadioParams(freq, bw, r.sf, r.cr, on);
    return true; // the answer sets clientRepeat; a refusal says why (a toast) and the settings page reads it back
}

bool ZeroModel::getSetting(const char *key, int32_t &value) const
{
    if (!key)
        return false;
    if (!strcmp(key, "hash_mode") && hashMode >= 0) {
        value = hashMode;
        return true;
    }
    // the Zero's own GPS (the cap's): off stops it being used anywhere; the interval is how often its position goes
    // to the radio. Hidden until the GPS has said something.
    if (!strcmp(key, "gps") || !strcmp(key, "gps_int")) {
        if (!gps || !gps->state().present)
            return false;
        value = !strcmp(key, "gps") ? (uiPref("gps_on", 1) ? 1 : 0) : std::max(1, uiPref("gps_int", 60));
        return true;
    }
    if (other.known) { // from the radio's self info
        if (!strcmp(key, "multi_acks"))
            return value = other.multiAcks ? 1 : 0, true;
        if (!strcmp(key, "adv_loc"))
            return value = other.locPolicy == 0 ? 0 : 1, true;
        if (!strcmp(key, "tel_base"))
            return value = std::min<int>(other.telemetry & 3, TEL_MAX), true;
        if (!strcmp(key, "tel_loc"))
            return value = std::min<int>((other.telemetry >> 2) & 3, TEL_MAX), true;
        if (!strcmp(key, "tel_env"))
            return value = std::min<int>((other.telemetry >> 4) & 3, TEL_MAX), true;
        if (!strcmp(key, "add_mode")) {
            if (!(other.manualAdd & 1))
                value = 0;
            else
                value = autoKnown && (autoCfg & ADD_TYPES) ? 1 : 2;
            return true;
        }
    }
    if (autoKnown) { // from the radio's auto-add config
        if (const uint8_t b = addBit(key))
            return value = (autoCfg & b) ? 1 : 0, true;
        if (!strcmp(key, "add_full"))
            return value = (autoCfg & ADD_OVERWRITE) ? 1 : 0, true;
        if (!strcmp(key, "add_hops"))
            return value = autoHops, true;
    }
    return false;
}

void ZeroModel::sendOther()
{
    queue(K_OK, frame({CMD_SET_OTHER_PARAMS, other.manualAdd, other.telemetry, other.locPolicy, other.multiAcks}));
}

void ZeroModel::sendAutoAdd()
{
    queue(K_OK, frame({CMD_SET_AUTOADD_CONFIG, autoCfg, autoHops}));
}

bool ZeroModel::setSetting(const char *key, int32_t value)
{
    if (!key)
        return false;
    if (!strcmp(key, "hash_mode")) {
        if (value < 0 || value > 2 || !radioUp())
            return false;
        queue(K_OK, frame({CMD_SET_PATH_HASH_MODE, 0, (uint8_t)value}));
        hashMode = value;
        return true;
    }
    if (!strcmp(key, "gps")) {
        if (!gps)
            return false;
        setUiPref("gps_on", value ? 1 : 0);
        posSentAt = 0; // on again: send the next fix straight away
        return true;
    }
    if (!strcmp(key, "gps_int")) {
        if (!gps || value < 1 || value > 3600)
            return false;
        setUiPref("gps_int", (int)value);
        return true;
    }
    if (!radioUp() || !other.known)
        return false; // these live on the radio: nothing to change until it has told us what it has
    if (!strcmp(key, "multi_acks")) {
        other.multiAcks = value ? 1 : 0;
    } else if (!strcmp(key, "adv_loc")) {
        other.locPolicy = value ? 1 : 0; // MeshCore's ADVERT_LOC_SHARE / ADVERT_LOC_NONE
        posSentAt = 0;
    } else if (!strcmp(key, "tel_base") || !strcmp(key, "tel_loc") || !strcmp(key, "tel_env")) {
        if (value < 0 || value > TEL_MAX)
            return false;
        const int sh = !strcmp(key, "tel_base") ? 0 : !strcmp(key, "tel_loc") ? 2 : 4;
        other.telemetry = (uint8_t)((other.telemetry & ~(3 << sh)) | (value << sh));
        posSentAt = 0;
    } else if (!strcmp(key, "add_mode")) {
        if (value < 0 || value > 2 || (value == 1 && !autoKnown))
            return false;
        if (value == 0)
            other.manualAdd &= ~1;
        else {
            other.manualAdd |= 1;
            if (autoKnown) {
                const uint8_t was = autoCfg;
                if (value == 1 && !(autoCfg & ADD_TYPES))
                    autoCfg |= ADD_TYPES; // start from every type ticked
                if (value == 2)
                    autoCfg &= ~ADD_TYPES;
                if (autoCfg != was)
                    sendAutoAdd();
            }
        }
    } else if (autoKnown && (addBit(key) || !strcmp(key, "add_full") || !strcmp(key, "add_hops"))) {
        if (const uint8_t b = addBit(key))
            autoCfg = value ? (autoCfg | b) : (autoCfg & ~b);
        else if (!strcmp(key, "add_full"))
            autoCfg = value ? (autoCfg | ADD_OVERWRITE) : (autoCfg & ~ADD_OVERWRITE);
        else {
            if (value < 0 || value > 64)
                return false;
            autoHops = (uint8_t)value;
        }
        sendAutoAdd();
        return true;
    } else
        return false;
    sendOther();
    return true;
}

// a position chosen by hand (Settings > Location): the radio keeps it, and the GPS leaves it alone until it's let go
bool ZeroModel::pinPosition(int32_t lat, int32_t lon)
{
    if (!radioUp() || q.size() > 200 || lat < -90000000 || lat > 90000000 || lon < -180000000 || lon > 180000000 || (!lat && !lon))
        return false;
    std::vector<uint8_t> f = frame({CMD_SET_ADVERT_LATLON});
    put32(f, (uint32_t)lat);
    put32(f, (uint32_t)lon);
    queue(K_OK, f);
    self.lat = lat, self.lon = lon;
    setUiPref("pos_pin", 1);
    return true;
}

void ZeroModel::unpinPosition()
{
    setUiPref("pos_pin", 0);
    posSentAt = 0; // the next fix goes at once
}

// the Zero's GPS fix to the radio, which puts it in its adverts (when sharing is on) and its location answers. Sent
// only when something can use it, at most once per the chosen interval, and only after a real move (about 10 m): each
// one is saved to the radio's storage.
void ZeroModel::pushPosition(uint32_t ms)
{
    if (!gps || !radioUp() || !other.known || !uiPref("gps_on", 1) || uiPref("pos_pin", 0))
        return; // (chosen by hand: the GPS never replaces it)
    if (other.locPolicy == 0 && ((other.telemetry >> 2) & 3) == 0)
        return; // nothing shares the position: keep it on the Zero
    const uint32_t every = (uint32_t)std::max(10, std::min(3600, uiPref("gps_int", 60))) * 1000u;
    if (posSentAt && (int32_t)(ms - posSentAt) < (int32_t)every)
        return;
    int32_t lat, lon;
    if (!gpsFix(lat, lon) || lat < -90000000 || lat > 90000000 || lon < -180000000 || lon > 180000000 || (!lat && !lon))
        return;
    posSentAt = ms | 1;
    const int64_t dl = (int64_t)lat - self.lat, dn = (int64_t)lon - self.lon;
    if (self.lat && (dl < 0 ? -dl : dl) < 100 && (dn < 0 ? -dn : dn) < 100)
        return; // hasn't moved
    std::vector<uint8_t> f = frame({CMD_SET_ADVERT_LATLON});
    put32(f, (uint32_t)lat);
    put32(f, (uint32_t)lon);
    queue(K_OK, f);
    self.lat = lat, self.lon = lon;
}

bool ZeroModel::contactKeyHex(const uint8_t key[6], char out[65]) const
{
    const Full *c = byPrefix(key);
    if (!c)
        return false;
    for (int i = 0; i < 32; i++)
        snprintf(out + 2 * i, 3, "%02x", c->pub[i]);
    return true;
}

void ZeroModel::randomBytes(uint8_t *out, size_t n)
{
    while (n) {
        ssize_t r = getrandom(out, n, 0);
        if (r <= 0) {
            if (r < 0 && errno == EINTR)
                continue;
            abort(); // no randomness: stop rather than hand out a guessable id
        }
        out += r, n -= (size_t)r;
    }
}

int ZeroModel::joinHashChannel(const char *name)
{
    if (!name || !radioUp())
        return -1;
    while (*name == ' ')
        name++;
    char n[32];
    snprintf(n, sizeof(n), "%s%s", name[0] == '#' ? "" : "#", name);
    for (char *p = n + strlen(n); p > n && p[-1] == ' ';)
        *--p = 0;
    const size_t len = strlen(n);
    if (len < 2 || len >= sizeof(n) - 1)
        return -1;
    for (size_t i = 1; i < len; i++) // the apps' rule: lower-case letters, digits and dashes
        if (!(isalnum((unsigned char)n[i]) || n[i] == '-') || isupper((unsigned char)n[i]))
            return -1;
    uint8_t h[32];
    sha256((const uint8_t *)n, len, h);
    int freeSlot = -1;
    for (int i = 0; i < maxChannels && i < 40; i++) {
        if (!channels[i].set) {
            if (freeSlot < 0)
                freeSlot = i;
        } else if (!memcmp(channels[i].secret, h, 16)) {
            return i; // already joined
        }
    }
    if (freeSlot < 0)
        return -1;
    std::vector<uint8_t> f = frame({CMD_SET_CHANNEL, (uint8_t)freeSlot});
    uint8_t nm[32] = {};
    memcpy(nm, n, len);
    f.insert(f.end(), nm, nm + 32);
    f.insert(f.end(), h, h + 16);
    queue(K_SETCHAN, f, (uint32_t)freeSlot);
    ChannelSlot &s = channels[freeSlot]; // shown at once; the read-back confirms it
    snprintf(s.name, sizeof(s.name), "%s", n);
    memcpy(s.secret, h, 16);
    s.set = true;
    cver++;
    return freeSlot;
}

bool ZeroModel::contactSaved(const uint8_t key[6]) const
{
    const Full *f = byPrefix(key);
    return !f || f->saved; // (a Meshtastic node isn't in this list at all)
}
bool ZeroModel::addContact(const uint8_t key[6])
{
    const Full *f = byPrefix(key);
    return f && !f->saved && addContactKey(f->pub, f->c.name, (uint8_t)f->c.type);
}

bool ZeroModel::canFavourite(const uint8_t key[6]) const
{
    const Full *f = byPrefix(key);
    return f && f->saved; // (the radio keeps the mark: only on what is in its list. A Meshtastic node isn't)
}
bool ZeroModel::setFavourite(const uint8_t key[6], bool on)
{
    Full *f = byPrefix(key);
    if (!f || !f->saved || !radioUp())
        return false;
    favs.erase(std::remove_if(favs.begin(), favs.end(), [&](const Fav &x) { return !memcmp(x.pub, f->pub, 32) || (int32_t)(nowMs - x.until) >= 0; }), favs.end());
    if (favs.size() >= 16)
        return false;
    Fav v;
    memcpy(v.pub, f->pub, 32);
    v.on = on, v.until = nowMs + 30000;
    favs.push_back(v);
    std::vector<uint8_t> g = frame({CMD_GET_CONTACT_BY_KEY}); // its route may have changed since: asked for first
    g.insert(g.end(), f->pub, f->pub + 32);
    queue(K_CONTACT, g);
    f->c.favourite = on, cver++;
    return true;
}

// passwords kept for repeaters and rooms while "Keep it on this radio" is on: one file only this user can read (not encrypted), a line for each:
// the key's first 6 bytes and the password, both in hex
bool ZeroModel::savedPassword(const uint8_t key[6], char *out, size_t n) const
{
    std::string s, k;
    char h[3];
    for (int i = 0; i < 6; i++)
        snprintf(h, sizeof(h), "%02x", key[i]), k += h;
    if (!out || !n || !loadData("remote_pw", s) || s.size() > 16384)
        return false;
    out[0] = 0;
    for (size_t at = 0; at < s.size();) {
        const size_t e = std::min(s.find('\n', at), s.size());
        const std::string l = s.substr(at, e - at);
        at = e + 1;
        if (l.size() < 15 || l.size() > 13 + 2 * 32 || l.compare(0, 12, k) || l[12] != '\t' || (l.size() - 13) % 2)
            continue;
        std::string pw;
        for (size_t i = 13; i < l.size(); i += 2) {
            const auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
            const int a = v(l[i]), b = v(l[i + 1]);
            if (a < 0 || b < 0 || !(a * 16 + b))
                return false;
            pw += (char)(a * 16 + b);
        }
        if (pw.size() >= n)
            return false;
        memcpy(out, pw.c_str(), pw.size() + 1);
        return true;
    }
    return false;
}
void ZeroModel::savePassword(const uint8_t key[6], const char *password)
{
    std::string s, k, keep;
    char h[3];
    for (int i = 0; i < 6; i++)
        snprintf(h, sizeof(h), "%02x", key[i]), k += h;
    if (!loadData("remote_pw", s) || s.size() > 16384)
        s.clear();
    const size_t len = password ? strnlen(password, 33) : 0;
    if (len && len <= 32) {
        keep = k + '\t';
        for (size_t i = 0; i < len; i++)
            snprintf(h, sizeof(h), "%02x", (uint8_t)password[i]), keep += h;
        keep += '\n';
    }
    int n = 1;
    for (size_t at = 0; at < s.size() && n < 100; n++) { // the newest first, 100 at most
        const size_t e = std::min(s.find('\n', at), s.size());
        if (e - at > 13 && s.compare(at, 12, k))
            keep += s.substr(at, e - at) + '\n';
        at = e + 1;
    }
    saveData("remote_pw", keep);
}

bool ZeroModel::appAddress(char *out, size_t n) const
{
    if (!out || !n)
        return false;
    out[0] = 0;
    if (appListen < 0 || !appLan)
        return snprintf(out, n, "off"), true;
    ifaddrs *a = nullptr;
    if (getifaddrs(&a) != 0)
        return true;
    for (const ifaddrs *i = a; i && !out[0]; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & (IFF_UP | IFF_LOOPBACK)) != IFF_UP)
            continue;
        const uint32_t ip = ntohl(((const sockaddr_in *)i->ifa_addr)->sin_addr.s_addr);
        if (AppGate::isPrivate(ip))
            snprintf(out, n, "%u.%u.%u.%u  port %d", (unsigned)(ip >> 24), (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 8 & 255), (unsigned)(ip & 255), appPort);
    }
    freeifaddrs(a);
    return true;
}

bool ZeroModel::addContactKey(const uint8_t pub[32], const char *name, uint8_t type)
{
    if (!radioUp() || !name || type < 1 || type > 4)
        return false;
    // CMD_ADD_UPDATE_CONTACT: key, type, flags, path length (none yet: flood), path, name, last advert, lat, lon
    std::vector<uint8_t> f = frame({9});
    f.insert(f.end(), pub, pub + 32);
    f.push_back(type);
    f.push_back(0);
    f.push_back(0xFF);
    f.insert(f.end(), 64, 0);
    uint8_t nm[32] = {};
    memcpy(nm, name, strnlen(name, 31));
    f.insert(f.end(), nm, nm + 32);
    put32(f, 0);
    put32(f, 0);
    put32(f, 0);
    queue(K_OK, f);
    std::vector<uint8_t> g = frame({CMD_GET_CONTACT_BY_KEY}); // read it back so it shows at once
    g.insert(g.end(), pub, pub + 32);
    queue(K_CONTACT, g);
    return true;
}

int ZeroModel::addChannelKey(const char *name, const uint8_t secret[16])
{
    if (!radioUp() || !name || !name[0] || strlen(name) > 31)
        return -1;
    int freeSlot = -1;
    for (int i = 0; i < maxChannels && i < 40; i++) {
        if (!channels[i].set) {
            if (freeSlot < 0)
                freeSlot = i;
        } else if (!memcmp(channels[i].secret, secret, 16)) {
            return i; // already joined
        }
    }
    if (freeSlot < 0)
        return -1;
    std::vector<uint8_t> f = frame({CMD_SET_CHANNEL, (uint8_t)freeSlot});
    uint8_t nm[32] = {};
    memcpy(nm, name, strlen(name));
    f.insert(f.end(), nm, nm + 32);
    f.insert(f.end(), secret, secret + 16);
    queue(K_SETCHAN, f, (uint32_t)freeSlot);
    ChannelSlot &c = channels[freeSlot];
    snprintf(c.name, sizeof(c.name), "%s", name);
    memcpy(c.secret, secret, 16);
    c.set = true;
    cver++;
    return freeSlot;
}

// a private channel typed in by hand, with the same answers as the handhelds' (hx_model.h)
int ZeroModel::addPrivateChannel(const char *name, const uint8_t key[16])
{
    if (!radioUp() || !name || !name[0] || strlen(name) > 31)
        return -1;
    // never a key anyone can read: all zeros (an empty slot's), or Public's published one
    static const uint8_t PUBLIC_KEY[16] = {0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a, 0xc9, 0xe5, 0xed, 0xba, 0xa1, 0x15, 0xcd, 0x72};
    uint8_t any = 0;
    for (int b = 0; b < 16; b++)
        any |= key[b];
    if (!any || !memcmp(key, PUBLIC_KEY, 16))
        return -3;
    for (int i = 0; i < 40; i++) {
        if (!channels[i].set)
            continue;
        const bool sameKey = !memcmp(channels[i].secret, key, 16), sameName = !strcmp(channels[i].name, name);
        if (sameKey || sameName)
            return sameKey && sameName ? i : sameKey ? -3 : -2;
    }
    return addChannelKey(name, key);
}

// the slot is emptied as the apps do it: no name, a key of zeros. Gone from the screens at once; the read-back
// confirms it, or brings it back if the radio refused
bool ZeroModel::removeChannel(uint8_t index)
{
    if (!radioUp() || index >= 40 || !channels[index].set || q.size() > 200)
        return false;
    std::vector<uint8_t> f = frame({CMD_SET_CHANNEL, index});
    f.insert(f.end(), 32 + 16, 0);
    queue(K_DELCHAN, f, index);
    channels[index] = ChannelSlot();
    cver++;
    return true;
}

// a channel's fingerprint: the start of SHA-256 of its key as the handhelds hash it (32 bytes, the last 16 zero)
bool ZeroModel::channelPrint(uint8_t index, uint8_t out[4]) const
{
    if (index >= 40 || !channels[index].set || !channels[index].name[0])
        return false;
    uint8_t k[32] = {}, h[32];
    memcpy(k, channels[index].secret, 16);
    sha256(k, sizeof(k), h);
    memcpy(out, h, 4);
    explicit_bzero(k, sizeof(k));
    explicit_bzero(h, sizeof(h));
    return true;
}

// a private channel's key as a team code, for the Zero's own screen only
bool ZeroModel::channelTeamCode(uint8_t index, char out[34]) const
{
    out[0] = 0;
    if (index >= 40 || !channels[index].set || !channels[index].name[0])
        return false;
    chq_code_make(channels[index].secret, out);
    return true;
}

// a command post's ops log: DATA/chasqui_log/YYYYMMDD.log, UTC, tab-separated, as the console writes to its card. 4 MB a
// day at most, so a noisy team can't fill the card; nothing with --no-log
void ZeroModel::teamLog(const char *who, const char *text)
{
    if (!logOn)
        return;
    const time_t t = time(nullptr);
    tm g;
    gmtime_r(&t, &g);
    char name[24], line[160];
    strftime(name, sizeof(name), "/%Y%m%d.log", &g);
    const std::string d = path("chasqui_log");
    mkdir(d.c_str(), 0700);
    int fd = ::open((d + name).c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0)
        return;
    struct stat sb;
    const int n = snprintf(line, sizeof(line), "%02d:%02d:%02dZ\t%s\t%s\n", g.tm_hour, g.tm_min, g.tm_sec, who, text);
    if (n > 0 && (size_t)n < sizeof(line) && fstat(fd, &sb) == 0 && sb.st_size < (4 << 20))
        (void)!::write(fd, line, (size_t)n);
    ::close(fd);
}

int ZeroModel::channelByName(const char *name) const
{
    for (int i = 0; i < 40; i++)
        if (channels[i].set && !strcasecmp(channels[i].name, name))
            return i;
    return -1;
}

bool ZeroModel::meshtasticUp() const
{
    for (auto &l : mtLinks)
        if (l->up())
            return true;
    return false;
}

std::vector<std::string> ZeroModel::serialPorts() const
{
    std::vector<std::string> v;
    for (auto &l : links)
        if (l->target().rfind("serial:", 0) == 0)
            v.push_back(l->target().substr(7));
    for (auto &l : mtLinks)
        if (l->target().rfind("mt-serial:", 0) == 0)
            v.push_back(l->target().substr(10));
    return v;
}

int ZeroModel::noiseHistory(int16_t *out, int max) const // readings only (the site check's statistics)
{
    // the newest `max` readings, oldest first; the gaps of time it was off are left out
    int n = 0;
    for (int i = noiseN - 1; i >= 0 && n < max; i--)
        if (noise[i])
            out[n++] = noise[i];
    std::reverse(out, out + n);
    return n;
}

int ZeroModel::noiseTimeline(int16_t *out, int max) const // every 5 minutes, newest last; 0: no reading then
{
    const int n = std::min(max, noiseN);
    memcpy(out, noise + (noiseN - n), sizeof(int16_t) * (size_t)n);
    return n;
}

std::string ZeroModel::path(const char *name) const { return dir + "/" + name; }

bool ZeroModel::saveData(const char *name, const std::string &data)
{
    if (!safeName(name) || data.size() > (8u << 20))
        return false;
    const std::string p = path(name), tmp = p + ".tmp";
    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0)
        return false;
    size_t off = 0;
    while (off < data.size()) {
        ssize_t w = ::write(fd, data.data() + off, data.size() - off);
        if (w <= 0) {
            if (w < 0 && errno == EINTR)
                continue;
            ::close(fd);
            unlink(tmp.c_str());
            return false;
        }
        off += (size_t)w;
    }
    fsync(fd);
    ::close(fd);
    return rename(tmp.c_str(), p.c_str()) == 0; // whole or not at all
}

bool ZeroModel::loadData(const char *name, std::string &out) const
{
    if (!safeName(name))
        return false;
    int fd = ::open(path(name).c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return false;
    out.clear();
    char b[4096];
    for (ssize_t n; (n = ::read(fd, b, sizeof(b))) > 0;) {
        if (out.size() + (size_t)n > (8u << 20)) {
            ::close(fd);
            return false;
        }
        out.append(b, (size_t)n);
    }
    ::close(fd);
    return true;
}

void ZeroModel::loadPrefs()
{
    std::string s;
    if (!loadData("ui_prefs.txt", s))
        return;
    size_t i = 0;
    while (i < s.size() && prefs.size() < 200) {
        size_t e = s.find('\n', i);
        if (e == std::string::npos)
            e = s.size();
        const std::string line = s.substr(i, e - i);
        const size_t eq = line.find('=');
        if (eq != std::string::npos && eq > 0 && eq < 32) {
            // a number, clamped to what an int holds (atoi on a huge value is undefined)
            const long v = strtol(line.c_str() + eq + 1, nullptr, 10);
            prefs[line.substr(0, eq)] = (int)std::max<long>(INT32_MIN, std::min<long>(INT32_MAX, v));
        }
        i = e + 1;
    }
}

void ZeroModel::savePrefs() const
{
    std::string s;
    for (auto &kv : prefs)
        s += kv.first + "=" + std::to_string(kv.second) + "\n";
    const_cast<ZeroModel *>(this)->saveData("ui_prefs.txt", s);
}

int ZeroModel::uiPref(const char *key, int def) const
{
    auto it = prefs.find(key);
    return it == prefs.end() ? def : it->second;
}

void ZeroModel::setUiPref(const char *key, int value)
{
    if (!key || !*key || strlen(key) >= 32 || strchr(key, '=') || strchr(key, '\n'))
        return;
    auto it = prefs.find(key);
    if (it != prefs.end() && it->second == value)
        return;
    prefs[key] = value;
    savePrefs();
}

void ZeroModel::setBacklight(uint8_t level)
{
    DIR *d = opendir("/sys/class/backlight");
    if (!d)
        return;
    for (dirent *e; (e = readdir(d));) {
        if (e->d_name[0] == '.')
            continue;
        const std::string base = std::string("/sys/class/backlight/") + e->d_name;
        const int max = atoi(readSmall(base + "/max_brightness").c_str());
        if (max <= 0)
            continue;
        int v = (level * max + 127) / 255;
        if (level && v == 0)
            v = 1;
        if (FILE *f = fopen((base + "/brightness").c_str(), "we")) {
            fprintf(f, "%d\n", v);
            fclose(f);
        }
        break;
    }
    closedir(d);
}

// ---- remote admin (repeaters, room servers) ----
// The companion sends the request and says RESP_SENT (with a tag); the answer comes later as a push: login OK / failed
// and status are matched by who sent them, a binary request's answer by the tag.
// How long a request and its answer can take: the companion's own estimate (MyMesh.cpp calcFloodTimeoutMillisFor /
// calcDirectTimeoutMillisFor, which the ESP32 firmware waits for), from this radio's settings, plus the 2.5 s the
// node waits before it answers. Worked out here because the screen is told before the companion's RESP_SENT comes.
uint32_t ZeroModel::remoteWait(int hops) const
{
    const hx::Radio &r = self.radio;
    double airMs = 1500; // settings not known yet: as slow as SF11 / 125 kHz
    if (r.sf >= 5 && r.sf <= 12 && r.bw > 0 && r.cr >= 5 && r.cr <= 8) {
        // Semtech's LoRa time on air for a request-sized packet (100 bytes), explicit header, CRC, 16-symbol preamble
        const double tsym = std::pow(2.0, r.sf) / (r.bw * 1000.0);
        const int de = tsym > 0.016 ? 1 : 0;
        const double num = 8.0 * 100 - 4.0 * r.sf + 28 + 16;
        const double payloadSym = 8 + std::fmax(std::ceil(num / (4.0 * (r.sf - 2 * de))) * r.cr, 0);
        airMs = (16 + 4.25 + payloadSym) * tsym * 1000.0;
    }
    double ms = hops < 0 ? 500 + 16.0 * airMs : 500 + (6.0 * airMs + 250) * ((hops & 63) + 1);
    ms += 2500;
    return (uint32_t)std::min(ms, 120000.0);
}

uint32_t ZeroModel::remoteSend(const uint8_t key[6], uint8_t kind, uint8_t cmd, const uint8_t *req, size_t len)
{
    const Full *c = key ? byPrefix(key) : nullptr;
    if (!c || !radioUp() || len > 160)
        return 0;
    std::vector<uint8_t> f = frame({cmd});
    f.insert(f.end(), c->pub, c->pub + 32);
    if (req && len)
        f.insert(f.end(), req, req + len);
    const uint32_t wait = remoteWait(c->c.pathLen);
    rq = RemoteAsk();
    rq.kind = kind;
    memcpy(rq.key, key, 6);
    rq.until = nowMs + wait + 5000; // a little longer than the screen waits: a late answer still lands
    queue(K_REMOTE, f, kind);
    return wait;
}

uint32_t ZeroModel::remoteLogin(const uint8_t key[6], const char *password)
{
    const char *pw = password ? password : "";
    const size_t n = strnlen(pw, 15); // MeshCore uses at most 15 characters of it (BaseChatMesh::sendLogin)
    return remoteSend(key, R_LOGIN, CMD_SEND_LOGIN, (const uint8_t *)pw, n);
}

uint32_t ZeroModel::remoteStatus(const uint8_t key[6])
{
    return remoteSend(key, R_STATUS, CMD_SEND_STATUS_REQ, nullptr, 0);
}

uint32_t ZeroModel::remoteNeighbours(const uint8_t key[6])
{
    // version 0, as many as fit, from the first, strongest first, 6-byte keys, then 4 random bytes
    uint8_t q[11] = {REQ_NEIGHBOURS, 0, 20, 0, 0, 2, 6};
    randomBytes(q + 7, 4);
    return remoteSend(key, R_NEIGH, CMD_SEND_BINARY_REQ, q, sizeof(q));
}

uint32_t ZeroModel::remoteTelemetry(const uint8_t key[6])
{
    // the permissions mask goes as 0: everything we're allowed to read; then reserved, then 4 random bytes
    uint8_t q[9] = {REQ_TELEMETRY, 0, 0, 0, 0};
    randomBytes(q + 5, 4);
    return remoteSend(key, R_TELEM, CMD_SEND_BINARY_REQ, q, sizeof(q));
}

uint32_t ZeroModel::remoteAccessList(const uint8_t key[6])
{
    uint8_t q[8] = {REQ_ACCESS_LIST, 0, 0, 0};
    randomBytes(q + 4, 4);
    return remoteSend(key, R_ACL, CMD_SEND_BINARY_REQ, q, sizeof(q));
}

uint32_t ZeroModel::remoteCommand(const uint8_t key[6], const char *cmd)
{
    const Full *c = key ? byPrefix(key) : nullptr;
    if (!c || !cmd || !*cmd || !radioUp())
        return 0;
    const size_t len = strnlen(cmd, 200);
    if (len > 150)
        return 0;
    // the node drops anything not newer than the last thing it got from us: always rising
    uint32_t ts = now();
    if (!ts)
        ts = (uint32_t)time(nullptr);
    if (ts <= cliTs)
        ts = cliTs + 1;
    cliTs = ts;
    std::vector<uint8_t> f = frame({CMD_SEND_TXT_MSG, TXT_CLI, 0 /*attempt*/});
    put32(f, ts);
    f.insert(f.end(), key, key + 6);
    f.insert(f.end(), cmd, cmd + len);
    queue(K_OK, f);
    return remoteWait(c->c.pathLen);
}

void ZeroModel::onRemoteFrame(uint8_t code, const uint8_t *p, size_t n)
{
    if (!rq.kind || !ui)
        return;
    if ((int32_t)(nowMs - rq.until) > 0) { // the screen gave up long ago
        rq.kind = R_NONE;
        return;
    }
    const uint8_t kind = rq.kind;
    if (code == PUSH_LOGIN_OK || code == PUSH_LOGIN_FAIL) {
        // [code, is-admin (0 from old repeaters), key prefix 6] then, from newer nodes: their clock 4, ACL permissions,
        // firmware level
        if (kind != R_LOGIN || n < 8 || memcmp(p + 2, rq.key, 6) != 0)
            return;
        rq.kind = R_NONE;
        const bool ok = code == PUSH_LOGIN_OK;
        uint8_t perms = 0;
        if (ok)
            perms = n < 13 ? 3 /* old firmware didn't say; the commands will tell */ : (uint8_t)((p[12] & 3) | (p[1] == 1 ? 3 : 0));
        ui->onRemoteLogin(rq.key, ok, perms);
        return;
    }
    if (code == PUSH_STATUS) { // [code, 0, key prefix 6, RepeaterStats / ServerStats]
        if (kind != R_STATUS || n < 8 || memcmp(p + 2, rq.key, 6) != 0)
            return;
        rq.kind = R_NONE;
        const uint8_t *d = p + 8;
        const size_t len = n - 8;
        if (len < 48)
            return; // too short to be the stats: the screen times out
        hx::RemoteStatus s;
        s.battMv = rdAt<uint16_t>(d, 0), s.txQueue = rdAt<uint16_t>(d, 2);
        s.noiseFloor = rdAt<int16_t>(d, 4), s.lastRssi = rdAt<int16_t>(d, 6);
        s.rx = rdAt<uint32_t>(d, 8), s.tx = rdAt<uint32_t>(d, 12), s.airtimeS = rdAt<uint32_t>(d, 16), s.uptimeS = rdAt<uint32_t>(d, 20);
        s.sentFlood = rdAt<uint32_t>(d, 24), s.sentDirect = rdAt<uint32_t>(d, 28);
        s.recvFlood = rdAt<uint32_t>(d, 32), s.recvDirect = rdAt<uint32_t>(d, 36);
        s.errFlags = rdAt<uint16_t>(d, 40), s.lastSnr4 = (int8_t)rdAt<int16_t>(d, 42);
        s.dupDirect = rdAt<uint16_t>(d, 44), s.dupFlood = rdAt<uint16_t>(d, 46);
        const Full *c = byPrefix(rq.key);
        if (len >= 56 && c && c->c.type == hx::NodeType::Repeater) {
            s.hasRx = true;
            s.rxAirtimeS = rdAt<uint32_t>(d, 48), s.rxErrors = rdAt<uint32_t>(d, 52);
        }
        ui->onRemoteStatus(rq.key, s);
        return;
    }
    // PUSH_BINARY: [code, 0, tag 4, answer]
    if (kind == R_LOGIN || kind == R_STATUS || n < 6 || !rq.tagKnown || rdAt<uint32_t>(p, 2) != rq.tag)
        return;
    rq.kind = R_NONE;
    const uint8_t *d = p + 6;
    const size_t len = n - 6;
    if (kind == R_NEIGH && len >= 4) { // total 2, count 2, then per neighbour: key prefix 6, heard-ago 4, SNR*4 1
        hx::RemoteNeighbour nb[12];
        int cnt = 0;
        for (size_t at = 4; at + 11 <= len && cnt < 12; at += 11, cnt++) {
            memcpy(nb[cnt].key, d + at, 6);
            nb[cnt].heardAgoS = rdAt<uint32_t>(d, at + 6);
            nb[cnt].snr4 = (int8_t)d[at + 10];
        }
        ui->onRemoteNeighbours(rq.key, rdAt<uint16_t>(d, 0), nb, cnt);
    } else if (kind == R_TELEM) {
        ui->onRemoteTelemetry(rq.key, d, (int)std::min<size_t>(len, 255));
    } else if (kind == R_ACL) { // per client: key prefix 6, permissions 1
        hx::RemoteClient cl[24];
        int cnt = 0;
        for (size_t at = 0; at + 7 <= len && cnt < 24; at += 7, cnt++) {
            memcpy(cl[cnt].key, d + at, 6);
            cl[cnt].perms = d[at + 6];
        }
        ui->onRemoteAccessList(rq.key, cl, cnt);
    }
}

} // namespace hz
