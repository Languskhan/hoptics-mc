// Reach on the node's own screen: the parsers for a server's replies, the steps of a question and the sums, on a PC
// under ASan/UBSan. The replies are in CoreScope's shape (checked against a live server, December 2026).
#include "hx_reachnet.h"
#include "hx_feed.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
using namespace hxr;
static int bad = 0, done = 0;
#define OK(c) do { done++; if (!(c)) { bad++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

// a stand-in for the feed's task: replies by path
static std::map<std::string, std::string> server;
static std::string asked;
static bool busy = false;
namespace hxfeed
{
uint32_t ask(Who, const char *, const char *p) { if (busy) return 0; asked = p; return 7; }
int take(Who, uint32_t, char **b, size_t *n, char *e, size_t en)
{
    for (auto &s : server)
        if (!asked.compare(0, s.first.size(), s.first)) {
            if (s.second.empty()) break;
            *b = (char *)malloc(s.second.size() + 1); memcpy(*b, s.second.c_str(), s.second.size() + 1); *n = s.second.size();
            return 1;
        }
    snprintf(e, en, "not found");
    return -1;
}
}
static const std::string K1(64, 'a'), K2(64, 'b'), K3(64, 'c');
static std::string trace(const std::string &k, const char *name, const char *snr, const std::string &path) { return "{\"observer\":\"" + k + "\",\"observer_name\":\"" + name + "\",\"snr\":" + snr + ",\"path_json\":\"" + path + "\"}"; }
static std::string cand(const char *n, const char *la, const char *lo) { return std::string("{\"name\":\"") + n + "\",\"pubkey\":\"x\",\"lat\":" + la + ",\"lon\":" + lo + "}"; }

