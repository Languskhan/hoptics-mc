// Reach for the node's own screen: asks the feed's server where a packet went or who hears this node, and turns its
// replies into hxr::Result (hoptics/ui/hx_reach.h). A server's reply is hostile: read field by field, every list and
// text capped, names cleaned (hx_text.h), numbers range-checked. Parsing keeps nothing on the heap. The parsers are
// tested on a PC (harness/parse). MIT licence.
#pragma once
#include "../ui/hx_reach.h"
#include <stddef.h>
#include <stdint.h>

namespace hxreachnet
{
// ---- one reply each, [p, p + n). False: not that
bool packet(const char *p, size_t n, hxr::Packet &pk); // pk.hash says which; fills known, type, flood, at and an advert's sender
bool traces(const char *p, size_t n, hxr::Packet &pk); // the reports, and the path codes they use
bool places(const char *p, size_t n, hxr::Packet &pk); // who those codes are
bool observers(const char *p, size_t n, hxr::Packet &pk); // where the packet's observers are
bool links(const char *p, size_t n, hxr::Links &out);
bool hopsArg(const hxr::Packet &pk, char *out, size_t n); // the codes to ask about: "A4,3E7B"; false: none

// ---- the questions, a step at a time from the main loop
class Asker
{
  public:
    hxr::Result res;
    bool askPacket(const char *url, const uint8_t hash[8]); // false: no server, or the last question is still running
    bool askLinks(const char *url, const char *key64);
    void tick(uint32_t ms); // call often: takes a reply, asks the next part
    void drop(void); // the page closed: nothing more is asked

  private:
    enum Step : uint8_t { S_NONE, S_PACKET, S_TRACES, S_PLACES, S_OBSERVERS, S_LINKS } step = S_NONE;
    char url[96] = "", key[65] = "";
    char path[480] = ""; // what is being asked
    uint32_t id = 0, since = 0; // id 0: not taken yet (an older question of ours is still running)
    uint8_t days = 3;
    void finish(const char *why); // nullptr: done
    bool next(Step s, const char *kind, const char *arg, int d);
};
} // namespace hxreachnet
