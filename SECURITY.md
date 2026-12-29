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
| Replies to Reach's lookups (a CoreScope server the owner set) | JSON | no |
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

## Known limits

- The web page is HTTPS only (issue #5): the PIN, the session cookie and backups are encrypted on the Wi-Fi. Port 80
  only sends a browser on to `https://` at the node's own name, and if TLS can't start the page stays off rather than
  running unencrypted. The session cookie is `HttpOnly`, `SameSite=Strict` and `Secure`. The certificate is one the
  radio makes for itself (a P-256 key, made on first use), so a browser warns the first time and can't tell your node
  from another one on its own: check that the SHA-256 the browser shows starts the same as the one on the radio's
  Web screen, or download the node's certificate and trust it once.
- The live feed's region filter goes by the server's own observer list, so it is a convenience, not a guarantee: a
  server can put any observer in any region. A list that is cut off, too big or unreadable lets nothing through.
- Packets from the live feed that only the web page receives (straight from the feed server to the browser) are
  checked in the browser (Ed25519): a forged one is dropped, and one the browser can't check (no Ed25519 there) is
  marked "unverified".
- Firmware images aren't signed: the tap on the screen is what stops an unwanted update.

## Checks on every pull request

cppcheck; the parsers under ASan/UBSan (`harness/parse`, `harness/feed`, `harness/nmea`); the same parsers fuzzed with libFuzzer
(`harness/fuzz/run.sh`), which covers what a browser sends the web server (paths, %-escapes, JSON fields) including
hostile input; session expiry (`harness/parse`); the web page's crypto against Node's (`harness/web`). New code that reads outside input
gets a test there, including the hostile cases.
