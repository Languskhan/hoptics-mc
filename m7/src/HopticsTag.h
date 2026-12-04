// Hoptics: the board a firmware image is for. Every Hoptics build carries "HXBOARD:<id>;" (hxBoardTag), and an
// image is only taken by the dashboard when the id is this board's own: an M7 image can't land on an RC32, nor the
// other way round. The scan runs over the upload as it streams in, a byte at a time, so a tag split across two
// pieces is still found. MIT licence.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace hx {
struct BoardTagScan {
  enum : uint8_t { kMaxId = 15 };
  uint8_t matched = 0;     // bytes of "HXBOARD:" matched so far
  bool inId = false;       // reading an id, up to its ';'
  char id[kMaxId + 1] = {};
  uint8_t idLen = 0;
  bool mine = false;       // a complete tag naming this board was seen
  bool other = false;      // a complete tag naming another board was seen

  void feed(const uint8_t* d, size_t n, const char* own) {
    static const char kNeedle[] = "HXBOARD:";
    for (size_t i = 0; i < n; i++) {
      const char c = (char)d[i];
      if (inId) {
        if (c == ';' && idLen) {
          id[idLen] = 0;
          (strcmp(id, own) == 0 ? mine : other) = true;
          inId = false;
        } else if (idLen < kMaxId && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) {
          id[idLen++] = c;
          continue;
        } else {
          inId = false;  // not a tag after all (the scanner's own "HXBOARD:" string ends in a NUL)
        }
      }
      if (c == kNeedle[matched]) {
        if (++matched == sizeof(kNeedle) - 1) { inId = true; idLen = 0; matched = 0; }
      } else {
        matched = (c == kNeedle[0]) ? 1 : 0;
      }
    }
  }
  // the image is for this board: its own tag and no other
  bool ok() const { return mine && !other; }
};
}  // namespace hx
