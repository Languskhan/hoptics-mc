// A stand-in for the ESP32 core's HWCDC (arduino-esp32 2.0.17), enough to drive hx_usbport.cpp on a PC (harness/usbport)
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <deque>
#include <vector>
#include <string>
#define ARDUINO_USB_CDC_ON_BOOT 1
#define ARDUINO_USB_MODE 1
extern uint32_t simMs;
inline uint32_t millis() { return simMs; }
void delay(uint32_t ms);
struct SimCDC {
    size_t txCap = 256, rxCap = 256;
    std::vector<uint8_t> ring; // what is waiting to go to the host
    std::vector<uint8_t> host; // what the host has read
    std::deque<uint8_t> rx;
    bool plugged = true, connected = true, hostReads = true;
    int begun = 0, writes = 0;
    size_t setTxBufferSize(size_t n) { txCap = n; return n; }
    size_t setRxBufferSize(size_t n) { rxCap = n; return n; }
    void begin(unsigned long) { begun++; }
    static bool isPlugged();
    static bool isConnected();
    int availableForWrite() { return (int)(txCap - ring.size()); }
    size_t write(const uint8_t *b, size_t n) {
        writes++;
        if (n > txCap - ring.size()) n = txCap - ring.size(); // (the real one would block here: hx_usbport never lets it)
        ring.insert(ring.end(), b, b + n);
        return n;
    }
    int available() { return (int)rx.size(); }
    int read() { if (rx.empty()) return -1; int c = rx.front(); rx.pop_front(); return c; }
    void drain() { if (hostReads && connected && plugged) { host.insert(host.end(), ring.begin(), ring.end()); ring.clear(); } }
    void send(const std::string &s) { for (unsigned char c : s) if (rx.size() < rxCap) rx.push_back(c); }
};
extern SimCDC Serial;
inline bool SimCDC::isPlugged() { return Serial.plugged; }
inline bool SimCDC::isConnected() { return Serial.plugged && Serial.connected; }
#include <string>
