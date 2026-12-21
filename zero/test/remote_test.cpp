// Hoptics Zero: the Manage screen's remote admin over the companion (login, status, neighbours, telemetry, access
// list, command-line replies), with good, wrong and hostile answers. Build and run with test/run_parse.sh (ASan/UBSan).
// MIT licence, see LICENSE.
#include "zero_model.h"
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

using namespace hz;

static int fails = 0;
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                         \
            fails++;                                                                                                   \
        }                                                                                                              \
    } while (0)

namespace
{
struct RecUi : hx::Ui {
    int logins = 0, statuses = 0, neighbours = 0, telemetry = 0, acls = 0, replies = 0;
    bool loginOk = false;
    uint8_t perms = 0xFF;
    hx::RemoteStatus status;
    uint16_t neighTotal = 0;
    int neighCount = -1, aclCount = -1, telemLen = -1;
    uint8_t firstNeigh[6] = {};
    int8_t firstSnr = 0;
    uint8_t firstAclPerms = 0;
    std::string reply;
    void onMessage(const hx::Message &) override {}
    void onDelivered(uint32_t, bool) override {}
    void onPacket(const hx::Packet &) override {}
    void onContactsChanged() override {}
    void toast(const char *) override {}
    void onRemoteLogin(const uint8_t[6], bool ok, uint8_t p) override { logins++, loginOk = ok, perms = p; }
    void onRemoteStatus(const uint8_t[6], const hx::RemoteStatus &s) override { statuses++, status = s; }
    void onRemoteNeighbours(const uint8_t[6], uint16_t total, const hx::RemoteNeighbour *n, int count) override
    {
        neighbours++, neighTotal = total, neighCount = count;
        if (count > 0)
            memcpy(firstNeigh, n[0].key, 6), firstSnr = n[0].snr4;
    }
    void onRemoteTelemetry(const uint8_t[6], const uint8_t *, int len) override { telemetry++, telemLen = len; }
    void onRemoteAccessList(const uint8_t[6], const hx::RemoteClient *c, int count) override
    {
        acls++, aclCount = count;
        if (count > 0)
            firstAclPerms = c[0].perms;
    }
    void onRemoteReply(const uint8_t[6], const char *text) override { replies++, reply = text ? text : ""; }
};

const uint8_t KEY[6] = {0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6};
const uint8_t OTHER[6] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
enum : uint8_t { LOGIN = 1, STATUS = 2, NEIGH = 3, TELEM = 4, ACL = 5 };

std::vector<uint8_t> head(std::initializer_list<uint8_t> h, const uint8_t *key = nullptr)
{
    std::vector<uint8_t> f(h);
    if (key)
        f.insert(f.end(), key, key + 6);
    return f;
}
void put16(std::vector<uint8_t> &f, uint16_t v) { f.push_back((uint8_t)v), f.push_back((uint8_t)(v >> 8)); }
void put32(std::vector<uint8_t> &f, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        f.push_back((uint8_t)(v >> (8 * i)));
}
void feed(ZeroModel &m, const std::vector<uint8_t> &f) { m.injectFrame(0, f.data(), f.size()); }
} // namespace

