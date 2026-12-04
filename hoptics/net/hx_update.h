// Hoptics-MC "Check for updates": the node asks the Hoptics website which build is published for its board, role and
// channel, downloads it over HTTPS from GitHub, checks its SHA-256 against the published one, and hands it to hx_ota,
// which asks on the node's own screen (or for two clicks of a bare board's button) before anything is installed. The
// install starts on trial and goes back by itself if the new build doesn't start properly. MIT licence.
//
// The list the website publishes (tools/make_channels.py in hoptics-mt) is one small text file per board and role:
//   https://languskhan.github.io/hoptics-mt/update/<channel>/<device>/<role>.txt
//     hoptics-update 1
//     device=mc-lilygo-t-deck-plus
//     role=companion
//     version=0.2.9-beta
//     size=1834512
//     sha256=<64 lowercase hex digits>
//     url=https://raw.githubusercontent.com/Languskhan/hoptics-mc/<commit>/<path>.update.bin
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace hxupd
{
// ---- pure, tested on a PC (harness/update)
struct Manifest {
    char device[40] = "", role[40] = "", version[33] = "", url[200] = "";
    uint32_t size = 0;
    uint8_t sha[32] = {0};
};
// the whole file, strictly: the first line "hoptics-update 1", then key=value lines, each needed key exactly once, no
// control characters, at most 2 KB; unknown keys are skipped (for later versions). False with err in plain words
bool parseManifest(const char *text, size_t len, Manifest &m, const char *&err);
// an address the node may fetch from: https only, no port, user or query, a plain path, and one of the two places
// Hoptics publishes to (this website, or Languskhan's Hoptics repositories on raw.githubusercontent.com)
bool urlAllowed(const char *url, char *host, size_t hostLen, char *path, size_t pathLen);
// a channel the website has: "stable", "beta" or "testing"
bool channelOk(const char *c);

// ---- on the node
enum class State : uint8_t { IDLE, CHECKING, UP_TO_DATE, AVAILABLE, NONE_PUBLISHED, DOWNLOADING, ASKING, FAILED };
struct Status {
    State state = State::IDLE;
    char version[33] = ""; // the published build's version (AVAILABLE and on)
    char channel[8] = "";
    uint32_t sizeKB = 0;
    uint8_t pct = 0;       // downloading
    char err[96] = "";     // FAILED: why
};
const char *device(); // this build's board on the website ("mc-lilygo-t-deck-plus")
const char *role();   // and its role there ("companion")
// in the background (a task of its own, needs Wi-Fi): fetches the channel's file and compares it with the running build.
// False (and why) when it can't start now
bool check(const char *channel, const char *&err);
// after a check found a different build: downloads it, checks the SHA-256 and the image, then the node asks on its
// screen (hx_ota). False (and why) when it can't start now
bool install(const char *&err);
Status status();
const char *stateName(State s); // for the web page's JSON
} // namespace hxupd
