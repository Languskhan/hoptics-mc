// Hoptics Zero: small text parsers with no screen code, so they can be fuzzed on their own: meshcore:// QR links,
// lines from the alerts helper, hex and %-escapes. Every input here is hostile. MIT licence, see LICENSE.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace hz
{
int hexv(char c);
bool fromHex(const std::string &h, uint8_t *out, size_t n); // exactly 2n hex digits
std::string urlDecode(const std::string &s);                 // at most 64 bytes out
std::string urlEncode(const char *s);
std::string clean(const std::string &s, size_t max); // printable, at most max bytes (max <= 255)
// meshcore://contact/add?name=..&public_key=..&type=N or meshcore://channel/add?name=..&secret=..
bool parseMeshcoreUri(const std::string &uri, std::string &kind, std::string &name, std::string &hex, int &type);
// "ALERT<TAB>id<TAB>text" from alerts.py
bool alertLine(const std::string &line, std::string &id, std::string &text);
// a root helper's one-word request (the updater's "check", the TV switch's "desktop"): written to a file in our own
// folder, never through a link. false: not written
bool writeRequest(const std::string &path, const char *word);
// the TV switch's choice (/run/hoptics-tv/owner, written by the root helper): true only for exactly "desktop", with
// or without a newline. Missing, a link, or anything else: false (Hoptics has the TV)
bool tvDesktop(const char *path);
// the TV switch handed the TV to Hoptics (ctrl+D): it opens the TV even if its settings have no --hdmi
bool tvHoptics(const char *path);
} // namespace hz
