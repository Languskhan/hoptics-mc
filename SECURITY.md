# Security

## Reporting a problem

Please report security problems privately: on GitHub, **Security → Report a vulnerability** on this repository.
For something minor, or already public, an ordinary issue is fine. Say what you found, how to reproduce it and
which board and version you used.

## Who can reach the radio, and how far we trust them

| From | What it can send | Trusted? |
| --- | --- | --- |
| Anyone in radio range | any LoRa packet: adverts, channel and direct messages, paths | no |
| The live feed (a CoreScope server, or anyone between it and the radio) | packets and JSON | no |
| Anyone on the same Wi-Fi | HTTP requests to the web page, sniffed traffic | no, until signed in with the PIN |
| Any website the owner visits | requests from the owner's browser to the radio's address | no |
| A signed-in browser | everything the page can do | yes, except installing firmware |
| A person holding the radio | everything | yes |

## Rules the code follows

1. **Every byte from outside is hostile.** Radio packets, feed messages, HTTP requests, backup files, files on
   the SD card and map tiles. Every length is checked against the buffer before a copy, and counted so that it
   can't wrap (`len > MAX - have`, never `have + len > MAX`).
2. **No undefined behaviour on bad input.** Numbers from JSON are range-checked before they're cast
   (`hxparse::integer`); hex digits are checked before they're shifted; a float is checked before it's cast to an
   integer.
3. **Every allocation is checked.** When memory runs out the feature stays off and says why; nothing writes
   through a null pointer.
4. **Signatures before trust.** An advert's name and position are shown only after its Ed25519 signature checks
   out; a check that is too costly to make (a flood of adverts) shows the advert without them.
5. **Encryption is never switched off from outside.** The feed never follows a redirect from `wss://` to `ws://`;
   TLS connections check certificates against the roots built in (`hx_feed_roots.h`, `hx_map_roots.h`).
6. **The web page:** every endpoint that reads or changes anything checks the session; every one that changes
   something also needs the `X-Hoptics` header, which other websites can't send. Sign-in checks the `Host`
   header (DNS rebinding), counts wrong PINs per address, and compares PINs and tokens in constant time. The
   page renders everything from the radio or the internet with `textContent`, never as HTML, under a strict
   Content-Security-Policy that lets it connect only to the node, the configured feed server and the terrain
   service.
7. **Secrets stay on the radio.** The node's private key never leaves it; private channels' keys leave only in a
   backup the owner asked for with keys included. Logs hold no names, positions or messages.
8. **Firmware installs only after a tap on the radio's screen**, starts on trial and goes back by itself if it
   doesn't start properly.
9. **Fail closed.** When a check can't be made, the answer is no.
10. **Powering down on a flat battery** is a decision taken from a sensor reading, so it is made the way the rest of
    this file treats outside input: only readings within what a working cell could give count, a run of them is needed
    before anything happens, and a cell never seen healthy is left alone. A rule that trusted one reading would let a
    floating pin on a board with no battery switch the board off.
11. **The bare boards' USB commands** (`hx ...`, Hoptics-MC Lite) are for whoever holds the board, like its screen and
    button: they set the Wi-Fi network, turn the web page on or off and show the two PINs. Nothing they do is reachable
    over the air or over Wi-Fi. A line is taken whole or not at all (an over-long one is dropped, never cut and run),
    names and passwords are length- and character-checked, the typed line is wiped after use, and the PINs are printed
    straight to the port, never into the kept log (which the web page can download). On a bare board the update's
    "tap on the screen" is two clicks of the button (a press used for nothing else there; a hold, the everyday press,
    only turns an update down), and its image carries its own board id, so a kit's image is refused.
12. **Check for updates** (`hoptics/net/hx_update`) is the one place the node fetches code from the internet. It asks
    only `https://languskhan.github.io/hoptics-mt/update/<channel>/<board>/<role>.txt` and downloads only from that
    site or `raw.githubusercontent.com/Languskhan/hoptics-mc|hoptics-mt/...`, over TLS against a fixed set of root
    certificates (`hx_update_roots.h`), every redirect checked against the same list. The list is read strictly
    (harness/update, fuzzed): it must name this board and role, and the download must be exactly the published size
    and SHA-256, or nothing written is kept. It then goes through the same path as an upload: the image's own
    checks, the board id, a tap on the screen (two clicks on a bare board), trial start and rollback. From the web
    page it needs the PIN session and `X-Hoptics`; the PIN alone still can't install anything.

## Known limits

- The web page is plain HTTP: anyone on the same Wi-Fi can read the PIN as it's sent, and a session cookie
  after it (issue #5; an HTTPS mode is being worked on). Use it only on a network you trust.
- Packets from the live feed that only the web page receives (straight from the feed server to the browser) are
  marked "unverified": the page can't check signatures without HTTPS.
- Firmware images aren't signed: the tap on the screen is what stops an unwanted update. Check for updates trusts
  GitHub (the website and the repositories): someone who took over the Languskhan GitHub account could publish a
  build, but the node would still ask on its screen before installing it.

## Checks on every pull request

cppcheck; the parsers under ASan/UBSan (`harness/parse`, `harness/feed`); the same parsers fuzzed with libFuzzer
(`harness/fuzz/run.sh`); the web page's crypto against Node's (`harness/web`). New code that reads outside input
gets a test there, including the hostile cases.
