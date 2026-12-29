// Hoptics-MC: another try for a card operation that failed, kept free of the Arduino core so the PC test runs the same
// code (harness/card). MIT licence.
#pragma once
#include <stdint.h>

namespace hxsd
{
constexpr int TRIES = 5;
constexpr uint32_t RETRY_MS = 400; // no new try after this long: a card that was pulled out times out slowly every time

// runs op until it returns true, with settle() before each new try. Which try worked (1 the first), 0 when none did
template <class Op, class Settle, class Clock> int tryAgain(Op op, Settle settle, Clock ms)
{
    const uint32_t t0 = ms();
    for (int i = 1; i <= TRIES; i++) {
        if (op())
            return i;
        if (ms() - t0 >= RETRY_MS)
            break;
        if (i < TRIES)
            settle();
    }
    return 0;
}
} // namespace hxsd
