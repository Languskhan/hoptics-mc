// Hoptics Zero: ESC held for 3 seconds closes Hoptics, as it closes any app on the Zero's home screen (which can't see the
// key itself while Hoptics has the keyboard). A tap is still "back". MIT licence, see LICENSE.
#pragma once
#include <cstdint>

namespace hz
{
class EscHold
{
  public:
    static constexpr uint32_t kHintMs = 1000, kCloseMs = 3000;
    void down(uint32_t ms) // the press, and the key's own repeats
    {
        if (!on)
            on = true, hinted = false, at = ms;
    }
    void up() { on = false; } // let go, another key pressed, or its keyboard gone
    bool hint(uint32_t ms) // once, while there's still time to let go
    {
        if (!on || hinted || (int32_t)(ms - at) < (int32_t)kHintMs)
            return false;
        return hinted = true;
    }
    bool close(uint32_t ms) const { return on && (int32_t)(ms - at) >= (int32_t)kCloseMs; }

  private:
    bool on = false, hinted = false;
    uint32_t at = 0;
};
} // namespace hz
