// Hoptics-MC web page: the node serves its dashboard (hoptics/web, packed by tools/make_web.py) on the local Wi-Fi.
// Signing in takes the 6-digit PIN shown on the node's screen; a session lasts 12 hours in that browser.
//
// The page's data comes from the main loop, which owns it: a request waits (up to a second) while the main loop
// builds the answer on its next pass (take() / answer()). Everything else (files, sign-in) is answered by the server's
// own task. The microSD card's files (Files) are read and written through the main loop too, a piece at a time
// (hx_sd.h). MIT licence.
#pragma once
#include <stdint.h>
#include <string>

namespace hxweb
{
struct Query {
    // SITE: the site check; REMOTE: an action on a repeater / room server being managed (action, key, text: its
    // password or command); REMOTE_STATE: where that stands
    // TRACE: one trace packet along a route; TRACE_STATE: how it went
    // CHQ: the Team tab's picture; CHQ_DO: one of its actions (op, num and text, as hxparse::chqBody reads them)
    enum Kind : uint8_t { NONE, STATE, LOG, SEND, JOIN, BACKUP, RESTORE, SITE, SITE_RUN, REMOTE, REMOTE_STATE, NODE_SET, ADVERT, CHQ, CHQ_DO, TRACE, TRACE_STATE } kind = NONE;
    uint8_t op = 0; // CHQ_DO
    int num = 0;    // CHQ_DO
    double la = 0, lo = 0; // CHQ_DO: where a marker goes (NAN: at this radio)
    enum Action : uint8_t { A_NONE, A_LOGIN, A_STATUS, A_NEIGH, A_ACL, A_TELEM, A_CMD, A_CLOSE };
    uint8_t action = A_NONE; // REMOTE: what to do
    uint8_t key[6] = {}; // REMOTE: the node; SEND with dm: the room to post to
    bool dm = false;     // SEND: to the room server in key, not to a channel
    uint8_t channel = 0; // SEND: the channel and the text (UTF-8); JOIN: text is the #channel's name
    char text[168] = "";
    uint32_t contacts = 0; // the contacts version the page has (0: none): the list only comes again when it changed
    uint32_t packets = 0;  // the last packet number the page has
    uint32_t msgs = 0;     // the last message number
    uint32_t hist = 0;     // the end time of the history the page has
    // RESTORE: a backup file (NUL-terminated, in PSRAM), and which parts of it to bring back. The main loop owns it
    // once taken and frees it (free()) when done
    char *data = nullptr;
    size_t len = 0;
    enum Part : uint8_t { CONTACTS = 1, CHANNELS = 2, SETTINGS = 4, KEYS = 8 }; // KEYS: BACKUP with private channel keys
    uint8_t parts = 0;
    // NODE_SET: the node's name (in text, when hasName), its radio, its path hash size (-1: unchanged)
    bool hasName = false, hasRadio = false;
    float freq = 0, bw = 0;
    uint8_t sf = 0, cr = 0;
    int8_t tx = 0, hash = -1;
    int8_t feed = -1;   // NODE_SET: the node's own live feed (-1: unchanged, 0 off, 1 on)
    int8_t gps = -1;    // NODE_SET: the attached GPS module, the same way; never with anything else
    int8_t battFull = -1; // NODE_SET: calibrate the battery (1) or undo it (0), the same way
    bool hasServer = false; // NODE_SET: the feed's server is in text ("" removes it); never with hasName
    bool hasRegion = false; // NODE_SET: the feed's region filter is in region ("" for all)
    char region[32] = "";
    uint8_t codes[16] = {}; // TRACE: the first key byte of each repeater on the way, there and back (num of them)
    bool flood = false; // ADVERT: to the whole mesh (true) or zero hop
};

// true once serving (again a no-op). tlsHost (the mDNS name): HTTPS on 443, with port 80 sending browsers there; the
// page stays off if HTTPS can't start
bool start(uint16_t port, const char *tlsHost = nullptr);
void stop();
bool running();
void setPin(const char *pin); // six digits; a new PIN signs every browser out (and clears every wrong-PIN lock)
// the live feed's server, as set on the node: the page may open a WebSocket to it and to nowhere else (its CSP)
void setFeed(const char *url);
uint8_t sessions();           // browsers signed in now
uint32_t lockedS();           // seconds until sign-in opens again after too many wrong PINs from everywhere (0: open)
void tick();                  // main loop: now and then, saves how long each sign-in has left (it survives a restart)

// main loop: a page is waiting for data. Answer it on the same pass
bool take(Query &q);
void answer(std::string &&body);
} // namespace hxweb
