# Hoptics-MC

The Hoptics touch interface on **MeshCore**: the same look as [Hoptics MT](https://github.com/Languskhan/hoptics-mt)
(Meshtastic), with a MeshCore-style layout. Works with the MeshCore phone and web apps.

**Status: public beta** (the ThinkNode M7 dashboard also has a stable build). The version is on the [latest release](https://github.com/Languskhan/hoptics-mc/releases/latest) and on the colour screens under More > System > About. Testing it? See
[docs/TESTING.md](docs/TESTING.md): installing, updating, what to try, and how to send a log when something goes wrong.

| Board | What it runs | Channel |
|---|---|---|
| LilyGO T-Deck / T-Deck Plus | Companion: the Hoptics-MC screens and web page | beta |
| Elecrow ThinkNode M9 | Companion: the Hoptics-MC screens and web page | beta |
| Heltec V4 + touch kit | Companion: the Hoptics-MC screens and web page | beta |
| Heltec V4-R8 + Expansion Kit V2 | Companion: the Hoptics-MC screens and web page | beta |
| Heltec V4 or V4-R8 on its own (0.96" screen or none) | Hoptics-MC Lite companion, plus MeshCore's USB companion, repeater, observer and KISS modem; the Hoptics dashboard roles are in testing | new, untested on hardware |
| B&Q Station G2 (1.3" screen) | Hoptics-MC Lite companion, the Hoptics dashboard (observer + repeater or room server), and MeshCore's other roles | beta |
| Heltec RadioCore RC32 (1.08" screen or none) | The Hoptics dashboard (observer + repeater or room server); companion and MeshCore's other roles are in testing | beta |
| Elecrow ThinkNode M7 (no screen, PoE) | The Hoptics dashboard (observer + repeater or room server), companion and KISS modem: see [m7/README.md](m7/README.md) | stable and beta |
| M5Stack Cardputer Zero (Linux) | Hoptics Zero: see [zero/](zero/) | beta |

Works anywhere MeshCore does: pick your country's radio band and your mesh's settings under More → Radio.
Install the firmware for your board from the [Hoptics Download page](https://languskhan.github.io/hoptics-mt/download/), which lists every
build by channel (Stable, Beta, Testing) and checks each file before it installs. The files are also on the
[latest release](https://github.com/Languskhan/hoptics-mc/releases/latest).

## What it does (companion)

- **Home**: what the mesh is doing at a glance; tap any number for the full detail (heard, repeaters, packets
  per minute, noise floor, this radio).
- **Map**: nodes at their positions, each packet animated along its route, links learned from the paths.
- **Live**: every packet heard or sent. **Nodes** and **Chats**: contacts, channels and direct messages, with emoji. Tap or hold a message for its details (time, repeaters, signal, delivery) and to reply, message the sender privately, see their node, send again or delete.
- **Manage a repeater or room server**: log in with its admin password (kept on the radio if you like), then
  its status and telemetry, the nodes it hears, every setting its command line has (name, position, radio, a
  10-minute radio trial, TX power, repeating and hop limits, loop detection, advert intervals, timing,
  passwords, who has access), the actions (adverts, clock sync, reset counters, restart) and its command line.
- **Wi-Fi** (optional): a street map under the live map (OpenStreetMap), or a topographic one
  with hills and trails (OpenTopoMap) once you pick it, saved for offline use; and the clock.
- **Live feed** (optional, off by default): over Wi-Fi, what your region's observers hear, from a CoreScope
  server's public live feed. The radio decodes those packets with its own channel keys, so your channels keep
  coming in when the radio can't hear the mesh, the map draws routes across the whole region, and a channel
  message you send says how many observers heard it. On the web page it is marked **✓ Verified** once at least 2 different observers heard it (change it to 1, 3 or 5, or turn it off, at the top of the Reach log; saved in that browser). (Without the feed, a channel message you send still says how
  many times the radio heard repeaters pass it on, and how many hops the farthest copy had travelled.) Receive only: nothing is sent over the internet.
- **Reach:** where your packets go. Follow a packet you sent or heard across a map, test whether the radio gets out with
  one advert and a plain answer, see who hears you and which links are one-way, and trace a route step by step. On the
  web page's Reach tab (every board), and on the screen under More → Reach (T-Deck Plus, ThinkNode M9, Heltec V4 kits).
  It uses the server you set for the live feed, which steps aside while a lookup runs; with none set it shows only what
  this radio heard. Nothing is sent or asked until you open it. On the web page, **Map** puts streets under a packet's
  route or under who hears you, and ⛶ fills the screen. Map is off at first: once on, your browser fetches the streets from
  OpenStreetMap, which then sees the area you look at.
- **Web page** (optional, off by default): over Wi-Fi the radio serves a dashboard to phones and computers on the
  same network, signed in with a 6-digit PIN shown on the radio. Live traffic, a street map with live routes,
  channel messages, charts (traffic, signal, packet types, hops, busiest repeaters, noise, battery, memory), a
  line-of-sight tool with the terrain profile, Fresnel zone and link margin between any two points, and the
  device log. The browser connects to the CoreScope feed itself, so that costs the radio nothing. Direct
  messages and private channels' keys never go to the page. From the page you can also send channel
  messages, install a firmware update (it starts on trial and goes back by itself if it doesn't start
  properly), and send a folder of offline map tiles for the radio's map.
  **The page is HTTPS only:** the node makes its own key and certificate on first use, and plain http:// just
  sends the browser on to https://. Browsers warn on the first visit; trust the node's certificate once
  (`/hoptics.crt`, for `hoptics-xxxx.local`) to make the warning go away. See [Security](#security).
- **microSD card** (T-Deck Plus, ThinkNode M9, V4-R8 Kit V2; FAT32): the street map keeps its tiles on the card
  (up to 1 GB) and shows ready-made map packs from it (Meshtastic's `maps/<style>/z/x/y.png` or `map/`, MeshCore's
  `tiles/`); the web page gets a **Files** tab (browse, download, upload, new folder, delete) and a **Backup** of
  the settings, channels and contacts (kept on the card, and brought back from there or from a file); the device
  log is kept on the card too. Without a card everything works as before.
- **City locator** (T-Deck Plus, ThinkNode M9, V4-R8 Kit V2: the boards with a GPS and a card): shows which city,
  town or census-designated place you are in, with no internet. Crossing into a new one pops up "Now in Roseville",
  and the status bar shows the place in place of the node's name (outside every place it goes back to the name); the
  "this radio" page and the web page's Overview show it too. A new place has to come up on two checks in a row
  (about 20 s), so GPS wobble on a boundary doesn't make it flicker. Nothing is sent: the position stays on the node.
  It needs one file, your state's `cities-<state>.bin` from the [city files release](https://github.com/Languskhan/hoptics-mc/releases/tag/cities-v1),
  renamed `cities.bin`, in the top folder of the card (by card reader, or upload it on the web page's **Files** tab).
  It is read once, at the first GPS fix after a start: restart after replacing it. The files are made from US Census
  TIGER/Line boundaries by `tools/make_cities.py` (the `city-files` workflow builds every state). Census-designated
  places (Orangevale, Fair Oaks...) are statistical areas, not legal city limits.
- **Site check: do I need a filter?** (being tested: see [Testing the site check](docs/TESTING.md); More > Radio on the colour screens, the Site check page on a
  bare Heltec board's small screen, and a Site check tab on the web page with the full report and the scan as a chart): about two seconds of listening, nothing sent. It reads the
  day's noise floor (its own reading, the median of each 5 minutes, not MeshCore's floor number, which can freeze
  after a big jump), tests the receive amplifier on and in bypass on the Heltec V4.3 / V4-R8 (an amplifier that
  reads more than physics allows is overloaded), steps the chip's receive gain on boards with no amplifier, scans
  860-960 MHz for strong signals next to the band, and checks whether two strong signals mix onto your channel.
  After a check the node keeps watching 860-960 MHz for 24 hours, a few points a minute, so pagers and other bursty
  signals are caught: run the check again later for a fuller answer. Then it says plainly whether a filter would
  help, which kind (whole-band board, cavity tuned to your channel, or a notch), the rejection and power rating to
  look for, measured filters that pass your frequency, and when a filter won't help (noise inside 902-928 MHz). It
  also offers MeshCore's periodic AGC reset, and running with the amplifier off when it is overloaded. A guide to
  act on, not a lab measurement: to prove a filter, compare the floor, the repeaters you hear and their SNR at the
  same hours a day before and a day after fitting it. **Save test report** on the web page's Site check tab saves a
  file for the community test (no names, keys or position in it).
- **Chasqui team** (beta; T-Deck Plus, ThinkNode M9, Heltec V4 / V4-R8 kits): the runner's side of the Hoptics P4
  Console's team picture, over the mesh only. Join with the team name and code from the command post (More > Messages >
  CHASQUI TEAM), then from the team page: your status (OK, MOVE, RALLY, OUT) in one tap, share your position, NEED HELP
  (asked first), answer a roll call, and see your teammates with their status, distance and direction. A teammate's
  NEED HELP wakes the radio with an alarm. An optional position beacon (off by default) sends every 5, 10 or 15 minutes,
  twice as far apart when the mesh is busy. The T-Deck Plus also shows markers, can drop its own, and puts teammates
  and markers on the map. Nothing is sent unless you tap something (or switch the beacon on). The Cardputer Zero has
  it too, map first, on its own screen and on the TV, and can be the team's **command post**. How-to:
  [docs/CHASQUI.md](docs/CHASQUI.md).
- **Settings** (the More tab): quick switches for Wi-Fi, Bluetooth, GPS and sound (tap to flip, hold for
  their page), then six categories, each showing what it's set to: **Radio** (presets or a custom radio, asked
  before they change anything; path hash size; region), **Messages** (auto-add rules, telemetry privacy),
  **Connect** (Bluetooth PIN, Wi-Fi, web page, live feed), **Display** (themes, wallpapers, a lock screen, large
  chat text, message sounds with a volume setting), **Location** (GPS, the map and its rings) and **System** (time zone,
  restart, device log, about). Back, Left, or More again returns to the six.

## Themes and chart styles

Every Hoptics colour screen and web page has the same 15 themes: **Hoptics** (default), **Plain** (the same colours with
no pictures), **8-Bit**, **Containment**, **Terminal**, **Rainbow**, **Waifu**, **Field Ops**, **Bunker**, **Bluffman**,
**Night red** (red on black, for night vision), **Amber CRT**, **Dracula**, **Waterfall** and **E-paper** (black on white, for
bright sun). Pick one under More → Display on a radio, or with the palette button at the top of a web page. Everything is
built in: no theme fetches anything. A pick from an older version is carried over to the nearest of these.

Charts carry the chart styles
from Hoptics Scope (stacked and line time charts, week heatmap, packet flow, honeycomb, radar, bars), switched per card.
The theme and the chart styles are saved in your browser only: each person who opens the page picks their own, and nothing is sent to the node.

## The bare Heltec V4 and V4-R8 (Hoptics-MC Lite)

The **Station G2** runs the same Lite companion on its 1.3" screen and button, and has every other role too
(`.github/workflows/g2.yml`): the Hoptics dashboard as observer, observer + repeater or observer + room server (as on
the M7, with role switching and updates from the page), plain repeater, room server, ESP-NOW bridge, USB companion and
KISS modem. A GPS on its GROVE socket and I2C sensors on its GROVE/QWIIC sockets are found at start in every role.

Its transmit power setting is what the radio feeds the power amplifier, not the output. The pages show what each
setting comes out as, from B&Q's measured table (6 = 26 dBm ... 10 = 30 dBm / 1 W, the US licence-free limit ...
16 = 35 dBm, B&Q's recommended most ... 19 = 36.5 dBm / 4.46 W on US915), ask before going over the licence-free limit,
and every G2 image caps the setting at 19 in the radio driver (`tools/tx_cap.py`): more damages the amplifier. The
amplifier needs a 15 V USB-C PD charger (20 W or more) or 9-19 V DC; on plain 5 V USB it is off. Boosted receive gain
starts off, as B&Q advise. There is no battery reading, so Home shows "DC" where the kits show the battery.

The board on its own, with its small screen or without one, runs the same companion and the same web page as the
kits. Use it with the MeshCore apps over Bluetooth as usual; the web page is extra and off until you turn it on.

- **Wi-Fi name and password go in over USB**, since there is no keyboard: plug the board into a computer and use Set up this radio over USB
  on the Hoptics Download page (or the Wi-Fi box on its Testers page), or open a serial terminal (115200) and send `hx ssid <name>`, then `hx pass <password>`. That saves the network and turns the
  web page on. `hx status` shows the address, the sign-in PIN and the Bluetooth PIN; `hx tz <minutes from UTC>` sets the
  clock's time zone (those pages send your computer's); `hx help` lists the rest.
- **With the 0.96" screen:** click the button to change page (Home, Web page, Radio, Site check, Advert). On the Web page, hold
  the button for a second to turn Wi-Fi and the page on or off; the screen then shows the address and the 6-digit
  PIN. Three clicks make a new PIN. The screen rests after a minute; any press wakes it.
- **Without a screen:** hold the button for a second to turn the web page on (two flashes of the LED) or off (one
  long flash); the LED blinks slowly while it joins Wi-Fi. Three clicks make a new PIN (three quick flashes).
  The Bluetooth PIN is 123456, as on MeshCore's own screenless builds, until you set your own in the app.
- **Internet feed:** the page's browser connects to your region's CoreScope feed by itself once you set
  its server (none is set to begin with: Device tab, Internet feed card; Sacramento Valley's is `scope.sacmesh.org`). To have the
  radio pull it too, as the kits do with More → Connect → Live feed, press "Turn it on on the node" on the page's Device
  tab (Internet feed card), or send `hx feed on` (`hx feed off` to stop, `hx feed server <address>` sets the
  CoreScope server). A server can cover many regions (SacMesh's hears from the Bay Area to Los Angeles): put yours in the
  card's region box, or send `hx feed region SMF` (`SMF,RNO` for two, `all` for every one), and only what that region's
  observers hear comes in. The node reads who they are from the server's observer list, so the filter needs the node's own
  feed on; until the list is read, nothing is shown. Channel messages the radio didn't hear then come into its chats and the page's Messages (not the
  MeshCore app), marked as via internet, and a channel message you send says how many observers heard it. Receive only; it uses more memory and
  power, so it is off until you turn it on.
- **A GPS module on the GNSS connector** (the SH1.25-8Pin one; Heltec's L76K board is the one this is made for, and others
  that send standard NMEA text should work): attach it with the power off, start the node, then use "Turn the GPS module on" on the
  page's Device tab. It is looked for at start only, its speed is found by itself, and it stays off until you turn it on.
  `hx gps` over USB says whether it was found, is on and has a fix (not where it is). While on,
  a receiver such as the L76K draws about 29 mA.
- **A firmware update sent from the web page** waits two minutes for the button: the LED blinks fast (and the screen
  asks); click twice to install, hold to turn it down. Two clicks do nothing else on these boards, so an update can't be
  installed by a press meant for something else. A kit's firmware is refused on a bare board, and the other way round.

## Battery

On a battery, every Hoptics-MC board (but the Station G2, which has no battery reading, and for now the
ThinkNode M9, where it is still to be tested) warns when the cell is getting low and powers itself down near empty
(`AUTO_SHUTDOWN_MILLIVOLTS`, 3.4 V), rather than fading out mid-packet or taking the cell down to where it loses life.
Charge it and press reset to bring it back. Nothing happens to a board on USB with no battery: the node acts only on
readings a working cell could give, only after minutes of them, and only for a cell it has already seen healthy
(`hoptics/hal/hx_battery.h`, with the PC tests in `harness/parse`).

The processor eases off to 80 MHz whenever the screen is dark, which still carries the radio, Wi-Fi and Bluetooth. On
a bare board with no screen at all it stays there.

## Security

What strangers can send the radio (packets over the air, the live feed, a browser on the same Wi-Fi) is treated
as hostile; [SECURITY.md](SECURITY.md) has the rules the code follows and how to report a problem. In short:

- **The web page is encrypted (HTTPS).** The PIN, the sign-in cookie (Secure, HttpOnly) and backups can't be read
  off the Wi-Fi. The certificate is the node's own: check its fingerprint against More → Connect → Web page, or trust it
  once on your phone or computer. If HTTPS can't start, the page stays off. Backups leave private channels' keys out unless you tick
  "Include private channel keys"; restoring a backup without keys keeps the keys already on the node.
- **Wrong PINs lock out only the device that sent them:** five tries, then a minute, doubling up to 15 minutes.
  If 50 wrong PINs arrive within an hour from any mix of devices, sign-in locks for everyone for 15 minutes.
  **Making a new PIN on the radio clears every lock** and signs every browser out.
- **A firmware update from the page installs only after a tap on the radio's own screen.**
- **Names and positions on the map come from signed adverts.** The radio checks each advert's signature before it
  shows a node's name or place, for packets it hears and for the live feed. The web page can't check the adverts
  it gets straight from the feed, so a node seen only that way is marked "unverified".

## How it's built

MeshCore itself is not copied here. The build fetches MeshCore at the commit in `MESHCORE_PIN`, applies the
small `patches/meshcore.patch` (two packet-log hooks for the Live view, access for the on-screen companion
to the same functions the app commands use, two small radio helpers for the site check, and one ThinkNode M9
pin name that clashed with a library), adds the `hoptics/` folder and builds the environments in
`platformio.local.ini`.

- `hoptics/ui/`: the screens (LVGL 9), written against `hx::Model` so they run with demo data on a PC
  (`harness/`) and on every role.
- `hoptics/hal/`: display, touch, keyboard and backlight per board (LovyanGFX).
- `hoptics/net/`: the live feed's connection (a small WebSocket client) and the web page's server.
- `hoptics/web/`: the web page (plain HTML, CSS and JavaScript, no libraries). `tools/make_web.py` gzips it into
  the firmware (the build does this); `tools/make_web.py --preview demo.html` makes a stand-alone demo of it.
- `hoptics/roles/`: one adapter per MeshCore role (companion first).

Every push also runs quick checks on a PC beside the firmware builds: cppcheck on `hoptics/`, the web page's
SHA-256, HMAC, AES and packet decoder against Node's crypto (`node harness/web/core_test.js`), the feed parser
and WebSocket client under ASan/UBSan (`harness/feed/run.sh`), the web server's card paths and JSON reading
(`harness/parse/run.sh`), both parsers fuzzed with libFuzzer (`harness/fuzz/run.sh`), and every screen in every theme rendered by
`harness/build_and_run.sh` (kept as the run's `screens` artifact), with the web page's JSON checked.

## Licence

MIT, see `LICENSE`. Third-party components are listed in `NOTICE.md`. No Meshtastic (GPL) code is
included.
