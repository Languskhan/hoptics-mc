// Hoptics: deciding when a battery is too flat to keep going. Kept free of the Arduino core so the PC tests run the
// same code (harness/parse). A single Li-ion cell taken far below its empty point loses life, and a node that fades
// out mid-packet is worse than one that stops cleanly, so the node warns and then powers down.
//
// Two readings decide nothing. Transmitting at 22 dBm sags the cell for a moment, and a board on USB with no battery
// reads whatever the floating pin feels like, so a careless rule would switch off a board sitting on a desk. Hence:
//   - a reading outside what a working cell could read is not a cell at all, and is ignored
//   - nothing happens until the readings have stayed low for minutes on end
//   - and only for a cell this node has already seen healthy, so a board that has never read above the low mark
//     (no battery on the pin) is left alone
// MIT licence.
#pragma once
#include <stdint.h>

namespace hxbatt
{
enum class Act : uint8_t { None, Warn, Shutdown };

// below this nothing could be running the board, so the reading is not a battery
constexpr uint16_t NO_CELL_MV = 2600;
// above a full cell: being charged, or fed from USB
constexpr uint16_t CHARGING_MV = 4350;
// more than a cell reads on any board: the T-Deck's pin has the USB supply on it (4.7 V and up) while it is plugged in
constexpr uint16_t USB_MV = 4500;
// what a cell reads at the end of a charge, and how far a board's own reading may be from it before it can't be the
// board's measuring that is off: that cell isn't full, or isn't there
constexpr uint16_t FULL_MV = 4180;
constexpr float MAX_OFF = .12f, MAX_HIGH = .08f; // (reading high: less, as 4.7 V is the T-Deck's USB supply)

// The battery is full and the board reads mv with the multiplier mult: the multiplier that makes it read full. 0: too far
// from the board's own one (normal) to be believed
inline float calibrated(float normal, float mult, uint16_t mv)
{
    if (!(normal > 0) || !(mult > 0) || mv <= NO_CELL_MV)
        return 0;
    const float m = mult * FULL_MV / mv, k = m / normal;
    return k >= 1 - MAX_HIGH && k <= 1 + MAX_OFF ? m : 0;
}

struct Watch {
    uint16_t emptyMv;    // power down below this
    uint16_t lowMv;      // warn below this, while there is still time to plug in
    uint8_t needed;      // readings in a row before either happens
    uint8_t lowRuns = 0, emptyRuns = 0;
    bool warned = false; // warned once, until the cell comes back up
    bool healthy = false;

    Watch(uint16_t empty_mv, uint16_t low_mv, uint8_t needed_) : emptyMv(empty_mv), lowMv(low_mv), needed(needed_) {}

    // one reading; the answer is what to do about it. Warn comes once per drain, Shutdown every time once it is due
    Act feed(uint16_t mv)
    {
        if (mv <= NO_CELL_MV || mv >= CHARGING_MV) { // nothing to protect, or it is being fed
            lowRuns = emptyRuns = 0;
            warned = false;
            return Act::None;
        }
        if (mv >= lowMv) { // a cell with charge in it: this is one worth watching down
            healthy = true;
            lowRuns = emptyRuns = 0;
            warned = false;
            return Act::None;
        }
        if (!healthy) // never seen above the low mark: more likely no battery than a flat one, so leave it be
            return Act::None;
        if (lowRuns < needed)
            lowRuns++;
        if (mv < emptyMv) {
            if (emptyRuns < needed)
                emptyRuns++;
        } else
            emptyRuns = 0;
        if (emptyRuns >= needed)
            return Act::Shutdown;
        if (lowRuns >= needed && !warned) {
            warned = true;
            return Act::Warn;
        }
        return Act::None;
    }
};
} // namespace hxbatt