int main()
{
    const uint8_t H[8] = {0x8f, 0x31, 0xc0, 0x2a, 0x77, 0xde, 0x41, 0xb9};
    const std::string pkt = "{\"packets\":[{\"hash\":\"8f31c02a77de41b9\",\"payload_type\":4,\"route_type\":1,\"first_seen\":\"2026-12-25T07:00:00Z\",\"decoded_json\":"
                            "\"{\\\"pubKey\\\":\\\"" + K3 + "\\\",\\\"name\\\":\\\"My node\\\",\\\"lat\\\":45.02,\\\"lon\\\":-93.05}\"}],\"total\":1}";
    const std::string trs = "{\"traces\":[" + trace(K1, "Hill \\u202e<img>", "4.25", "[\\\"A410\\\",\\\"3E7B\\\"]") + "," + trace(K2, "Farm", "-9", "[]") + "," +
                            trace(K2, "bad", "1", "[\\\"zz\\\"]") + ",{\"observer\":\"nope\",\"path_json\":\"[]\"},5,null]}";
    const std::string hops = "{\"resolved\":{\"A410\":{\"confidence\":\"unique_prefix\",\"candidates\":[" + cand("Tower", "45.09", "-93.12") + "]},\"3E7B\":{\"confidence\":\"ambiguous\",\"candidates\":[" +
                             cand("Far", "40", "-80") + "," + cand("Near", "45.14", "-92.9") + "]},\"FFFF\":{\"candidates\":[]},\"<x>\":{}}}";
    const std::string obs = "{\"observers\":[{\"id\":\"" + K1 + "\",\"lat\":45.3,\"lon\":-92.9,\"iata\":\"SMF\"},{\"id\":\"" + K2 + "\",\"lat\":null,\"lon\":null}]}";
    { // each reply
        Packet p; memcpy(p.hash, H, 8);
        OK(hxreachnet::packet(pkt.data(), pkt.size(), p) && p.known && p.flood && p.type == 4 && p.at == 1766646000u + 365u * 86400u);
        // the server picks the date: right up to 2100 (a 32-bit long, the ESP32's, runs out in 2038), 0 for anything else
        const struct { const char *s; uint32_t t; } dates[] = {{"2026-12-25T07:00:00Z", 1798182000u}, {"2038-01-19T03:14:08Z", 2147483648u}, {"2099-01-01T00:00:00Z", 4070908800u}, {"2100-12-31T23:59:59Z", 4133980799u}, {"2101-01-01T00:00:00Z", 0u}, {"9999-12-31T23:59:59Z", 0u}, {"2019-12-31T23:59:59Z", 0u}, {"2026-13-01T00:00:00Z", 0u}};
        for (const auto &d : dates) {
            std::string q = pkt;
            q.replace(q.find("2026-12-25T07:00:00Z"), 20, d.s);
            Packet at;
            memcpy(at.hash, H, 8);
            OK(hxreachnet::packet(q.data(), q.size(), at) && at.at == d.t);
        }
        OK(!strcmp(p.origin, "CCCCCCCCCCCC") && p.from.placed && !strcmp(p.from.name, "My node") && std::fabs(p.from.lat - 45.02) < 1e-4);
        OK(hxreachnet::traces(trs.data(), trs.size(), p) && p.nr == 2 && p.nh == 2 && p.report[0].n == 2 && p.report[0].snr4 == 17 && p.report[1].n == 0 && p.report[1].snr4 == -36);
        OK(!strstr(p.report[0].who.name, "\xE2\x80\xAE")); // no direction override
        char arg[300]; OK(hxreachnet::hopsArg(p, arg, sizeof(arg)) && !strcmp(arg, "A410,3E7B"));
        OK(hxreachnet::places(hops.data(), hops.size(), p) && p.hop[0].sure && p.hop[0].n == 1 && !p.hop[1].sure && p.hop[1].n == 2);
        OK(hxreachnet::observers(obs.data(), obs.size(), p) && p.report[0].who.placed && !p.report[1].who.placed);
        Trip t; Place me; me.placed = true, me.lat = 45.02f, me.lon = -93.05f;
        Heard e; e.n = 1, e.size = 2, e.path[0] = 0xC0, e.path[1] = 0x9D;
        follow(&p, {e}, p.from, me, "", [](const uint8_t *c, int, Place &o) { if (c[0] != 0xC0) return false; o.placed = true, o.lat = 44.93f, o.lon = -92.94f; strcpy(o.name, "Quarry"); return true; }, t);
        OK(t.stops.size() == 3 && t.seers.size() == 2 && t.hops == 2 && t.seers[0].path.size() == 2);
        OK(!strcmp(t.stops[1].at.name, "Near") && t.stops[1].guess && !t.stops[0].guess && !strcmp(t.stops[2].at.name, "Quarry")); // the nearer of two
        OK(t.farKm > 30 && t.farKm < 40);
        const Verdict v = verdict(t, 9, true);
        OK(v.direct == 3 && v.repeaters == 3 && v.observers == 2 && v.tone == 2 && !strcmp(v.title, "Working well"));
        follow(&p, {}, Place(), me, "AAAAAAAAAAAA", [](const uint8_t *, int, Place &) { return false; }, t);
        OK(t.seers.size() == 1); // this radio's own report isn't an observer
        follow(nullptr, {}, Place(), Place(), "", [](const uint8_t *, int, Place &) { return false; }, t);
        OK(!strcmp(verdict(t, 7, false).title, "Nobody heard it") && t.farKm < 0);
    }
    { // links: busiest first, capped
        std::string j = "{\"links\":[";
        for (int i = 0; i < 40; i++) j += (i ? "," : "") + ("{\"name\":\"N" + std::to_string(i) + "\",\"pubkey\":\"" + K1 + "\",\"lat\":45,\"lon\":-93,\"we_hear\":" + std::to_string(i) + ",\"they_hear\":0}");
        j += ",{\"name\":\"x\",\"we_hear\":-5,\"they_hear\":1e30}]}";
        Links l; OK(hxreachnet::links(j.data(), j.size(), l) && l.n == MAX_LINKS && !strcmp(l.link[0].who.name, "N39") && l.more == 39 - MAX_LINKS);
    }
    { // a whole question, then a server that doesn't know the packet, a wrong reply, and one still busy
        server = {{"/api/packets", pkt}, {"/api/traces", trs}, {"/api/resolve", hops}, {"/api/observers", obs}};
        hxreachnet::Asker *a = new hxreachnet::Asker;
        OK(!a->askPacket("", H) && a->askPacket("srv", H) && !a->askPacket("srv", H) && a->res.state == Result::BUSY);
        for (int i = 0; i < 6; i++) a->tick(i);
        OK(a->res.state == Result::DONE && a->res.pk.known && a->res.pk.nr == 2 && a->res.pk.report[0].who.placed);
        server = {{"/api/packets", "{\"packets\":[]}"}};
        OK(a->askPacket("srv", H)); a->tick(1); OK(a->res.state == Result::DONE && !a->res.pk.known);
        server = {{"/api/packets", "<html>"}};
        OK(a->askPacket("srv", H)); a->tick(1); OK(a->res.state == Result::FAILED && a->res.err[0]);
        server = {{"/api/packets", pkt}, {"/api/traces", trs}}; // names and observers missing: what there is still shows
        OK(a->askPacket("srv", H)); for (int i = 0; i < 6; i++) a->tick(i);
        OK(a->res.state == Result::DONE && a->res.pk.nr == 2 && !a->res.pk.hop[0].n);
        busy = true; OK(a->askLinks("srv", K1.c_str())); a->tick(1); OK(a->res.state == Result::BUSY); a->tick(95000); OK(a->res.state == Result::FAILED);
        busy = false; server = {{"/api/nodes", "{\"links\":[]}"}}; OK(!a->askLinks("srv", "short") && a->askLinks("srv", K1.c_str())); a->tick(1); OK(a->res.state == Result::DONE && a->res.links.days == 3);
        a->askLinks("srv", K1.c_str()); a->drop(); OK(a->res.state == Result::IDLE); a->tick(1); OK(a->res.state == Result::IDLE);
        delete a;
    }
    { // hostile: every cut, and random damage, to every reply
        srand(3);
        const std::string all[] = {pkt, trs, hops, obs};
        Packet *p = new Packet; Links *l = new Links;
        for (const std::string &s : all) {
            auto every = [&](const std::string &x) {
                char *b = (char *)malloc(x.size() + 1); memcpy(b, x.c_str(), x.size() + 1); // as the feed hands it over: ASan sees any read past it
                memcpy(p->hash, H, 8); p->flood = true;
                hxreachnet::packet(b, x.size(), *p); hxreachnet::traces(b, x.size(), *p); hxreachnet::places(b, x.size(), *p); hxreachnet::observers(b, x.size(), *p); hxreachnet::links(b, x.size(), *l);
                Trip t; follow(p, {}, p->from, Place(), "", [](const uint8_t *, int, Place &) { return false; }, t); verdict(t, 9, true);
                free(b);
            };
            for (size_t i = 0; i < s.size(); i++) every(s.substr(0, i));
            for (int i = 0; i < 30000; i++) { std::string x = s; for (int k = 1 + rand() % 6; k; k--) { size_t at = (size_t)rand() % x.size(); if (rand() % 3) x[at] = "\"\\[]{},:0u9e-\xff"[rand() % 14]; else x.erase(at, (size_t)(1 + rand() % 9)); if (x.empty()) x = "{"; } every(x); }
        }
        std::string big = "{\"traces\":["; // more reports, codes and candidates than fit
        for (int i = 0; i < 400; i++) { char c[80]; snprintf(c, sizeof(c), "[\\\"%04X\\\",\\\"%04X\\\",\\\"%04X\\\"]", i, i + 400, i + 800); big += (i ? "," : "") + trace(i % 2 ? K1 : K2, "n", "0", c); }
        big += "]}"; p->flood = true;
        OK(hxreachnet::traces(big.data(), big.size(), *p) && p->nr == MAX_REPORTS && p->nh == MAX_HOPS && p->cut);
        char small[8]; hxreachnet::hopsArg(*p, small, sizeof(small)); OK(strlen(small) < sizeof(small));
        delete p; delete l;
    }
    printf("reach: %d checks, %d failed\n", done, bad);
    return bad ? 1 : 0;
}
