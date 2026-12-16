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
void tv(const std::string &in, const std::string &want)
{
    const std::string got = hz::ins::tvText(in.c_str(), &lv_font_montserrat_14);
    if (got != want) {
        printf("tvText [%s] -> [%s], want [%s]\n", in.c_str(), got.c_str(), want.c_str());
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

    // look-alikes: the names and messages the SMF mesh actually sends
    font("\xC6\x9D\xF0\x9D\x92\x9B\xF0\x9D\x9F\x9E\xE1\xB4\x8B \xC2\xB7 \xF0\x9F\xAA\xB6", "Nz6K \xE2\x80\xA2"); // "Ɲ𝒛𝟞ᴋ · 🪶"
    font("tribbie \xC2\xB7 \xE2\x88\x9E", "tribbie \xE2\x80\xA2 inf");
    font("Jos\xC3\xA9 \xC5\x81\xC3\xB3" "d\xC5\xBA \xC3\x86", "Jose Lodz A");
    font("\xEF\xBC\xA8\xEF\xBD\x89 \xE2\x93\x97\xE2\x93\x98 \xF0\x9F\x85\xB0\xF0\x9F\x84\xB1", "Hi hi AB");
    font("\xC4\xB2\xC4\xB3", "Ii"); // the IJ ligatures: their first letter
    font("a\xE2\x80\x8B" "b", "ab"); // a zero-width space: no look-alike, left out
    font("x\xC2\xA0\xC2\xA0y", "x y");
    // tvText: screen text keeps its spaces and newlines; curly quotes, dashes and "..." become ASCII
    tv("Guess I\xE2\x80\x99m not heard", "Guess I'm not heard");
    tv("these \xE2\x80\x9Cneutered\xE2\x80\x9D boards\xE2\x80\xA6", "these \"neutered\" boards...");
    tv("a \xE2\x80\x94 b  c\nd", "a - b  c\nd");
    tv("CPU 46\xC2\xB0" "C", "CPU 46\xC2\xB0" "C");
    tv("plain ASCII  stays", "plain ASCII  stays");
    tv("\xEF\x80\x8C ok", "\xEF\x80\x8C ok"); // an LVGL symbol the font has
    tv("bad \xE2\x82", "bad ");
    tv("", "");
    if (hz::ins::tvText(nullptr, &lv_font_montserrat_14) != "" || hz::ins::tvText("\xC3\xA9", nullptr) != "\xC3\xA9") {
        printf("tvText with no text or no font\n");
        fails++;
    }
    // every math letter and digit folds to its plain one (the 13 alphabets, the 5 digit sets)
    for (uint32_t cp = 0x1D400; cp <= 0x1D7FF; cp++) {
        const bool letter = cp <= 0x1D6A3, digit = cp >= 0x1D7CE;
        if (!letter && !digit)
            continue;
        const char u8[5] = {(char)(0xF0 | (cp >> 18)), (char)(0x80 | ((cp >> 12) & 0x3F)), (char)(0x80 | ((cp >> 6) & 0x3F)),
                            (char)(0x80 | (cp & 0x3F)), 0};
        const uint32_t k = letter ? (cp - 0x1D400) % 52 : (cp - 0x1D7CE) % 10;
        const char want[2] = {letter ? (char)(k < 26 ? 'A' + k : 'a' + k - 26) : (char)('0' + k), 0};
        const std::string got = hz::ins::fontSafe(u8, &lv_font_montserrat_14);
        if (got != want) {
            printf("U+%05X -> [%s], want [%s]\n", (unsigned)cp, got.c_str(), want);
            fails++;
            break;
        }
    }

    printf(fails ? "%d FAILED\n" : "screenName ok\n", fails);
    return fails ? 1 : 0;
}
