// Hoptics Zero: joining and leaving channels through the companion, against a small stand-in radio on a local socket:
// one that does as asked, one that refuses and one that doesn't answer. Build and run with test/run_parse.sh
// (ASan/UBSan). MIT licence, see LICENSE.
#include "zero_model.h"
#include <arpa/inet.h>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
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
    std::string said;
    void onMessage(const hx::Message &) override {}
    void onDelivered(uint32_t, bool) override {}
    void onPacket(const hx::Packet &) override {}
    void onContactsChanged() override {}
    void toast(const char *t) override { said = t; }
};

struct Radio {
    enum Mode { OBEY, REFUSE, SILENT } mode = OBEY; // how it takes CMD_SET_CHANNEL
    int ls = -1, c = -1, port = 0;
    std::string in;
    uint8_t slot[8][48] = {};
    std::vector<std::string> sets, places;
    std::string person; // the one contact: key 32, type, flags, path length, path 64, name 32, last advert, lat, lon, last change
    std::vector<std::string> updates;
    bool refuseUpdate = false;
    Radio()
    {
        ls = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t n = sizeof(a);
        if (bind(ls, (sockaddr *)&a, n) || listen(ls, 1) || getsockname(ls, (sockaddr *)&a, &n))
            perror("socket"), exit(1);
        port = ntohs(a.sin_port);
        fcntl(ls, F_SETFL, O_NONBLOCK);
        put(0, "Public", 0x8b), put(1, "smf", 0x22);
    }
    ~Radio() { close(c), close(ls); }
    void put(int i, const char *name, uint8_t k)
    {
        memset(slot[i], 0, 48);
        memcpy(slot[i], name, strlen(name));
        memset(slot[i] + 32, k, 16);
    }
    void say(const std::string &b)
    {
        std::string f = ">";
        f += (char)(b.size() & 255), f += (char)(b.size() >> 8), f += b;
        if (write(c, f.data(), f.size()) != (ssize_t)f.size())
            printf("FAIL short write\n"), fails++;
    }
    void serve()
    {
        if (c < 0) {
            c = accept(ls, nullptr, nullptr);
            if (c < 0)
                return;
            fcntl(c, F_SETFL, O_NONBLOCK);
        }
        char b[1024];
        for (ssize_t n; (n = read(c, b, sizeof(b))) > 0;)
            in.append(b, (size_t)n);
        while (in.size() >= 3) {
            const size_t n = (uint8_t)in[1] | (uint8_t)in[2] << 8;
            if (in.size() < 3 + n)
                break;
            const std::string f = in.substr(3, n);
            in.erase(0, 3 + n);
            const uint8_t cmd = (uint8_t)f[0];
            if (cmd == 31 && (uint8_t)f[1] < 8)
                say(std::string("\x12", 1) + f[1] + std::string((char *)slot[(uint8_t)f[1]], 48));
            else if (cmd == 14)
                places.push_back(f), say(std::string("\0", 1));
            else if (cmd == 32) {
                sets.push_back(f);
                if (mode == SILENT)
                    continue;
                if (mode == REFUSE || f.size() != 50 || (uint8_t)f[1] >= 8) {
                    say(std::string("\x01\x06", 2));
                    continue;
                }
                memcpy(slot[(uint8_t)f[1]], f.data() + 2, 48);
                say(std::string("\0", 1));
            } else if (cmd == 4 && !person.empty()) {
                say(std::string("\x02\x01\0\0\0", 5)), say("\x03" + person), say(std::string("\x04\0\0\0\0", 5));
            } else if (cmd == 30 && !person.empty() && f.compare(1, 32, person, 0, 32) == 0)
                say("\x03" + person);
            else if (cmd == 9) {
                updates.push_back(f);
                if (refuseUpdate || f.size() != person.size() + 1) {
                    say(std::string("\x01\x06", 2));
                    continue;
                }
                person = f.substr(1);
                say(std::string("\0", 1));
            } else
                say(std::string("\x01\x01", 2));
        }
    }
};

