// Check for updates' strict readers (hoptics/net/hx_update): the website's update list and the addresses the node may
// download from, including what a hostile or broken server could send. Run: bash harness/update/run.sh (ASan/UBSan)
#include "hx_update.h"
#include <cstdio>
#include <cstring>
#include <string>

static int n = 0;
#define OK(c)                                                                                                              \
    do {                                                                                                                   \
        if (!(c)) {                                                                                                        \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c);                                                           \
            return 1;                                                                                                      \
        }                                                                                                                  \
        n++;                                                                                                               \
    } while (0)

static const char *SHA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
static std::string good(const char *extra = "")
{
    return std::string("hoptics-update 1\ndevice=mc-lilygo-t-deck-plus\nrole=companion\nversion=0.3.0-beta\nsize=1834512\nsha256=") +
           SHA + "\nurl=https://raw.githubusercontent.com/Languskhan/hoptics-mc/0123abc/x/hoptics-mc-a-0.3.0-beta.update.bin\n" + extra;
}
static bool parse(const std::string &t, hxupd::Manifest &m)
{
    const char *err = nullptr;
    // an exact-size heap copy with no NUL after it: the parser must not read past len
    char *b = new char[t.size() ? t.size() : 1];
    memcpy(b, t.data(), t.size());
    const bool ok = hxupd::parseManifest(b, t.size(), m, err);
    delete[] b;
    if (!ok && !err)
        return fprintf(stderr, "no reason given\n"), true; // makes the test fail where it expects false
    return ok;
}
static bool rep(std::string &s, const char *a, const char *b)
{
    const size_t i = s.find(a);
    if (i == std::string::npos)
        return false;
    s.replace(i, strlen(a), b);
    return true;
}

int main()
{
    hxupd::Manifest m;
    OK(parse(good(), m));
    OK(!strcmp(m.device, "mc-lilygo-t-deck-plus") && !strcmp(m.role, "companion") && !strcmp(m.version, "0.3.0-beta"));
    OK(m.size == 1834512 && m.sha[0] == 0x01 && m.sha[31] == 0xef);
    OK(parse(good("future_key=anything at all\n"), m)); // later keys are skipped
    std::string crlf = good();
    while (rep(crlf, "\n", "\r\x01")) {
    }
    while (rep(crlf, "\r\x01", "\r\n")) {
    }
    OK(parse(crlf, m)); // Windows line ends
    std::string t;
    t = good();
    t.pop_back();
    OK(parse(t, m)); // no newline at the end
    // refused
    OK(!parse("", m));
    OK(!parse("hoptics-update 2\n", m));
    OK(!parse("hoptics-update 1", m));
    OK(!parse(good("device=mc-elecrow-thinknode-m9\n"), m));      // twice
    t = good(); rep(t, "role=companion\n", ""); OK(!parse(t, m));   // missing
    t = good(); rep(t, "size=1834512", "size=99999999"); OK(!parse(t, m)); // too big
    t = good(); rep(t, "size=1834512", "size=100"); OK(!parse(t, m));      // too small
    t = good(); rep(t, "size=1834512", "size=-1"); OK(!parse(t, m));
    t = good(); rep(t, "size=1834512", "size=123456789"); OK(!parse(t, m)); // 9 digits
    t = good(); rep(t, "size=1834512", "size="); OK(!parse(t, m));
    t = good(); rep(t, "sha256=0", "sha256=g"); OK(!parse(t, m));
    t = good(); rep(t, "sha256=0", "sha256=00"); OK(!parse(t, m)); // 65 digits
    t = good(); rep(t, "sha256=0123456789abcdef", "sha256=0123456789ABCDEF"); OK(!parse(t, m)); // lower case only
    t = good(); rep(t, "version=0.3.0-beta", "version=\"><script>"); OK(!parse(t, m));
    t = good(); rep(t, "version=0.3.0-beta", "version=0123456789012345678901234567890123"); OK(!parse(t, m));
    t = good(); rep(t, "device=mc-", "device=MC_"); OK(!parse(t, m));
    t = good(); rep(t, "companion", "comp\x7fion"); OK(!parse(t, m));
    t = good(); rep(t, "companion", "comp\xc3\xa9"); OK(!parse(t, m));
    t = good(); t.insert(17, std::string("\0", 1)); OK(!parse(t, m)); // a NUL
    OK(!parse(good("Weird Key=1\n"), m));
    OK(!parse(good("no equals sign\n"), m));
    OK(!parse(good(std::string(2100, 'a').c_str()), m)); // over 2 KB
    t = good(); rep(t, "https://raw.githubusercontent.com/Languskhan/hoptics-mc/", "https://raw.githubusercontent.com/evil/hoptics-mc/"); OK(!parse(t, m));
    t = good(); rep(t, "https://", "http://"); OK(!parse(t, m));
    t = good(); rep(t, "/x/", ("/" + std::string(180, 'a') + "/").c_str()); OK(parse(t, m)); // long pinned paths fit
    t = good(); rep(t, "/x/", ("/" + std::string(330, 'a') + "/").c_str()); OK(!parse(t, m)); // too long

    // addresses
    char h[64], p[200];
    OK(hxupd::urlAllowed("https://languskhan.github.io/hoptics-mt/update/beta/x/y.txt", h, sizeof(h), p, sizeof(p)));
    OK(!strcmp(h, "languskhan.github.io") && !strcmp(p, "/hoptics-mt/update/beta/x/y.txt"));
    OK(hxupd::urlAllowed("https://raw.githubusercontent.com/Languskhan/hoptics-mt/abc/f.bin", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://languskhan.github.io/other/f.bin", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://languskhan.github.io.evil.com/hoptics-mt/f", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://evil.com@languskhan.github.io/hoptics-mt/f", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://languskhan.github.io:444/hoptics-mt/f", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://languskhan.github.io/hoptics-mt/../x", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://languskhan.github.io/hoptics-mt/%2e%2e/x", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://languskhan.github.io/hoptics-mt/f?x=1", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://languskhan.github.io/hoptics-mt/f#x", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://LANGUSKHAN.github.io/hoptics-mt/f", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://raw.githubusercontent.com/Languskhan/other/f", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://languskhan.github.io", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("", h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed(nullptr, h, sizeof(h), p, sizeof(p)));
    OK(!hxupd::urlAllowed("https://languskhan.github.io/hoptics-mt/f", h, 5, p, sizeof(p))); // doesn't fit
    OK(!hxupd::urlAllowed("https://languskhan.github.io/hoptics-mt/abcdef", h, sizeof(h), p, 10));
    OK(hxupd::channelOk("beta") && hxupd::channelOk("stable") && hxupd::channelOk("testing"));
    OK(!hxupd::channelOk("Beta") && !hxupd::channelOk("") && !hxupd::channelOk(nullptr) && !hxupd::channelOk("beta/../x"));
    printf("PASS (%d checks)\n", n);
    return 0;
}
