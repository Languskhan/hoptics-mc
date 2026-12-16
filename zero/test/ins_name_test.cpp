// Hoptics Zero: the Insights charts' name cleaners against hostile names. screenName keeps well-formed UTF-8 only
// (control characters dropped, broken sequences shown as '?', cut on a whole character); fontSafe leaves out what the
// font can't draw.
#include "zero_insights.h"
#include <cstdio>
#include <string>

namespace
{
int fails = 0;

void name(const std::string &in, size_t cap, const std::string &want)
{
    const std::string got = hz::ins::screenName(in, cap);
    if (got != want) {
        printf("screenName [%s] cap %zu -> [%s], want [%s]\n", in.c_str(), cap, got.c_str(), want.c_str());
        fails++;
    }
}

void font(const std::string &in, const std::string &want)
{
    // Montserrat 14 (the build's default font) has Latin and the degree sign, no emoji
    const std::string got = hz::ins::fontSafe(in, &lv_font_montserrat_14);
    if (got != want) {
        printf("fontSafe [%s] -> [%s], want [%s]\n", in.c_str(), got.c_str(), want.c_str());
        fails++;
    }
}
} // namespace

int main()
{
    lv_init();

    // screenName: plain names pass, control characters go, emoji stay
    name("Auburn W6EK", 64, "Auburn W6EK");
    name("a\x07" "b\r\nc", 64, "abc");
    name("\xF0\x9F\x93\xBB radio", 64, "\xF0\x9F\x93\xBB radio");
    name(std::string("a\0b", 3), 64, "ab");
    name("\xC2\x85z", 64, "z"); // a C1 control (NEL)
    // broken UTF-8 becomes '?' a byte: cut short, overlong, a surrogate, past U+10FFFF
    name("\xF0\x9F", 64, "??");
    name("\xC0\x80x", 64, "??x");
    name("\xED\xA0\x80", 64, "???");
    name("\xF4\x90\x80\x80", 64, "????");
    // the cap: "..." when there's room for it, never a split character, never past the cap
    name(std::string(10000, 'A'), 10, "AAAAAAA...");
    name("\xE2\x82\xAC\xE2\x82\xAC\xE2\x82\xAC\xE2\x82\xAC", 8, "\xE2\x82\xAC...");
    name("abcdef", 3, "abc");
    name("ab\xE2\x82\xAC", 3, "ab");
    name("abcdef", 0, "");
    name("", 5, "");

    // fontSafe: what the font lacks goes, spaces are tidied, stray bytes dropped, the real degree sign kept
    font("\xF0\x9F\x93\x9F BD6E sacmesh", "BD6E sacmesh");
    font("Auburn W6EK", "Auburn W6EK");
    font("\xF0\x9F\x93\x9F", "");
    font("a \xE2\x9A\xA1 b", "a b");
    font("  x   y  ", "x y");
    font("\xB0" "C \xC2\xB0" "C", "C \xC2\xB0" "C");
    font("ab\xE2\x82", "ab");
    font("\xF8\x80z", "z");
    font("", "");
    if (hz::ins::fontSafe("x", nullptr) != "x") {
        printf("fontSafe with no font changed the name\n");
        fails++;
    }

    printf(fails ? "%d FAILED\n" : "screenName ok\n", fails);
    return fails ? 1 : 0;
}
