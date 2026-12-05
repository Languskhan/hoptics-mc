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
} // namespace hz