int main()
{
    ZeroModel m("/tmp/hz-remote-test");
    m.addLink("cap", "tcp:127.0.0.1:1"); // never polled: frames are fed straight in
    RecUi ui;
    m.setUi(&ui);

    // nothing waiting: answers are ignored
    feed(m, head({0x85, 1}, KEY));
    CHECK(ui.logins == 0);

    // no radio: nothing is sent, and the screen is told 0 (not sent)
    CHECK(m.remoteLogin(KEY, "pw") == 0);
    CHECK(m.remoteStatus(KEY) == 0 && m.remoteNeighbours(KEY) == 0 && m.remoteCommand(KEY, "ver") == 0);
    CHECK(m.remoteLogin(nullptr, "pw") == 0 && m.remoteCommand(KEY, nullptr) == 0);

    // login OK, new firmware: [0x85, is-admin, key 6, clock 4, ACL permissions, firmware level]
    m.remoteAwaitForTest(LOGIN, KEY, 0);
    {
        std::vector<uint8_t> f = head({0x85, 0}, OTHER); // another node's answer: not ours
        put32(f, 1), f.push_back(1), f.push_back(9);
        feed(m, f);
        CHECK(ui.logins == 0 && m.remoteWaitingForTest());
        std::vector<uint8_t> g = head({0x85, 0}, KEY);
        put32(g, 1), g.push_back(1), g.push_back(9);
        feed(m, g);
        CHECK(ui.logins == 1 && ui.loginOk && ui.perms == 1 && !m.remoteWaitingForTest());
        feed(m, g); // a second copy: nothing waits for it
        CHECK(ui.logins == 1);
    }
    // admin
    m.remoteAwaitForTest(LOGIN, KEY, 0);
    {
        std::vector<uint8_t> f = head({0x85, 1}, KEY);
        put32(f, 1), f.push_back(0), f.push_back(9);
        feed(m, f);
        CHECK(ui.logins == 2 && ui.perms == 3);
    }
    // legacy repeater: just [0x85, 0, key]
    m.remoteAwaitForTest(LOGIN, KEY, 0);
    feed(m, head({0x85, 0}, KEY));
    CHECK(ui.logins == 3 && ui.loginOk && ui.perms == 3);
    // wrong password
    m.remoteAwaitForTest(LOGIN, KEY, 0);
    feed(m, head({0x86, 0}, KEY));
    CHECK(ui.logins == 4 && !ui.loginOk);
    // too short to say whose: ignored, still waiting
    m.remoteAwaitForTest(LOGIN, KEY, 0);
    feed(m, head({0x85, 0, 0xA1, 0xB2}));
    CHECK(ui.logins == 4 && m.remoteWaitingForTest());
    // a login answer while a status is waiting: not taken
    m.remoteAwaitForTest(STATUS, KEY, 0);
    feed(m, head({0x85, 0}, KEY));
    CHECK(ui.logins == 4 && m.remoteWaitingForTest());

    // status: [0x87, 0, key 6, 56 bytes of repeater stats]
    {
        std::vector<uint8_t> f = head({0x87, 0}, KEY);
        put16(f, 4100), put16(f, 2), put16(f, (uint16_t)-110), put16(f, (uint16_t)-80);
        for (int i = 0; i < 8; i++)
            put32(f, 1000 + i);
        put16(f, 0), put16(f, (uint16_t)(int16_t)-20), put16(f, 3), put16(f, 4);
        feed(m, f);
        CHECK(ui.statuses == 1 && ui.status.battMv == 4100 && ui.status.noiseFloor == -110 && ui.status.lastRssi == -80);
        CHECK(ui.status.rx == 1000 && ui.status.recvDirect == 1007 && ui.status.lastSnr4 == -20 && ui.status.dupFlood == 4);
        CHECK(!ui.status.hasRx); // not a known repeater contact: the repeater-only fields aren't read
    }
    // a short status: dropped, never read past the end
    m.remoteAwaitForTest(STATUS, KEY, 0);
    {
        std::vector<uint8_t> f = head({0x87, 0}, KEY);
        f.resize(f.size() + 20, 0xEE);
        feed(m, f);
        CHECK(ui.statuses == 1);
    }

    // neighbours: [0x8C, 0, tag 4, total 2, count 2, (key 6, heard-ago 4, snr 1)...]
    m.remoteAwaitForTest(NEIGH, KEY, 0x11223344);
    {
        std::vector<uint8_t> wrong = {0x8C, 0};
        put32(wrong, 0x55667788); // someone else's tag
        put16(wrong, 1), put16(wrong, 1);
        feed(m, wrong);
        CHECK(ui.neighbours == 0 && m.remoteWaitingForTest());
        std::vector<uint8_t> f = {0x8C, 0};
        put32(f, 0x11223344);
        put16(f, 30), put16(f, 2);
        f.insert(f.end(), OTHER, OTHER + 6), put32(f, 60), f.push_back((uint8_t)-8);
        f.insert(f.end(), KEY, KEY + 6), put32(f, 120); // the second one cut short: dropped
        feed(m, f);
        CHECK(ui.neighbours == 1 && ui.neighTotal == 30 && ui.neighCount == 1 && !memcmp(ui.firstNeigh, OTHER, 6));
        CHECK(ui.firstSnr == -8);
    }
    // more neighbours than the screen holds: capped at 12
    m.remoteAwaitForTest(NEIGH, KEY, 7);
    {
        std::vector<uint8_t> f = {0x8C, 0};
        put32(f, 7), put16(f, 500), put16(f, 100);
        for (int i = 0; i < 15; i++)
            f.insert(f.end(), OTHER, OTHER + 6), put32(f, (uint32_t)i), f.push_back(0);
        feed(m, f);
        CHECK(ui.neighbours == 2 && ui.neighCount == 12);
    }
    // telemetry and access list
    m.remoteAwaitForTest(TELEM, KEY, 9);
    {
        std::vector<uint8_t> f = {0x8C, 0};
        put32(f, 9), f.push_back(1), f.push_back(0x74), f.push_back(1), f.push_back(0x9A);
        feed(m, f);
        CHECK(ui.telemetry == 1 && ui.telemLen == 4);
    }
    m.remoteAwaitForTest(ACL, KEY, 10);
    {
        std::vector<uint8_t> f = {0x8C, 0};
        put32(f, 10);
        f.insert(f.end(), OTHER, OTHER + 6), f.push_back(3);
        f.push_back(0xAA); // a stray byte: not a client
        feed(m, f);
        CHECK(ui.acls == 1 && ui.aclCount == 1 && ui.firstAclPerms == 3);
    }
    // a binary answer before RESP_SENT gave the tag can't be matched: a hook-free wait has no tag
    m.remoteAwaitForTest(ACL, KEY, 0);
    {
        std::vector<uint8_t> f = {0x8C, 0};
        put32(f, 0);
        feed(m, f);
        CHECK(ui.acls == 2 && ui.aclCount == 0); // tag 0 known (the hook says so): an empty list
    }

    // a command line reply arrives as a DM of type 1 (CLI): to the Manage screen, not the chat
    {
        std::vector<uint8_t> f = {16 /*RESP_CONTACT_MSG_RECV_V3*/, 20, 0, 0};
        f.insert(f.end(), KEY, KEY + 6);
        f.push_back(0), f.push_back(1); // path length, type CLI
        put32(f, 1700000000);
        const char *t = "> v1.12.0";
        f.insert(f.end(), t, t + strlen(t));
        m.awaitForTest(false); // as if a sync were in flight (any answer kind but the app's)
        feed(m, f);
        CHECK(ui.replies == 1 && ui.reply == "> v1.12.0");
    }

    // hostile: random pushes while each kind waits, never a fault and never more than one answer per wait
    std::mt19937 rng(99);
    for (int round = 0; round < 100000; round++) {
        const uint8_t kind = (uint8_t)(1 + rng() % 5);
        m.remoteAwaitForTest(kind, KEY, rng() % 4);
        const size_t n = rng() % 260;
        std::vector<uint8_t> f(n);
        for (auto &b : f)
            b = (uint8_t)rng();
        if (n) {
            static const uint8_t codes[] = {0x85, 0x86, 0x87, 0x8C};
            f[0] = codes[rng() % 4];
        }
        if (n >= 8 && rng() % 2)
            memcpy(&f[2], KEY, 6); // half of them "from" the right node
        if (n >= 6 && rng() % 2)
            f[2] = f[3] = f[4] = f[5] = 0, f[2] = (uint8_t)(rng() % 4); // and many with a matching tag
        feed(m, f);
    }

    // radio settings with the repeat byte (index 11, after sf and cr): OK sets it, a refusal with repeat on is sent
    // again with repeat off (the radio settings still go), any other refusal isn't sent again
    {
        ZeroModel r("/tmp/hz-remote-test2");
        r.addLink("cap", "tcp:127.0.0.1:1");
        RecUi u2;
        r.setUi(&u2);
        const uint8_t ok[1] = {0 /*RESP_OK*/}, err[2] = {1 /*RESP_ERR*/, 6};
        r.radioInFlightForTest(true);
        r.injectFrame(0, ok, 1);
        CHECK(r.repeatEnabled());
        r.radioInFlightForTest(false);
        r.injectFrame(0, ok, 1);
        CHECK(!r.repeatEnabled());
        const size_t before = r.queuedForTest();
        r.radioInFlightForTest(true);
        r.injectFrame(0, err, 2);
        CHECK(r.queuedForTest() == before + 1);
        const std::vector<uint8_t> again = r.queuedFrameForTest(before);
        CHECK(again.size() == 12 && again[0] == 11 && again[9] == 11 && again[10] == 5 && again[11] == 0); // sf, cr kept
        CHECK(!r.repeatEnabled());
        r.radioInFlightForTest(false);
        r.injectFrame(0, err, 2);
        CHECK(r.queuedForTest() == before + 1); // no second resend
    }

    printf(fails ? "remote tests: %d FAILED\n" : "remote tests: ok\n", fails);
    return fails ? 1 : 0;
}
