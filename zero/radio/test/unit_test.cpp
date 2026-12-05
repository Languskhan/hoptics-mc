// Hoptics Radio unit tests (run under ASan/UBSan by run_unit.sh): the file layer's path checks and safe writes, the
// companion link's framing, and the simulation's packets. MIT licence, see LICENSE.
#include "hr_fs.h"
#include "hr_sim.h"
#include "hr_tcp.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

static int fails = 0;
#define CHECK(c, what)                                                                                                 \
    do {                                                                                                               \
        if (c)                                                                                                         \
            printf("  ok    %s\n", what);                                                                              \
        else {                                                                                                         \
            printf("  FAIL  %s\n", what);                                                                              \
            fails++;                                                                                                   \
        }                                                                                                              \
    } while (0)

static bool ok(const char *p)
{
    std::string out;
    return hr::safePath("/data", p, out);
}

int main()
{
    puts("paths");
    std::string out;
    CHECK(hr::safePath("/data", "/contacts3", out) && out == "/data/contacts3", "a plain name maps into the folder");
    CHECK(hr::safePath("/data", "/identity/_main.id", out) && out == "/data/identity/_main.id", "one folder deep");
    CHECK(hr::safePath("/data", "/", out) && out == "/data", "\"/\" is the folder itself");
    CHECK(hr::safePath("/data", "", out) && out == "/data", "\"\" is the folder itself (MeshCore's ls)");
    CHECK(hr::safePath("/data", "/bl/", out) && out == "/data/bl", "a trailing slash names a folder");
    CHECK(!ok("/../etc/passwd"), "\"..\" is refused");
    CHECK(!ok("/bl/../../x"), "\"..\" deeper down is refused");
    CHECK(!ok("/./x"), "\".\" is refused");
    CHECK(!ok("contacts3"), "a path without a leading '/' is refused");
    CHECK(!ok("//x"), "an empty part is refused");
    CHECK(!ok("/a b"), "a space is refused");
    CHECK(!ok("/a\nb"), "a newline is refused");
    CHECK(!ok("/a\\b"), "a backslash is refused");
    CHECK(!ok(std::string(250, 'a').insert(0, "/").c_str()), "an over-long path is refused");
    CHECK(!ok(nullptr), "no path is refused");

    puts("files");
    char tmpl[] = "/tmp/hr_unit_XXXXXX";
    const char *dir = mkdtemp(tmpl);
    hr::LinuxFS fs;
    CHECK(dir && chmod(dir, 0700) == 0 && fs.begin(dir), "a private folder is accepted");
    {
        File f = fs.open("/identity/_main.id", "w", true);
        CHECK((bool)f, "a file in a missing folder can be opened to write (the folder is made)");
        const uint8_t key[64] = {1, 2, 3};
        CHECK(f.write(key, sizeof key) == sizeof key, "writes go through");
        CHECK(!fs.exists("/identity/_main.id"), "the file appears only when it's closed (atomic)");
        f.close();
    }
    CHECK(fs.exists("/identity/_main.id"), "after close the file is there");
    struct stat st;
    std::string full = std::string(dir) + "/identity/_main.id";
    CHECK(stat(full.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600, "it is private (0600)");
    {
        File f = fs.open("/identity/_main.id", "r");
        uint8_t b[64] = {0};
        CHECK(f && f.read(b, 64) == 64 && b[0] == 1 && b[2] == 3, "it reads back");
        CHECK(f.size() == 64 && f.available() == 0, "size and available agree");
        CHECK(f.write((const uint8_t *)"x", 1) == 0, "a file opened to read takes no writes");
    }
    {
        File f = fs.open("/prefs.json", "w");
        f.write((const uint8_t *)"new", 3);
        // dropped without close (as on a crash): the destructor still finishes it cleanly
    }
    CHECK(fs.exists("/prefs.json"), "a file is saved when it goes out of scope");
    std::string link = std::string(dir) + "/evil";
    CHECK(symlink("/etc/passwd", link.c_str()) == 0, "(a link planted in the folder)");
    {
        File f = fs.open("/evil", "r");
        CHECK(!f, "a link is never followed for reading");
    }
    {
        File f = fs.open("/", "r");
        int n = 0;
        bool sawLink = false;
        for (File e = f.openNextFile(); e; e = f.openNextFile()) {
            n++;
            if (!strcmp(e.name(), "evil"))
                sawLink = true;
        }
        CHECK(n == 2 && !sawLink, "listing shows the folder's files and folders, never links");
    }
    CHECK(!fs.remove("/"), "the folder itself can't be removed");
    {
        File f = fs.open("/", "w");
        CHECK(!f, "the folder itself can't be opened to write (nothing is made outside it)");
    }
    CHECK(fs.format() && !fs.exists("/identity/_main.id") && !fs.exists("/prefs.json"), "format() clears what was stored");
    hr::LinuxFS open;
    std::string od = std::string(dir) + "/open";
    mkdir(od.c_str(), 0755);
    chmod(od.c_str(), 0755);
    CHECK(!open.begin(od), "a folder others can read is refused");

    puts("companion link framing");
    {
        hr::TcpInterface t;
        const uint8_t a[] = {'<', 2, 0, 1, 2, '<', 1, 0};
        CHECK(t.feed(a, sizeof a) && t.frames().size() == 1 && t.frames().front().size() == 2, "a whole frame comes out");
        const uint8_t b[] = {9};
        CHECK(t.feed(b, 1) && t.frames().size() == 2 && t.frames().back()[0] == 9, "a frame split across reads joins up");
        t.frames().clear();
        std::string big = std::string("<") + char(0xff) + char(0x00) + std::string(255, 'x') + "<" + char(1) + char(0) + "z";
        CHECK(t.feed((const uint8_t *)big.data(), big.size()) && t.frames().size() == 1 && t.frames().front()[0] == 'z',
              "an over-long frame is skipped and the next one still parses");
        const uint8_t bad[] = {'>', 1, 0, 0};
        CHECK(!t.feed(bad, sizeof bad), "a stream that starts wrong drops the client");
        hr::TcpInterface u;
        std::string flood;
        for (int i = 0; i < 100; i++)
            flood += std::string("<") + char(1) + char(0) + "a";
        CHECK(!u.feed((const uint8_t *)flood.data(), flood.size()), "a flood of tiny frames in one read drops the client");
        const uint8_t frame[3] = {1, 2, 3};
        CHECK(u.writeFrame(frame, 3) == 0, "nothing is queued with no client connected");
    }

    puts("simulation packets");
    {
        const uint8_t p[] = {1, 2, 3, 4};
        auto d = hr::SimRadio::encode(910525, 62500, 7, p, 4);
        uint32_t fk, bh;
        uint8_t sf;
        const uint8_t *q;
        int len;
        CHECK(hr::SimRadio::decode(d.data(), d.size(), fk, bh, sf, q, len) && fk == 910525 && bh == 62500 && sf == 7 &&
                  len == 4 && !memcmp(q, p, 4),
              "a packet round-trips");
        d.push_back(0);
        CHECK(!hr::SimRadio::decode(d.data(), d.size(), fk, bh, sf, q, len), "a length that doesn't match is refused");
        CHECK(hr::SimRadio::encode(1, 1, 7, p, 0).empty() && hr::SimRadio::encode(1, 1, 7, p, 256).empty(),
              "empty or over-long packets aren't sent");
    }
    printf("\n%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
    if (dir) {
        std::string cmd = std::string("rm -rf '") + dir + "'";
        if (system(cmd.c_str()) != 0) {
        }
    }
    return fails ? 1 : 0;
}