struct Rig {
    Radio r;
    RecUi ui; // outlives the model, which tells it when its link closes
    ZeroModel m{"/tmp/hz-channel-test"};
    uint32_t ms = 1000;
    explicit Rig(const std::string &person = "")
    {
        r.person = person;
        m.addLink("cap", "tcp:127.0.0.1:" + std::to_string(r.port));
        m.setUi(&ui);
        run(6000);
        CHECK(m.radioUp());
    }
    void run(uint32_t forMs) // the clock runs faster than the wall's
    {
        for (const uint32_t end = ms + forMs; ms < end; ms += 20) {
            m.poll(ms);
            usleep(200);
            r.serve();
        }
    }
    bool has(uint8_t i, const char *name)
    {
        hx::Channel c;
        return m.channelAt(i, c) && !strcmp(c.name, name);
    }
    bool empty(uint8_t i)
    {
        hx::Channel c;
        return !m.channelAt(i, c);
    }
};
} // namespace

int main()
{
    uint8_t key[16], zeros[16] = {};
    memset(key, 0x5a, 16);
    static const uint8_t PUB[16] = {0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a, 0xc9, 0xe5, 0xed, 0xba, 0xa1, 0x15, 0xcd, 0x72};
    { // no radio: nothing is joined or left
        ZeroModel m("/tmp/hz-channel-test");
        m.addLink("cap", "tcp:127.0.0.1:1");
        CHECK(!m.removeChannel(0) && m.addPrivateChannel("camp", key) == -1);
    }
    { // a favourite: only that one bit of the contact changes, on the contact as the radio has it now
        std::string p(32, '\x42');
        p += std::string("\x01\x06\x03", 3) + std::string(64, '\x5c') + std::string("Dana") + std::string(28, '\0') + std::string("\x01\x02\x03\x04", 4);
        for (int32_t v : {38680000, -121210000, 1700000000})
            p.append((const char *)&v, 4);
        const uint8_t who[6] = {0x42, 0x42, 0x42, 0x42, 0x42, 0x42}, nobody[6] = {9, 9, 9, 9, 9, 9};
        Rig t(p);
        hx::Contact c;
        CHECK(t.m.findContact(who, c) && !c.favourite && t.m.canFavourite(who) && !t.m.canFavourite(nobody) && !t.m.setFavourite(nobody, true));
        t.r.person[34] = 2, t.r.person[35] = 0x11; // its route changed since: the new one is kept
        CHECK(t.m.setFavourite(who, true));
        t.run(3000);
        std::string want = p;
        want[33] = 7, want[34] = 2, want[35] = 0x11;
        CHECK(t.r.updates.size() == 1 && t.r.updates[0] == "\x09" + want && t.r.person == want);
        CHECK(t.m.findContact(who, c) && c.favourite && c.hasPos && c.pathLen == 2);
        CHECK(t.m.setFavourite(who, true)); // it is one already: nothing to send
        t.run(3000);
        CHECK(t.r.updates.size() == 1);
        CHECK(t.m.setFavourite(who, false) && t.m.setFavourite(who, true) && t.m.setFavourite(who, false)); // changed your mind: the last one counts
        t.run(3000);
        CHECK(t.r.updates.size() == 2 && (uint8_t)t.r.person[33] == 6 && t.m.findContact(who, c) && !c.favourite);
        t.r.refuseUpdate = true; // refused: what shows is what the radio kept
        CHECK(t.m.setFavourite(who, true));
        t.run(3000);
        CHECK((uint8_t)t.r.person[33] == 6 && t.m.findContact(who, c) && !c.favourite);
        t.r.refuseUpdate = false;
        const size_t n = t.r.updates.size();
        t.r.person.resize(140); // cut short: never sent back
        CHECK(t.m.setFavourite(who, true));
        t.run(3000);
        CHECK(t.r.updates.size() == n);
    }
    { // a radio that does as asked
        Rig t;
        CHECK(t.has(0, "Public") && t.has(1, "smf") && t.empty(2));
        // out of range, empty and the Meshtastic chat's slot: refused, nothing sent
        CHECK(!t.m.removeChannel(2) && !t.m.removeChannel(39) && !t.m.removeChannel(40) && !t.m.removeChannel(255));
        CHECK(!t.m.channelRemovable(40) && t.m.channelRemovable(1));
        t.run(200);
        CHECK(t.r.sets.empty());
        // leave: gone at once, an emptied slot on the radio (name and key all zeros), and still gone after the read-back
        CHECK(t.m.removeChannel(1) && t.empty(1));
        CHECK(!t.m.removeChannel(1));
        t.run(1000);
        CHECK(t.r.sets.size() == 1 && t.r.sets[0] == std::string("\x20\x01", 2) + std::string(48, '\0'));
        CHECK(t.empty(1) && t.has(0, "Public"));
        // the slot is used again
        CHECK(t.m.joinHashChannel("test") == 1);
        t.run(1000);
        CHECK(t.has(1, "#test") && !memcmp(t.r.slot[1], "#test", 6));
        // a private channel, and the keys and names it won't take
        CHECK(t.m.addPrivateChannel("camp", key) == 2);
        t.run(1000);
        CHECK(t.has(2, "camp") && !memcmp(t.r.slot[2] + 32, key, 16));
        CHECK(t.m.addPrivateChannel("camp", key) == 2);
        CHECK(t.m.addPrivateChannel("other", key) == -3);
        CHECK(t.m.addPrivateChannel("x", zeros) == -3 && t.m.addPrivateChannel("x", PUB) == -3);
        key[0] = 1;
        CHECK(t.m.addPrivateChannel("camp", key) == -2);
        CHECK(t.m.addPrivateChannel("", key) == -1 && t.m.addPrivateChannel(std::string(32, 'n').c_str(), key) == -1);
        // leave and join in one go, before the radio has answered either
        CHECK(t.m.removeChannel(1) && t.m.joinHashChannel("camp-2") == 1);
        t.run(1000);
        CHECK(t.has(1, "#camp-2"));
    }
    { // a radio that refuses: the channel comes back, and the screen says so
        Rig t;
        t.r.mode = Radio::REFUSE;
        CHECK(t.m.removeChannel(1) && t.empty(1));
        t.run(1000);
        CHECK(t.has(1, "smf") && t.ui.said == "The radio didn't remove that channel");
    }
    { // one that doesn't answer: asked again what it has, so the channel comes back
        Rig t;
        t.r.mode = Radio::SILENT;
        CHECK(t.m.removeChannel(1) && t.empty(1));
        t.run(6000);
        CHECK(t.has(1, "smf"));
    }
    { // a position chosen by hand: sent to the radio, checked, kept, and let go
        Rig t;
        int32_t la = 0, lo = 0;
        CHECK(!t.m.pinnedPosition(la, lo));
        CHECK(!t.m.pinPosition(0, 0) && !t.m.pinPosition(90000001, 5) && !t.m.pinPosition(5, -180000001) && t.r.places.empty());
        CHECK(t.m.pinPosition(38581600, -121494400));
        t.run(300);
        CHECK(t.r.places.size() == 1 && t.r.places[0] == std::string("\x0e\x60\xb5\x4c\x02\x80\x24\xc2\xf8", 9));
        CHECK(t.m.pinnedPosition(la, lo) && la == 38581600 && lo == -121494400);
        t.m.unpinPosition();
        CHECK(!t.m.pinnedPosition(la, lo));
    }
    printf(fails ? "channel tests: %d FAILED\n" : "channel tests: ok\n", fails);
    return fails ? 1 : 0;
}
