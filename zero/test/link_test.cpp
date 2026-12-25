// Hoptics Zero: the radio links when things go wrong: a USB radio pulled out, an address nobody answers at, and messages
// that were waiting when the radio went. Build and run with test/run_parse.sh (ASan/UBSan). MIT licence, see LICENSE.
#include "hx_link.h"
#include "hx_mt.h"
#include "zero_model.h"
#include <arpa/inet.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <set>
#include <sys/socket.h>
#include <unistd.h>

using namespace hz;
static int fails = 0;
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                         \
            fails++;                                                                                                   \
        }                                                                                                              \
    } while (0)

struct RecUi : hx::Ui {
    std::set<uint32_t> failed;
    void onMessage(const hx::Message &) override {}
    void onDelivered(uint32_t id, bool ok) override { ok ? (void)0 : (void)failed.insert(id); }
    void onPacket(const hx::Packet &) override {}
    void onContactsChanged() override {}
    void toast(const char *) override {}
};
static double secs()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
static std::string pty(int &master)
{
    master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0 || grantpt(master) || unlockpt(master))
        perror("pty"), exit(1);
    return ptsname(master);
}

int main()
{
    { // a USB radio: a quiet port stays up, one pulled out is closed and tried again
        int ma = -1;
        CompanionLink l("usb", "serial:" + pty(ma));
        int ups = 0, downs = 0;
        l.setEvents({[](const uint8_t *, size_t) {}, [&](bool up) { up ? ups++ : downs++; }});
        uint32_t ms = 1000;
        for (int i = 0; i < 20; i++)
            l.poll(ms += 15);
        CHECK(l.up() && ups == 1 && !downs);
        close(ma);
        for (int i = 0; i < 5; i++)
            l.poll(ms += 15);
        CHECK(!l.up() && downs == 1);
        int mb = -1;
        MtLink t("mt", "mt-serial:" + pty(mb));
        for (int i = 0; i < 20; i++)
            t.poll(ms += 15);
        CHECK(t.up());
        close(mb);
        for (int i = 0; i < 5; i++)
            t.poll(ms += 15);
        CHECK(!t.up());
    }
    { // nobody at that address (TEST-NET): no call waits for it, and it is given up in the end
        CompanionLink l("far", "tcp:192.0.2.1:5000");
        MtLink t("mt", "mt-tcp:192.0.2.1");
        double worst = 0;
        for (uint32_t ms = 1000; ms < 40000; ms += 100) {
            const double a = secs();
            l.poll(ms), t.poll(ms);
            worst = std::max(worst, secs() - a);
        }
        CHECK(worst < 0.25);
        CHECK(!l.up() && !t.up());
        CompanionLink bad("bad", "tcp:not an address:5000"), refused("ref", "tcp:127.0.0.1:1");
        for (uint32_t ms = 1000; ms < 9000; ms += 100)
            bad.poll(ms), refused.poll(ms);
        CHECK(!bad.up() && !refused.up());
    }
    { // the radio goes while messages are waiting: every one says so
        const int ls = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET, a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t n = sizeof(a);
        CHECK(!bind(ls, (sockaddr *)&a, n) && !listen(ls, 1) && !getsockname(ls, (sockaddr *)&a, &n));
        RecUi ui;
        ZeroModel m("/tmp/hz-link-test");
        m.addLink("cap", "tcp:127.0.0.1:" + std::to_string(ntohs(a.sin_port)));
        m.setUi(&ui);
        for (uint32_t ms = 1000; ms < 4000; ms += 100)
            m.poll(ms);
        CHECK(m.radioUp());
        const int c = accept(ls, nullptr, nullptr);
        // one channel and one contact, as the radio would tell of them
        std::string ch = std::string("\x12", 1) + '\0' + std::string("Public") + std::string(26, '\0') + std::string(16, '\x5a');
        auto say = [&](const std::string &b) {
            std::string f = ">";
            f += (char)(b.size() & 255), f += (char)(b.size() >> 8), f += b;
            CHECK(write(c, f.data(), f.size()) == (ssize_t)f.size());
        };
        say(ch);
        for (uint32_t ms = 4000; ms < 4300; ms += 20)
            m.poll(ms), usleep(500);
        hx::ConvKey k;
        std::set<uint32_t> ids;
        for (int i = 0; i < 3; i++)
            ids.insert(m.sendText(k, "hello"));
        CHECK(!ids.count(0) && ids.size() == 3);
        close(c);
        for (uint32_t ms = 4300; ms < 5000; ms += 20)
            m.poll(ms), usleep(500);
        CHECK(ui.failed == ids);
        close(ls);
    }
    { // passwords kept for repeaters: whole, replaced, forgotten, and a broken file gives nothing
        ZeroModel m("/tmp/hz-link-test");
        const uint8_t a[6] = {1, 2, 3, 4, 5, 6}, b[6] = {1, 2, 3, 4, 5, 7};
        char p[40];
        m.saveData("remote_pw", "");
        CHECK(!m.savedPassword(a, p, sizeof(p)));
        m.savePassword(a, "tab\there\nand \xF0\x9F\x90\xB8"), m.savePassword(b, "two"), m.savePassword(b, "three");
        CHECK(m.savedPassword(a, p, sizeof(p)) && !strcmp(p, "tab\there\nand \xF0\x9F\x90\xB8"));
        CHECK(m.savedPassword(b, p, sizeof(p)) && !strcmp(p, "three") && !m.savedPassword(b, p, 3));
        m.savePassword(a, "");
        CHECK(!m.savedPassword(a, p, sizeof(p)) && m.savedPassword(b, p, sizeof(p)));
        for (const char *s : {"010203040507\t7", "010203040507\tzz\n", "010203040507\t00\n", "010203040507", "\n\n\n", "\t", "010203040507\t"}) {
            m.saveData("remote_pw", s);
            CHECK(!m.savedPassword(b, p, sizeof(p)));
        }
        srand(7);
        for (int i = 0; i < 2000; i++) {
            std::string s = "010203040507\t";
            for (int k = rand() % 90; k > 0; k--)
                s += "0123456789abcdef\t\n\0x"[rand() % 20];
            m.saveData("remote_pw", s), m.savedPassword(b, p, sizeof(p)), m.savePassword(a, "x");
        }
        m.saveData("remote_pw", "");
    }
    printf(fails ? "%d link checks failed\n" : "links: ok\n", fails);
    return fails != 0;
}
