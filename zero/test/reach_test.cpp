// Hoptics Zero: Reach's engine: packet ids checked against values worked out independently, routes put together, a radio's
// echoes and traces, a server's answers good and hostile. Build and run with test/run_parse.sh (ASan/UBSan). MIT licence.
#include "zero_model.h"
#include "zero_reach.h"
#include <arpa/inet.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

extern "C" {
void ed25519_create_keypair(unsigned char *pub, unsigned char *priv, const unsigned char *seed);
void ed25519_sign(unsigned char *sig, const unsigned char *msg, size_t len, const unsigned char *pub, const unsigned char *priv);
}
using namespace hz;
static int fails = 0;
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                         \
            fails++;                                                                                                   \
        }                                                                                                              \
    } while (0)

static std::vector<uint8_t> frameSent(uint32_t ts, uint8_t ch, const std::string &t)
{
    std::vector<uint8_t> f = {3, 0, ch, (uint8_t)ts, (uint8_t)(ts >> 8), (uint8_t)(ts >> 16), (uint8_t)(ts >> 24)};
    f.insert(f.end(), t.begin(), t.end());
    return f;
}
static std::vector<uint8_t> flood(uint8_t type, const std::vector<uint8_t> &path, uint8_t size, const std::vector<uint8_t> &pay)
{
    std::vector<uint8_t> r = {(uint8_t)(type << 2 | 1), (uint8_t)((size - 1) << 6 | path.size() / size)};
    r.insert(r.end(), path.begin(), path.end()), r.insert(r.end(), pay.begin(), pay.end());
    return r;
}
static void script(const char *path, const std::string &body) // a stand-in for reach.py
{
    FILE *f = fopen(path, "w");
    fputs(("import sys, time\n" + body).c_str(), f);
    fclose(f);
}

struct Node { // somebody with a key
    uint8_t pub[32], priv[64];
    explicit Node(uint8_t n)
    {
        uint8_t seed[32];
        memset(seed, n, 32), ed25519_create_keypair(pub, priv, seed);
    }
    std::vector<uint8_t> advert(uint32_t ts, const std::string &name) const
    {
        std::vector<uint8_t> m(pub, pub + 32);
        for (int i = 0; i < 4; i++)
            m.push_back((uint8_t)(ts >> 8 * i));
        m.push_back(0x81), m.insert(m.end(), name.begin(), name.end());
        uint8_t sig[64];
        ed25519_sign(sig, m.data(), m.size(), pub, priv);
        m.insert(m.begin() + 36, sig, sig + 64);
        return m;
    }
};

