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
#include <string.h>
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
    // a frame was cut short by a second of quiet. MeshCore's reader (ArduinoSerialInterface) has no timeout and would
    // still be waiting for the rest, eating the next frames as its body: until it is reset (hxusb::resync() and
    // usb_serial_interface.enable() in the companion's loop), no more bytes may go to it
    bool cut = false;

    // quiet for a second: whatever line or frame was open is over. take() calls it; pump() also calls it before each
    // byte, so a cut is seen (and the reader reset) before the next frame's first byte goes to the app
    template <class C> void idle(uint32_t now, C cmd)
    {
        if (now - lastAt <= LINE_IDLE_MS)
            return;
        if (inCmd)
            cmd('\n');
        inCmd = false, pre = 0;
        if (state != IDLE)
            cut = true;
        state = IDLE, left = 0; // a stray '<' or a junk length can't swallow what comes next (hx lines included)
    }

    // one byte from the cable: app(c) for a byte of an app frame, cmd(c) for each byte of an hx line ("hx " first,
    // then the rest, then '\n' when the line ends or is cut short). Anything else is dropped, as MeshCore would
    template <class A, class C> void take(uint8_t c, uint32_t now, A app, C cmd)
    {
        idle(now, cmd);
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

// the app's replies going out. MeshCore writes each frame as a 3-byte header ('>', length low, high) and then the
// body. A computer that holds the port open without reading (no app running, a stuck terminal) would make every
// write wait in the USB driver and stall the radio. So a frame goes out whole or not at all: its header waits at
// most WAIT_MS for room, and if none comes the port counts as stalled and frames are dropped at once, with no more
// waiting, until there is room again. Other writes never wait.
// A frame bigger than the driver's whole buffer (the Station G2's TinyUSB CDC holds 64 bytes) can never fit at once:
// it starts only when the buffer is empty and goes out in pieces as the computer reads, waiting at most FRAME_MS in
// all. Once its header is out the computer expects exactly that many bytes, so whatever is left at FRAME_MS is kept
// (owe) and sent first as room comes back (drain(), from every write and every read); nothing else goes out until
// it has, so the framing never breaks. The host tests run it: harness/parse
struct Guard {
    static constexpr uint32_t WAIT_MS = 20;
    static constexpr uint32_t FRAME_MS = 50;  // the most a frame sent in pieces waits, header included
    static constexpr uint16_t OWE_MAX = 320;  // the biggest frame sent in pieces (MeshCore's are at most ~172 bytes)
    bool stalled = false;
    bool piece = false;   // the frame under way goes out in pieces
    uint16_t pending = 0; // body bytes still to come after a header that went out
    uint16_t skip = 0;    // body bytes still to come after a header that was dropped
    uint16_t owed = 0;    // bytes of a frame in pieces still to send (in owe)
    uint32_t dropped = 0; // frames (or other writes) not sent
    uint32_t t0 = 0;      // when the frame in pieces started
    static constexpr uint32_t STALE_MS = 1000;
    uint16_t owedSeen = 0; // owed when stale() last looked
    uint32_t owedAt = 0;   // when owed last went down (or started)
    bool blanked = false;  // the owed bytes are zeros now
    size_t cap = 0;       // the most room ever seen: the driver's whole buffer
    uint8_t owe[OWE_MAX];

    // send what a frame in pieces still owes, as far as there is room now; never waits
    template <class Room, class Out> void drain(Room room, Out out)
    {
        if (!owed)
            return;
        const size_t r = room();
        const size_t k = r < owed ? r : owed;
        if (!k)
            return;
        out(owe, k);
        owed -= (uint16_t)k;
        memmove(owe, owe + k, owed);
    }

    // an owed tail nobody has read for STALE_MS (the app quit, the cable was pulled) is turned into zeros. Its header
    // went out, so the count still goes, which keeps an app that was only slow in step (it gets one frame with a
    // zeroed end); a new app or page that opens the port gets zeros in front of its first '>', which frame readers
    // skip, and never the old frame's bytes. Called from pump(), every loop
    void stale(uint32_t now)
    {
        if (!owed) {
            owedSeen = 0, blanked = false;
            return;
        }
        if (owed != owedSeen) {
            owedSeen = owed, owedAt = now;
            return;
        }
        if (!blanked && now - owedAt > STALE_MS) {
            memset(owe, 0, owed);
            blanked = true;
        }
    }

    // a frame is part way out: nothing else (an hx reply) may be written to the cable until it is done
    bool owing() const { return owed || pending; }

    // room() = free bytes in the driver, out(b, n) = write them, now() = ms clock, nap() = wait a moment.
    // Returns n: the caller (MeshCore's ArduinoSerialInterface) never has to retry
    template <class Room, class Out, class Now, class Nap>
    size_t write(const uint8_t *b, size_t n, Room room, Out out, Now now, Nap nap)
    {
        if (!b || !n)
            return 0;
        const size_t all = n;
        const size_t r0 = room();
        if (r0 > cap)
            cap = r0;
        if (skip) { // the rest of a dropped frame
            const size_t k = n < skip ? n : skip;
            skip -= (uint16_t)k, b += k, n -= k;
            if (!n)
                return all;
        }
        drain(room, out);
        if (pending) { // the rest of a frame whose header went out
            const size_t k = n < pending ? n : pending;
            if (piece)
                pieces(b, k, room, out, now, nap);
            else
                out(b, k); // its room was there when the header went
            pending -= (uint16_t)k, b += k, n -= k;
            if (!n)
                return all;
        }
        if (owed) { // a frame in pieces isn't finished: nothing else may go out in the middle of it
            dropped++;
            if (n == 3 && b[0] == '>')
                skip = (uint16_t)(b[1] | (b[2] << 8));
            return all;
        }
        if (n == 3 && b[0] == '>') {
            const uint16_t len = (uint16_t)(b[1] | (b[2] << 8));
            const size_t whole = 3 + (size_t)len;
            // fits the driver: whole or nothing. Too big for it: wait for it to be empty, then send it in pieces
            const bool big = whole > cap && len <= OWE_MAX;
            const size_t need = big ? cap : whole;
            t0 = now();
            if (!stalled && room() < need) // the app is reading: room comes back within a few ms
                while (room() < need && now() - t0 < WAIT_MS)
                    nap();
            if (need >= 3 && room() >= need) {
                stalled = false, piece = big;
                out(b, 3);
                pending = len;
            } else {
                stalled = true;
                dropped++;
                skip = len;
            }
            return all;
        }
        if (room() >= n) // anything else: only if it fits now
            out(b, n);
        else
            dropped++;
        return all;
    }

  private:
    // k body bytes of a frame in pieces: as much as fits, waiting for more room until FRAME_MS after the frame
    // started; what's left then is owed (its header went: it can't be dropped without breaking the framing)
    template <class Room, class Out, class Now, class Nap>
    void pieces(const uint8_t *b, size_t k, Room room, Out out, Now now, Nap nap)
    {
        while (k) {
            if (!owed) {
                const size_t r = room();
                if (r) {
                    const size_t m = r < k ? r : k;
                    out(b, m);
                    b += m, k -= m;
                    continue;
                }
                if (!stalled && now() - t0 < FRAME_MS) {
                    nap();
                    continue;
                }
            }
            if (k > (size_t)(OWE_MAX - owed)) { // can't happen: a frame in pieces is at most OWE_MAX long
                dropped++;
                return;
            }
            memcpy(owe + owed, b, k);
            owed += (uint16_t)k;
            stalled = true; // the computer isn't keeping up: no more waiting until it has caught up
            return;
        }
    }
};

#ifdef ARDUINO
Stream &tap();  // for the MeshCore app interface, in place of Serial
int cmdRead();  // the next byte of an hx line, -1 when there is none
bool owing();   // an app frame is part way out: hold hx replies until it isn't
bool resync();  // true once after a frame was cut short: reset the app's reader (usb_serial_interface.enable())
#endif
} // namespace hxusb
