// Hoptics-MC USB companion (HOPTICS_USB): one USB cable carries both the MeshCore app's frames and the "hx" setup
// lines from the Hoptics Download and Testers pages. MIT licence.
//
// The app interface (MeshCore's ArduinoSerialInterface) reads tap() instead of Serial. tap() passes on every byte of
// an app frame ('<', two length bytes, then that many bytes) exactly as it came, so the app sees the cable as before.
// Between frames, a line that starts "hx " goes to cmdRead() for hx_lite instead (MeshCore throws away bytes between
// frames anyway). A '<' only starts a frame between lines, so a password with '<' in it stays in its hx line. An hx
// line left unfinished for a second, or longer than any command, is ended there, so it can't hold up the app.
#pragma once
#include <stdint.h>
#ifdef ARDUINO
#include <Arduino.h>
#endif

namespace hxusb {
// the splitting on its own, with no Serial behind it (the host tests run it: harness/parse)
struct Split {
    enum State : uint8_t { IDLE, HDR, LEN1, BODY };
    State state = IDLE;
    uint8_t lo = 0;      // a frame's length, low byte
    uint16_t left = 0;   // bytes of the frame still to come
    uint8_t pre = 0;     // how much of "hx " a fresh line has matched (0-2)
    bool inCmd = false;  // inside an hx line
    uint16_t cmdLen = 0; // its length so far
    uint32_t lastAt = 0;
    static constexpr uint16_t MAX_LINE = 300;
    static constexpr uint32_t LINE_IDLE_MS = 1000;

    // one byte from the cable: app(c) for a byte of an app frame, cmd(c) for each byte of an hx line ("hx " first,
    // then the rest, then '\n' when the line ends or is cut short). Anything else is dropped, as MeshCore would
    template <class A, class C> void take(uint8_t c, uint32_t now, A app, C cmd)
    {
        if (now - lastAt > LINE_IDLE_MS) { // quiet for a second: whatever line was open is over
            if (inCmd)
                cmd('\n');
            inCmd = false, pre = 0;
        }
        lastAt = now;
        switch (state) {
        case HDR:
            lo = c, state = LEN1;
            app(c);
            return;
        case LEN1:
            left = (uint16_t)(lo | (uint16_t)(c << 8));
            state = left ? BODY : IDLE;
            app(c);
            return;
        case BODY:
            if (--left == 0)
                state = IDLE;
            app(c);
            return;
        case IDLE:
            break;
        }
        if (inCmd) {
            if (c == '\n' || c == '\r') {
                inCmd = false;
                cmd('\n');
            } else if (++cmdLen > MAX_LINE) {
                inCmd = false; // hx_lite turns the cut line down; the rest of it is dropped as junk
                cmd('\n');
            } else
                cmd(c);
            return;
        }
        if (pre) {
            if (c == (uint8_t)"hx "[pre]) {
                if (++pre == 3) {
                    pre = 0, inCmd = true, cmdLen = 3;
                    cmd('h'), cmd('x'), cmd(' ');
                }
                return;
            }
            pre = 0; // not an hx line after all: c is looked at afresh
        }
        if (c == '<') {
            state = HDR;
            app(c);
        } else if (c == 'h')
            pre = 1;
    }
};

#ifdef ARDUINO
Stream &tap();  // for the MeshCore app interface, in place of Serial
int cmdRead();  // the next byte of an hx line, -1 when there is none
#endif
} // namespace hxusb