int main()
{
    { // FIPS-197, C.1
        uint8_t k[16], in[16], out[16];
        for (int i = 0; i < 16; i++)
            k[i] = (uint8_t)i, in[i] = (uint8_t)(i * 17);
        static const uint8_t want[16] = {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30, 0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a};
        aes128(k, in, out);
        CHECK(!memcmp(out, want, 16));
    }
    static const uint8_t PUB[16] = {0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a, 0xc9, 0xe5, 0xed, 0xba, 0xa1, 0x15, 0xcd, 0x72};
    { // made with python3-cryptography, as MeshCore's sendGroupMessage does; the longest is cut to the same 160 letters
        PacketId id;
        CHECK(channelTextId(PUB, 1767225600, "Ridge One", "hello mesh", 10, id) && idHex(id) == "61b5fd1e129992f6");
        const std::string x(149, 'x');
        CHECK(channelTextId(PUB, 1767225600, "Ridge One", x.c_str(), x.size(), id) && idHex(id) == "f32aa838fe54888a");
        const std::string big(5000, 'y');
        channelTextId(PUB, 1, std::string(300, 'n').c_str(), big.c_str(), big.size(), id);
    }
    for (const char *h : {"scope.example.org", "a.bc"})
        CHECK(hostOk(h));
    for (const char *h : {"", "localhost", "a.b/c", "a.b:80", "u@a.b", "A.b.c", "-a.bc", "a..bc", ".a.bc", "a.bc.", "a.b c", "a.bc\n", "--help.x"})
        CHECK(!hostOk(h));

    { // routes: the shortest way to each, shared codes stay guesses, two routes that meet, a loop
        std::vector<Report> r(3);
        r[0].path = {"AA11", "BB22", "CC33"}, r[1].path = {"BB22", "AA11", "BB22"}, r[2].path = {"AA11", "DD44"};
        r[2].who = "0123456789AB", r[2].name = "Obs", r[2].at = Spot::of(38.9, -121.0);
        const Look look = [](const std::string &c) {
            Places p;
            p.list.push_back({"R " + c, "", Spot::of(38.7, -121.1)});
            p.sure = c != "DD44", p.n = c == "DD44" ? 3 : 1;
            return p;
        };
        const Trip t = follow(r, look, Spot::of(38.6, -121.2));
        CHECK(t.hops.size() == 4 && t.hop("AA11") >= 0 && t.hops[(size_t)t.hop("BB22")].d == 1 && t.hops[(size_t)t.hop("CC33")].d == 2);
        CHECK(t.hops[(size_t)t.hop("DD44")].guess && !t.hops[(size_t)t.hop("AA11")].guess && t.watchers.size() == 1 && t.farKm > 30 && t.farKm < 45);
        CHECK(judge(Trip(), 9, false).tone == Verdict::BAD && !judge(t, 9, true).title.empty());
        CHECK(follow({}, Look(), Spot()).hops.empty());
    }
    { // a server can say anything
        ReachAnswer a;
        a.text("P\t5\t1\nR\tA0A0A0A0A0A0\tObs\tSMF\t38.5\t-121.4\t5.2\tAA11,BB22\nH\tAA11\t1\t1\tOak\t38.6\t-121.3\tAA1100000000\nL\tOak\tAA11\t38\t-121\t9\t3\t1\nA\t0123456789abcdef\nD\t3\n");
        CHECK(a.gotPacket && a.packet.reports.size() == 1 && a.packet.reports[0].path.size() == 2 && a.packet.places.count("AA11") && a.adverts.size() == 1 && a.days == 3);
        ReachAnswer b;
        std::string many;
        for (int i = 0; i < 300; i++) {
            many += "R\tA0A0A0A0A0A0\tObs\t\t\t\t\t";
            for (int k = 0; k < 60; k++) {
                char c[8];
                snprintf(c, sizeof(c), k ? ",%04X" : "%04X", (i * 60 + k) & 0xFFFF);
                many += c;
            }
            many += "\n";
        }
        ReachAnswer lots;
        lots.text(many);
        CHECK(!lots.packet.reports.empty() && lots.codes.size() <= 200 && follow(lots.packet.reports, Look(), Spot()).hops.size() <= 200);
        b.text("R\tshort\tx\t\t\t\t\t\nR\tA0A0A0A0A0A0\tObs\t\tnan\tinf\t1e99\tAA11,../..\nH\tZZ\t1\t1\tx\t1\t1\t\nA\txyz\nP\t99\t1\nD\t-4\n" + std::string(5000, 'R'));
        CHECK(!b.gotPacket && b.packet.reports.empty() && b.packet.places.empty() && b.adverts.empty() && !b.days);
        srand(11);
        for (int i = 0; i < 20000; i++) {
            std::string s(1, "PORHDLAE"[rand() % 8]);
            for (int k = rand() % 120; k > 0; k--)
                s += rand() % 4 ? "\t,.-0123456789ABCDEFabcdef"[rand() % 26] : (char)rand();
            ReachAnswer x;
            x.text(s + "\n" + s);
            CHECK(x.packet.reports.size() < 301);
            follow(x.packet.reports, Look(), Spot());
        }
    }

    // with a radio: what is sent, and heard again
    mkdir("/tmp/hz-reach-test", 0700);
    unlink("/tmp/hz-reach-test/reach_server"), unlink("/tmp/hz-reach-test/reach_tests");
    const int ls = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in ad{};
    ad.sin_family = AF_INET, ad.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t n = sizeof(ad);
    CHECK(!bind(ls, (sockaddr *)&ad, n) && !listen(ls, 1) && !getsockname(ls, (sockaddr *)&ad, &n));
    ZeroModel m("/tmp/hz-reach-test");
    Reach r(m);
    m.sentTap = [&](const std::vector<uint8_t> &f, uint32_t id) { r.onSent(f, id); };
    m.refusedTap = [&] { r.onRefused(); };
    m.traceTap = [&](uint32_t tag, uint8_t fl, const uint8_t *p, size_t l, const int8_t *s, size_t k) { r.onTrace(tag, fl, p, l, s, k); };
    m.addLink("cap", "tcp:127.0.0.1:" + std::to_string(ntohs(ad.sin_port)));
    uint32_t ms = 1000;
    auto run = [&](uint32_t t) {
        for (const uint32_t e = ms + t; ms < e; ms += 20)
            m.poll(ms), r.poll(ms), usleep(300);
    };
    run(3000);
    const int c = accept(ls, nullptr, nullptr);
    auto say = [&](std::vector<uint8_t> b) {
        std::vector<uint8_t> f = {'>', (uint8_t)b.size(), (uint8_t)(b.size() >> 8)};
        f.insert(f.end(), b.begin(), b.end());
        CHECK(write(c, f.data(), f.size()) == (ssize_t)f.size());
    };
    std::vector<uint8_t> ch(50, 0);
    ch[0] = 18, memcpy(&ch[2], "Public", 6), memcpy(&ch[34], PUB, 16);
    const Node self(1), roof(2);
    std::vector<uint8_t> si = {5, 1, 22, 22};
    si.insert(si.end(), self.pub, self.pub + 32), si.resize(si.size() + 22, 0);
    si.insert(si.end(), {'Z', 'e', 'r', 'o'});
    say(ch), run(200), say(si), run(200);
    uint8_t mine[32];
    m.pubKey(mine);
    CHECK(!memcmp(mine, self.pub, 32));
    r.onSent(frameSent(1767225600, 0, "hello mesh"), 77);
    CHECK(r.log().size() == 1 && r.log()[0].known && r.byChatId(77) && !r.byChatId(78) && !r.byChatId(0));
    PacketId id;
    CHECK(channelTextId(PUB, 1767225600, m.nodeName(), "hello mesh", 10, id) && r.log()[0].hash == id);
    r.onSent(frameSent(1, 39, "no such channel"), 1), r.onSent({3}, 2), r.onSent({}, 3), r.onSent({2, 0, 0, 1}, 4);
    CHECK(r.log().size() == 1);
    // an advert of ours, passed on twice by one way and once by another; one of somebody else's; broken ones
    r.onSent({7, 1}, 0);
    std::vector<uint8_t> pay = self.advert(1, "Zero"), other = roof.advert(1, "Roof"), fake = self.advert(2, "Zero");
    auto heard = [&](const std::vector<uint8_t> &p) { r.onHeard(p.data(), p.size(), 20); };
    fake[101] ^= 1, heard(flood(4, {0xAA, 0x11}, 2, fake)); // somebody else saying they are us
    fake.resize(60), heard(flood(4, {0xAA, 0x11}, 2, fake));
    CHECK(!r.log()[0].known && !r.log()[0].copies);
    heard(flood(4, {0xAA, 0x11}, 2, pay)), heard(flood(4, {0xAA, 0x11}, 2, pay)), heard(flood(4, {0xBB, 0x22, 0xAA, 0x11}, 2, pay));
    heard(flood(4, {}, 1, pay)); // our own transmission in a second radio: nobody passed it on
    heard(flood(4, {1}, 1, other));
    CHECK(r.log()[0].kind == Reach::ADVERT && r.log()[0].known && r.log()[0].copies == 3 && r.log()[0].echoes.size() == 2 && r.log()[0].firstHops() == 2);
    srand(3);
    for (int i = 0; i < 20000; i++) {
        std::vector<uint8_t> x((size_t)(rand() % 60));
        for (uint8_t &v : x)
            v = (uint8_t)rand();
        r.onHeard(x.data(), x.size(), rand() % 256 - 128);
        std::vector<int8_t> sn(x.size() + 1);
        r.onTrace((uint32_t)rand(), (uint8_t)rand(), x.data(), x.size(), sn.data(), sn.size());
    }
    // a trace: out and back, only its own answer counts
    std::string err;
    CHECK(!r.startTrace({}, err) && !r.startTrace({"AA11", "BB22", "CC"}, err) && !r.startTrace(std::vector<std::string>(7, "AA"), err));
    CHECK(r.startTrace({"AA", "BB"}, err) && !r.startTrace({"AA"}, err));
    const uint8_t tp[3] = {0xAA, 0xBB, 0xAA};
    const int8_t ts[4] = {20, -8, 4, 12};
    r.onTrace(r.trace().tag + 1, 0, tp, 3, ts, 4), r.onTrace(r.trace().tag, 0, tp, 2, ts, 3), r.onTrace(r.trace().tag, 0, tp, 3, ts, 3);
    CHECK(r.trace().state == Reach::Trace::WAIT);
    const uint8_t odd[3] = {0xAA, 0xCC, 0xAA};
    r.onTrace(r.trace().tag, 0, odd, 3, ts, 4); // not the way it was sent
    CHECK(r.trace().state == Reach::Trace::WAIT);
    r.onTrace(r.trace().tag, 0, tp, 3, ts, 4);
    CHECK(r.trace().state == Reach::Trace::DONE && r.trace().legs.size() == 4 && r.trace().legs[1].snr == -2 && r.trace().legs[3].to.empty());
    // a server: none until one is picked, asked once at a time, a helper that misbehaves does no harm
    const uint32_t no = r.log()[0].no;
    r.ask(no);
    CHECK(!r.asking() && r.server().empty() && !r.setServer("not a host") && r.setServer("scope.example.org"));
    r.helper = "/tmp/hz-reach-test/help.py";
    script(r.helper.c_str(), "print('P\\t4\\t1'); print('R\\tA0A0A0A0A0A0\\tObs\\tSMF\\t38.5\\t-121.4\\t5.2\\tAA11'); assert sys.argv[1:3] == ['scope.example.org', 'packet']\n");
    r.ask(no);
    CHECK(r.askingFor(no));
    for (int i = 0; i < 200 && r.asking(); i++)
        run(100), usleep(20000);
    CHECK(r.byNo(no)->asked && r.trip(*r.byNo(no)).watchers.size() == 1);
    script(r.helper.c_str(), "print('E\\tThe server is busy.'); sys.exit(1)\n");
    r.ask(no, true);
    for (int i = 0; i < 200 && r.asking(); i++)
        run(100), usleep(20000);
    CHECK(r.byNo(no)->error == "The server is busy." && r.byNo(no)->asked); // what was known stays
    script(r.helper.c_str(), "time.sleep(0.1)\nfor i in range(9000): print('A\\t0123456789abcdef')\nprint('D\\t3')\n"); // more than a pipe holds, read late: all of it
    r.askLinks();
    usleep(600000);
    for (int i = 0; i < 400 && r.asking(); i++)
        run(200), usleep(10000);
    CHECK(r.links().days == 3 && r.links().adverts.size() == 50);
    script(r.helper.c_str(), "while True: sys.stdout.write('R\\t' * 5000)\n"); // without end: cut off
    r.askLinks();
    for (int i = 0; i < 400 && r.asking(); i++)
        run(200), usleep(10000);
    CHECK(!r.asking() && r.linksReady() && r.links().links.empty());
    { // kept: the server; and what was sent can't grow without end
        Reach again(m);
        CHECK(again.server() == "scope.example.org");
        for (uint32_t i = 0; i < 500; i++)
            again.onSent(frameSent(i, 0, "x"), i + 1);
        CHECK(again.log().size() == 60 && again.log()[0].id == 500);
    }
    CHECK(r.verdict(9).tested == false); // no test yet: nothing to say
    r.setServer("");
    // this radio's test: the advert goes out, its echo makes it "heard", and the result is kept
    script(r.helper.c_str(), "pass\n");
    CHECK(r.startTest() && r.test().state == Reach::Test::READY);
    for (int i = 0; i < 60 && r.test().state == Reach::Test::READY; i++) // the radio answers what was asked before it
        say({0}), run(100);
    CHECK(r.test().state == Reach::Test::LISTEN && r.testSent());
    heard(flood(4, {0xAA, 0x11}, 2, self.advert(5, "Zero")));
    run(100);
    CHECK(r.test().state == Reach::Test::HEARD);
    run(50000);
    CHECK(r.test().state == Reach::Test::DONE && r.past().size() == 1 && r.past()[0].repeats == 1);
    char hex[65];
    for (int i = 0; i < 32; i++)
        snprintf(hex + 2 * i, 3, "%02x", roof.pub[i]);
    CHECK(!r.startTest("zz") && r.startTest(hex, "Roof"));
    run(1000);
    pay = roof.advert(9, "Roof"), pay[40] ^= 1, heard(flood(4, {1}, 1, pay));
    CHECK(r.test().state == Reach::Test::LISTEN);
    heard(flood(4, {1}, 1, roof.advert(9, "Roof")));
    CHECK(r.test().state == Reach::Test::HEARD);
    run(130000);
    CHECK(r.test().state == Reach::Test::DONE);
    const size_t sentBefore = r.log().size();
    CHECK(r.startTest(r.test().key, r.test().name) && !r.test().self && r.test().name == "Roof"); // again: the same radio
    run(5000);
    CHECK(r.log().size() == sentBefore);
    script(r.helper.c_str(), "time.sleep(60)\n");
    CHECK(r.setServer("scope.example.org") && r.startTest() && r.setServer("")); // the server changed under a test: it goes on
    for (int i = 0; i < 60 && r.test().state == Reach::Test::READY; i++)
        say({0}), run(100);
    CHECK(r.test().state == Reach::Test::LISTEN);
    r.stopTest();
    { // a server that can't say what it had before: an old advert never passes for the new one, and no figures are kept
        const size_t had = r.past().size();
        script(r.helper.c_str(), "import os\n"
                                 "f = '/tmp/hz-reach-test/n'; k = int(open(f).read()) if os.path.exists(f) else 0; open(f, 'w').write(str(k + 1))\n"
                                 "if sys.argv[2] == 'adverts' and k == 0: print('E\\tThe server is busy.'); sys.exit(1)\n"
                                 "if sys.argv[2] == 'adverts': print('A\\t0123456789abcdef')\n"
                                 "else: print('P\\t4\\t1'); print('R\\tA0A0A0A0A0A0\\tObs\\tSMF\\t38.5\\t-121.4\\t5.2\\tAA11')\n");
        unlink("/tmp/hz-reach-test/n");
        CHECK(r.setServer("scope.example.org") && r.startTest(hex, "Roof"));
        for (int i = 0; i < 300 && r.test().state != Reach::Test::DONE; i++)
            run(500), usleep(10000);
        CHECK(r.test().state == Reach::Test::DONE && !r.verdict(9).tested && r.past().size() == had);
        // and one that can: only what it hadn't before counts
        script(r.helper.c_str(), "import os\n"
                                 "f = '/tmp/hz-reach-test/n'; k = int(open(f).read()) if os.path.exists(f) else 0; open(f, 'w').write(str(k + 1))\n"
                                 "if sys.argv[2] == 'adverts': print('A\\t0123456789abcdef' + ('\\nA\\tfedcba9876543210' if k > 1 else ''))\n"
                                 "else: print('P\\t4\\t1'); print('R\\tA0A0A0A0A0A0\\tObs\\tSMF\\t38.5\\t-121.4\\t5.2\\tAA11'); assert sys.argv[3] == 'fedcba9876543210'\n");
        unlink("/tmp/hz-reach-test/n");
        CHECK(r.startTest(hex, "Roof"));
        for (int i = 0; i < 300 && r.test().state != Reach::Test::DONE; i++)
            run(500), usleep(10000);
        CHECK(r.verdict(9).tested && r.testSent() && idHex(r.testSent()->hash) == "fedcba9876543210" && r.past().size() == had + 1);
        r.setServer(""), r.stopTest();
    }
    { // refused by the radio: it isn't in the list, and a test of this radio says it wasn't sent
        const size_t n0 = r.log().size();
        r.onSent(frameSent(77, 0, "too much"), 900);
        CHECK(r.log().size() == std::min<size_t>(60, n0 + 1) && r.byChatId(900) && r.counted(r.log()[0]).nHops == 0);
        r.onRefused(), r.onRefused(), r.onRefused(); // once is enough
        CHECK(!r.byChatId(900) && r.log().size() >= n0 - 1);
        CHECK(r.startTest());
        for (int i = 0; i < 60 && r.test().state == Reach::Test::READY; i++)
            say({0}), run(100);
        CHECK(r.test().state == Reach::Test::LISTEN);
        say({1, 3}), run(200);
        CHECK(r.test().state == Reach::Test::DONE && !r.verdict(9).tested && r.verdict(9).title == "The advert wasn't sent");
    }
    close(c), close(ls);
    printf(fails ? "%d reach checks failed\n" : "reach: ok\n", fails);
    return fails != 0;
}
