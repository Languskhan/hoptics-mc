// QR links and alert lines: good ones read, everything odd refused, nothing read out of bounds. MIT licence.
#include "zero_text.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
using namespace hz;
int main() {
    int fails = 0;
    std::string k, n, h, id, t;
    int ty;
    fails += !parseMeshcoreUri("meshcore://contact/add?name=Example+Contact&public_key=9cd8fcf22a47333b591d96a2b848b73f457b1bb1a3ea2453a885f9e5787765b1&type=1", k, n, h, ty) || k != "contact" || n != "Example Contact" || ty != 1;
    fails += !parseMeshcoreUri("meshcore://channel/add?name=Public&secret=8b3387e9c5cdea6ac9e5edbaa115cd72\n", k, n, h, ty) || k != "channel" || n != "Public";
    const char *bad[] = {"", "meshcore://", "http://x", "meshcore://contact/add?name=A&public_key=zz&type=1",
        "meshcore://contact/add?name=A&public_key=9cd8fcf22a47333b591d96a2b848b73f457b1bb1a3ea2453a885f9e5787765b1&type=9",
        "meshcore://contact/add?public_key=9cd8fcf22a47333b591d96a2b848b73f457b1bb1a3ea2453a885f9e5787765b1",
        "meshcore://channel/add?name=X&secret=8b3387e9c5cdea6ac9e5edbaa115cd7", "meshcore://channel/add?name=%0A%01&secret=8b3387e9c5cdea6ac9e5edbaa115cd72"};
    for (const char *b : bad) fails += parseMeshcoreUri(b, k, n, h, ty);
    fails += !alertLine("ALERT\turn:oid:1\tWX Wind Advisory until Fri 18:00 - Sacramento", id, t) || id != "urn:oid:1";
    fails += alertLine("source failed: timeout", id, t) + alertLine("ALERT\t\tx", id, t) + alertLine("ALERT\tid", id, t);
    std::mt19937 rng(11);
    const char al[] = "meshcore://contact/add?name=&public_key=type=secret%+0123456789abcdefALERT\t\n";
    for (int i = 0; i < 200000; i++) {
        std::string s; size_t len = rng() % 300;
        for (size_t j = 0; j < len; j++) s += al[rng() % (sizeof(al) - 1)];
        parseMeshcoreUri(s, k, n, h, ty); alertLine(s, id, t);
        if (n.size() > 31 || t.size() > 130) fails++;
    }
    // the TV switch's choice: exactly "desktop" (a newline allowed) gives the TV to the desktop; anything else, a link,
    // a folder, a pipe with nobody writing (no hang), or no file at all leaves it with Hoptics
    {
        char tmpl[] = "/tmp/hz_tv_XXXXXX";
        const std::string d = mkdtemp(tmpl) ? tmpl : "";
        fails += d.empty();
        auto put = [&](const char *name, const void *p, size_t n) {
            const std::string f = d + "/" + name;
            FILE *o = fopen(f.c_str(), "wb");
            if (o) { fwrite(p, 1, n, o); fclose(o); }
            return f;
        };
        fails += !tvDesktop(put("a", "desktop", 7).c_str()) || !tvDesktop(put("b", "desktop\n", 8).c_str());
        const char *no[] = {"", "deskto", "desktopx", "Desktop", "desktop\n\n", " desktop", "hoptics\n", "desktop\r\n",
                            "desktop\n........"};
        int k = 0;
        for (const char *s : no) {
            const std::string name = "n" + std::to_string(k++);
            fails += tvDesktop(put(name.c_str(), s, strlen(s)).c_str());
        }
        fails += tvDesktop(put("z", "desktop\0", 8).c_str());
        fails += tvDesktop((d + "/missing").c_str());
        fails += symlink((d + "/a").c_str(), (d + "/link").c_str()) != 0 || tvDesktop((d + "/link").c_str());
        fails += mkdir((d + "/dir").c_str(), 0700) != 0 || tvDesktop((d + "/dir").c_str());
        fails += mkfifo((d + "/fifo").c_str(), 0600) != 0 || tvDesktop((d + "/fifo").c_str());
        // the other word: the TV handed to Hoptics (it then opens the TV without --hdmi), as strictly read
        fails += !tvHoptics(put("h1", "hoptics", 7).c_str()) || !tvHoptics(put("h2", "hoptics\n", 8).c_str());
        const char *noH[] = {"", "hoptic", "hopticsx", "Hoptics", "hoptics\n\n", " hoptics", "desktop\n", "hoptics\r\n",
                             "hoptics\n........"};
        for (const char *s : noH) {
            const std::string name = "nh" + std::to_string(k++);
            fails += tvHoptics(put(name.c_str(), s, strlen(s)).c_str());
        }
        fails += tvHoptics(put("zh", "hoptics\0", 8).c_str()) || tvDesktop((d + "/h1").c_str());
        fails += symlink((d + "/h1").c_str(), (d + "/hlink").c_str()) != 0 || tvHoptics((d + "/hlink").c_str());
        fails += tvHoptics((d + "/dir").c_str()) || tvHoptics((d + "/fifo").c_str()) || tvHoptics((d + "/missing").c_str());

        // a request for a root helper: the word exactly, replacing what was there, never through a link
        char got[32] = {};
        auto read1 = [&](const std::string &f) {
            memset(got, 0, sizeof(got));
            FILE *i = fopen(f.c_str(), "rb");
            if (i) { if (fread(got, 1, sizeof(got) - 1, i) == 0) got[0] = 0; fclose(i); }
            return std::string(got);
        };
        put("req", "a much longer word than before", 30);
        fails += !writeRequest(d + "/req", "desktop") || read1(d + "/req") != "desktop";
        struct stat st{};
        fails += stat((d + "/new").c_str(), &st) == 0 || !writeRequest(d + "/new", "hoptics") ||
                 stat((d + "/new").c_str(), &st) != 0 || (st.st_mode & 0777) != 0600;
        put("target", "untouched", 9);
        fails += symlink((d + "/target").c_str(), (d + "/reqlink").c_str()) != 0 || writeRequest(d + "/reqlink", "desktop") ||
                 read1(d + "/target") != "untouched";
        fails += writeRequest(d + "/no-such-folder/req", "desktop");
        if (!d.empty())
            fails += system(("rm -rf '" + d + "'").c_str()) != 0;
    }
    printf(fails ? "%d FAILED\n" : "tools tests: ok\n", fails);
    return fails;
}
