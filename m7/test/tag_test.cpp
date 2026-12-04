// g++ -std=c++17 -fsanitize=address,undefined -I../src tag_test.cpp && ./a.out
#include "HopticsTag.h"
#include <cstdio>
#include <string>
static int fails = 0, n = 0;
#define OK(c) do { n++; if (!(c)) { fails++; printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)
static bool scan(const std::string& s, const char* own, size_t piece) {
  hx::BoardTagScan t;
  for (size_t i = 0; i < s.size(); i += piece) t.feed((const uint8_t*)s.data() + i, std::min(piece, s.size() - i), own);
  return t.ok();
}
int main() {
  const std::string bin("\xE9\x00junk", 6);
  for (size_t p : {1, 2, 3, 7, 4096}) {
    OK(scan(bin + "HXBOARD:rc32;" + bin, "rc32", p));
    OK(!scan(bin + "HXBOARD:m7;" + bin, "rc32", p));
    OK(!scan(bin + bin, "rc32", p));                                         // no tag: refused
    OK(!scan(bin + "HXBOARD:rc32;HXBOARD:m7;", "rc32", p));                  // two boards: refused
    OK(scan(bin + std::string("HXBOARD:\0", 9) + "HXBOARD:rc32;", "rc32", p)); // the scanner's own needle string
    OK(!scan("HXBOARD:rc3", "rc32", p));                                     // cut short
    OK(!scan("HXBOARD:rc32x;", "rc32", p));
    OK(!scan("HXBOARD:RC32;", "rc32", p));                                   // ids are lower case
    OK(!scan("HXBOARD:;", "rc32", p));
    OK(scan("HHXBOARD:rc32;", "rc32", p));                                   // a false start
    OK(!scan("HXBOARD:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa;", "rc32", p)); // too long
    OK(scan("HXBOARD:m7;", "m7", p));
  }
  printf("%d checks, %d failed\n", n, fails);
  return fails != 0;
}
