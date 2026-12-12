// hx_usbport.cpp against a simulated USB port: see run.sh. Exits non-zero on the first failure.
#include "Arduino.h"
#include "hx_usbport.h"
#include <cstdio>
uint32_t simMs = 1000;
SimCDC Serial;
uint32_t delayed = 0;
void delay(uint32_t ms) { simMs += ms; delayed += ms; Serial.drain(); }
static int n = 0;
#define OK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); return 1; } n++; } while (0)
static std::string frame(const std::string &b) { std::string f = "<"; f += (char)(b.size() & 0xff); f += (char)(b.size() >> 8); return f + b; }
int main() {
    using hxusb::port;
    hxusb::beforeSerial();
    OK(Serial.txCap == 4096 && Serial.rxCap == 2048);
    port.enable();
    uint8_t cmd[177], out[176];
    memset(out, 'r', sizeof(out));
    // a computer that is only charging the board: nothing is sent, nothing waits
    OK(!port.isConnected() && !port.isWriteBusy());
    OK(port.writeFrame(out, 10) == 0 && Serial.ring.empty() && Serial.writes == 0);
    // a setup line: answered only while no app is on the port
    Serial.send("hx status\n");
    OK(port.checkRecvFrame(cmd) == 0);
    char line[112];
    OK(hxusb::takeLine(line, sizeof(line)) && !strcmp(line, "hx status"));
    hxusb::say("hx: web page %s\n", "off");
    Serial.drain();
    OK(std::string(Serial.host.begin(), Serial.host.end()) == "hx: web page off\n");
    Serial.host.clear();
    // the app speaks: linked, replies go out whole
    Serial.send(frame("\x16\x03"));
    OK(port.checkRecvFrame(cmd) == 2 && cmd[0] == 0x16);
    OK(port.isConnected() && hxusb::appSeen());
    OK(port.writeFrame(out, 176) == 176);
    Serial.drain();
    OK(Serial.host.size() == 179 && Serial.host[0] == '>' && Serial.host[1] == 176 && Serial.host[2] == 0);
    Serial.host.clear();
    hxusb::say("hx: never to the app\n"); // an app is on the port: no text into its stream
    OK(Serial.ring.empty());
    // the app goes quiet (closed, cable still in): the buffer fills, ONE short wait, then drops at once
    Serial.hostReads = false;
    int sent = 0;
    for (int i = 0; i < 40; i++)
        sent += port.writeFrame(out, 176) == 176;
    OK(sent == 4096 / 179); // whole frames only
    OK(Serial.ring.size() == (size_t)sent * 179 && Serial.ring.size() % 179 == 0);
    OK(delayed <= 21); // waited once, 20 ms, never again
    OK(port.isWriteBusy());     // the contact list pauses instead of being dropped
    const uint32_t d0 = delayed;
    for (int i = 0; i < 1000; i++)
        port.writeFrame(out, 50);
    OK(delayed == d0); // a stalled port costs the loop nothing
    // the computer reads again: the stall ends once the buffer drains, frames go out in step
    Serial.hostReads = true;
    Serial.drain();
    OK(port.writeFrame(out, 5) == 5);
    Serial.drain();
    { // everything the host got parses as whole frames, back to back
        size_t i = 0, frames = 0;
        while (i < Serial.host.size()) {
            OK(Serial.host[i] == '>');
            size_t len = Serial.host[i + 1] | (Serial.host[i + 2] << 8);
            OK(len >= 1 && len <= 176);
            i += 3 + len, frames++;
        }
        OK(i == Serial.host.size() && frames >= (size_t)sent + 1); // (small frames still fit in the room left while stalled)
    }
    Serial.host.clear();
    // the cable comes out: unlinked, nothing written, and in again: silent until the app speaks
    Serial.plugged = false;
    OK(!port.isConnected() && port.writeFrame(out, 5) == 0);
    Serial.plugged = true;
    OK(!port.isConnected() && port.writeFrame(out, 5) == 0 && Serial.ring.empty());
    // the core says the host isn't reading (no USB connection): no write that the core would trim from the front
    Serial.send(frame("A"));
    OK(port.checkRecvFrame(cmd) == 1 && port.isConnected());
    Serial.connected = false;
    OK(port.writeFrame(out, 5) == 0 && Serial.ring.empty() && !port.isConnected());
    Serial.connected = true;
    // half a frame, then nothing: dropped after the gap, and the next is read
    Serial.send(std::string("<\x20\x00", 3) + "abc");
    OK(port.checkRecvFrame(cmd) == 0);
    simMs += 300;
    OK(port.checkRecvFrame(cmd) == 0);
    Serial.send(frame("ok"));
    OK(port.checkRecvFrame(cmd) == 2 && cmd[0] == 'o');
    // a long run of bytes is read a buffer's worth per call: the loop gets its turn back
    std::string many;
    for (int i = 0; i < 300; i++) many += frame("x");
    Serial.rxCap = 100000;
    Serial.send(many);
    int got = 0;
    for (int i = 0; i < 400 && Serial.available(); i++)
        got += port.checkRecvFrame(cmd) == 1;
    OK(got == 300);
    // too-big or bad input never gets past the companion's own buffer
    OK(port.writeFrame(out, 177) == 0 && port.writeFrame(nullptr, 3) == 0 && port.writeFrame(out, 0) == 0);
    port.disable();
    OK(!port.isConnected() && port.writeFrame(out, 3) == 0);
    printf("hx_usbport sim: %d checks passed\n", n);
    return 0;
}
