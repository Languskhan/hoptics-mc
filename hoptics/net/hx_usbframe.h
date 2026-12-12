// Hoptics-MC Lite, USB companion builds: one USB port carries two things, kept apart here.
//   - MeshCore app frames: '<', length (2 bytes, little end first), then that many bytes (MeshCore's own framing)
//   - our setup lines: "hx ssid MyNet" and the rest (hx_litecmd.h), typed in a terminal or sent by the Download page
// A frame always starts with '<' and a setup line always starts with "hx", so neither can be taken for the other.
//
// Written to never get stuck, whatever arrives (MeshCore's own reader waits for every byte a length promises, so one
// bad length, from noise or a half-sent frame after a cable pull, can swallow the app's next frames for good):
//   - a length of 0 or over MAX_IN is not a frame: back to waiting for '<' at once
//   - a frame over the companion's limit (but under MAX_IN) is read to its end and dropped whole, never cut short
//   - a frame or line that stops arriving part way is dropped after GAP_MS of silence, so the next one starts clean.
//     The silence is measured only while nothing is waiting to be read: a busy main loop is never taken for a gap
// Kept free of the Arduino core so the PC tests and the fuzzer run this same code (harness/parse, harness/fuzz).
// MIT licence.
#pragma once
#include "hx_litecmd.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace hxusbframe
{
constexpr size_t FRAME_MAX = 176;  // MeshCore's MAX_FRAME_SIZE (BaseSerialInterface.h); a bigger frame is dropped
constexpr size_t MAX_IN = 1024;    // any length past this is noise, not a frame
constexpr uint32_t GAP_MS = 250;   // silence part way through a frame or a line: drop it

enum class Got : uint8_t { NOTHING, FRAME, LINE };

struct Split {
    enum State : uint8_t { IDLE, LEN1, LEN2, BODY, LINE_H, LINE };
    State st = IDLE;
    uint16_t len = 0, have = 0;
    uint8_t frame[FRAME_MAX] = {};
    hxlitecmd::Line line;      // a finished line stays here until taken (takeLine)
    bool lineReady = false;
    uint32_t lastMs = 0;       // when the last byte of the frame or line in progress was read
    uint32_t dropped = 0;      // frames or lines given up on (for the log)

    void reset()
    {
        if (st == LINE_H || st == LINE)
            line.clear(); // a half-typed password goes too
        st = IDLE;
        len = have = 0;
    }

    // call when nothing is waiting to be read: drops a frame or line that stopped arriving
    void idle(uint32_t ms)
    {
        if (st != IDLE && ms - lastMs > GAP_MS) {
            dropped++;
            reset();
        }
    }

    // one byte. FRAME: frame[0..frameLen()) holds a whole frame. LINE: a setup line is waiting (takeLine)
    Got feed(uint8_t c, uint32_t ms)
    {
        lastMs = ms;
        switch (st) {
        case IDLE:
            if (c == '<')
                st = LEN1;
            else if (c == 'h' && !lineReady) { // a line already waiting: this one would only overwrite it
                line.clear();
                line.feed('h');
                st = LINE_H;
            }
            return Got::NOTHING; // anything else between frames is ignored, as MeshCore's reader does
        case LEN1:
            len = c;
            st = LEN2;
            return Got::NOTHING;
        case LEN2:
            len |= (uint16_t)(c << 8);
            have = 0;
            if (len == 0 || len > MAX_IN) {
                dropped++;
                st = IDLE;
            } else
                st = BODY;
            return Got::NOTHING;
        case BODY:
            if (have < FRAME_MAX)
                frame[have] = c;
            have++;
            if (have < len)
                return Got::NOTHING;
            st = IDLE;
            if (len > FRAME_MAX) { // too big for the companion: dropped whole, never handed on cut short
                dropped++;
                return Got::NOTHING;
            }
            return Got::FRAME;
        case LINE_H: // "h" so far: an 'x' makes it ours, anything else wasn't a setup line
            if (c == 'x') {
                line.feed('x');
                st = LINE;
                return Got::NOTHING;
            }
            line.clear();
            st = IDLE;
            return feed(c, ms); // this byte may begin a frame
        case LINE:
            if (c != '\r' && c != '\n' && (c < 0x20 || c == 0x7f)) { // no control bytes in a line: it wasn't typed
                dropped++;
                reset();
                return Got::NOTHING;
            }
            if (line.feed((char)c)) {
                st = IDLE;
                lineReady = true;
                return Got::LINE;
            }
            if (c == '\r' || c == '\n') // an empty or too-long line ends here, unused
                st = IDLE;
            return Got::NOTHING;
        }
        reset();
        return Got::NOTHING;
    }

    size_t frameLen() const { return len <= FRAME_MAX ? len : 0; }

    // the waiting line, copied out and wiped here (it may hold a Wi-Fi password). False: none waiting
    bool takeLine(char *out, size_t cap)
    {
        if (!lineReady || !out || !cap)
            return false;
        const size_t n = strnlen(line.buf, sizeof(line.buf));
        const size_t k = n < cap - 1 ? n : cap - 1;
        memcpy(out, line.buf, k);
        out[k] = 0;
        line.clear();
        lineReady = false;
        return true;
    }
};
} // namespace hxusbframe
