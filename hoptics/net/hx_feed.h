// Live feed: packets the region's observers hear, from a CoreScope server's public WebSocket (the one its live map
// uses). Each message carries the raw packet as heard, which observer heard it and how well. The radio decodes the
// raw packets itself with its own channel keys, so nothing secret is needed from the server, and nothing goes back.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace hxfeed
{

struct Item {
    uint8_t raw[255];    // the packet as the observer heard it (header, path, payload)
    uint8_t len = 0;
    uint8_t obsKey[6] = {}; // the observer's public key prefix
    char obsName[24] = {};
    int8_t snr4 = 0;     // at the observer, SNR * 4
};

enum class State : uint8_t { OFF, NO_WIFI, CONNECTING, LIVE, FAILED };

// Pull the fields out of one feed message (JSON text). False when it is not a packet or does not fit.
bool parse(const char *json, size_t n, Item &out);

// "scope.sacmesh.org", "wss://host/ws" or "ws://192.168.1.5:3000/ws" -> its parts. False when it can't be used.
bool splitUrl(const char *url, bool &tls, char *host, size_t hostN, uint16_t &port, char *path, size_t pathN);

// "wss://host/live/ws" -> "/live/api/observers": the server's observer list, next to its feed. False: it doesn't fit
bool listPath(const char *wsPath, char *out, size_t n);

// The connection runs in its own task (ESP32); these are safe to call from the main loop.
// (re)connects to this server whenever Wi-Fi is up. region: "" for everything, or "SMF" or "SMF,RNO" (hxregion::clean):
// only what those regions' observers heard is passed on, and nothing at all until the server's observer list is read
void start(const char *url, const char *userAgent, const char *region = "");
void stop();
bool pop(Item &out);       // next packet heard, oldest first
State state();
uint32_t packets();        // received since start()
int observers();            // observers in the picked region, 0 with no region or before the list is read
bool observer(int i, uint8_t key[6]); // one of them; false: no such one
const char *lastError();   // why the last attempt failed ("" when fine)

// Reach's lookups (hx_reachpath.h builds the path): one GET on the feed's server, over the feed's own task, because
// there is no room for two secure connections. The live feed steps aside for it and comes back once lookups have been
// quiet for a while. Works with the feed switched off too. One at a time for each of PAGE and SCREEN.
enum Who : uint8_t { PAGE = 0, SCREEN = 1 };
uint32_t ask(Who w, const char *url, const char *path); // the lookup's number; 0: one is still running, or no server
// 0 still working; 1 done: *body is the caller's to free(), with a NUL after its len bytes; -1 failed, why in e
int take(Who w, uint32_t id, char **body, size_t *len, char *e, size_t en);
uint32_t busyUs();          // microseconds the feed's task has spent working (not waiting), for the status line

} // namespace hxfeed
