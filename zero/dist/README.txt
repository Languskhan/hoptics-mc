Hoptics Zero (beta) - Hoptics-MC on the M5Stack Cardputer Zero

Two programs: Hoptics Radio (hoptics-radio) runs MeshCore and drives the Cap LoRa-1262 directly, and Hoptics Zero
(hoptics-zero) is the screens. Nothing else is needed on a stock Zero. Hoptics Radio keeps the node's identity,
contacts and channels in /var/lib/hoptics-radio (private to it) and talks to Hoptics Zero on 127.0.0.1:5000 only.
First time: set your region in More > Radio > Preset. Coming from MeshCoreRPI? The installer stops it and carries
its identity, contacts and channels over; for another MeshCore companion use --import-from <its data folder>.
Logs: journalctl -u hoptics-radio -u hoptics-zero -f

Install:  on the Zero itself (its terminal, or ssh pi@<the Zero's IP address>), with the Zero on Wi-Fi, one line:
            curl -fsSL https://raw.githubusercontent.com/Languskhan/hoptics-mc/main/zero/get.sh | sudo sh
          It downloads the latest build, checks it and installs it (the QR scan's camera tools too). Updates after
          that: ctrl+U in Hoptics. Options go after "-s --", e.g.  ... | sudo sh -s -- --boot launcher
          Without Wi-Fi on the Zero, from your computer (the ":/home/pi" at the end matters: without it scp makes a
          local copy):
            scp hoptics-zero.tar.gz pi@<the Zero's IP address>:/home/pi
          then on the Zero:  tar xzf hoptics-zero.tar.gz && cd hoptics-zero && sudo ./install.sh
          (Ground0 or the stock launcher: see "The home screen".)

As a package (.deb): put hoptics-zero.deb on the Zero, then in its folder
            sudo apt install ./hoptics-zero.deb
          (the ./ matters). apt adds the QR scan's and field flasher's tools too; with no internet, add
          --no-install-recommends. It takes over from an earlier install and keeps your settings, data and the
          radio's identity. The same ctrl+U updates it. What differs from the installer described here:
            which has the screen at boot       sudo hoptics-boot launcher     (or hoptics)
            another companion's identity       sudo hoptics-import <its data folder>
              (only before the radio has its own. To replace one it has: sudo systemctl stop hoptics-zero hoptics-radio,
              then sudo mv /var/lib/hoptics-radio /var/lib/hoptics-radio.old, then import)
            the TV's mode                      sudo hoptics-tv-mode 1080p
            remove it                          sudo apt remove hoptics-zero   (your data and identity are kept)
          Its programs are in /usr/bin and /usr/lib/hoptics-zero. One or the other: the installer won't run over
          the package.

Keys (the Cardputer Zero's printed legends)
  fn + F / X / Z / C   up, down, left, right       OK (Enter)   select / send
  ESC                  back                         TAB          next item
  ESC held 3 seconds   close Hoptics, as ctrl+Q
  My position: More > Location > Pick my position on the map (or type it): the GPS won't change it, and a spot nearby
  keeps your exact one to yourself. Use the GPS again lets go of it. A Chasqui team still gets the real one.
  F / X / Z / C        on any map, without fn: move it up, down, left, right (hold to keep moving)
  I / U                on any map: zoom in / out (sym and + / - too)
  fn + 1..6 (F1-F6)    Home, Map, Live, Nodes, Chats, More
  fn + K (Home)        back to Home                 fn + L / M   page up / down
  fn + U / I           brightness down / up         any key      wakes the screen
  sym + key            the blue symbols (. - : / ? and the rest): hold sym, or tap it once for the next key, twice
                       to lock it on (tap again to unlock)
  ctrl + P             Public channel, ready to type
  ctrl + A             zero-hop advert              ctrl + shift + A   flood advert
  ctrl + R             my contact QR (scan it with the MeshCore app to add this radio)
  ctrl + S             scan a MeshCore contact or channel QR with the camera (asks before adding)
  ctrl + F             field flasher
  Direct chats: Chats > New direct chat, or Delete direct chats (press one twice; the contact stays)
  Channels: Chats > Add or remove channels (or More > Messages) joins a #channel or a private one, and leaves one
  ctrl + E             Reach: who hears you, and where your packets go (see "Reach" below)
  ctrl + G             the Chasqui team page (see "Chasqui" below)
  ctrl + W             RTL-SDR waterfall
  ctrl + D             the TV: Hoptics or the Pi desktop (see "The TV and the Pi desktop" below)
  ctrl + T             the Zero's keys drive the TV dashboard, or come back (see "Using the TV" below)
  ctrl + Q             close Hoptics and go to the home screen (the radio keeps running)
  ctrl + L             refresh the screens: the TV's mode set again and everything drawn again
                       (a TV that changed size makes Hoptics restart to fit it)

All of these are listed in More > Tools too: pick one with OK.

Reach (ctrl+E, or a message you sent: OK on it, then Where it went)
What this radio sent, and every repeater heard passing it on, on a map you can move, zoom and play back (P). Tab goes from
stop to stop, L lists them. From the first page: T sends one flood advert and tells how well this radio gets out (O tests
another one, such as a new repeater), C traces a route you pick and shows how strongly each hop was heard, W who hears you,
V a CoreScope server. With only this radio, Reach shows the repeaters it can hear itself. A server's observers show much
more, but none is used until you pick one: it then sees this Zero's internet address and what is looked up. "maybe" (a hollow
dot on the map) means more than one repeater uses that code. Reach forgets its list when Hoptics closes.

Two radios at once: plug a MeshCore companion board into USB, then add to /etc/hoptics-zero/hoptics-zero.env:
  HOPTICS_ARGS=--radio cap=tcp:127.0.0.1:5000 --radio usb0=serial:/dev/ttyACM0
Its packets show in the Live tab next to the cap's.

Meshtastic at the same time: plug a Meshtastic radio into USB (or use one on Wi-Fi with its network API on) and add
  --radio mt0=mt-serial:/dev/ttyACM0      or      --radio mt0=mt-tcp:<its IP>:4403
Its nodes join the Nodes list and the Map (marked MT), each with its own direct chat (with delivery ticks), its
packets show in Live marked "MT", and its primary channel is the "Meshtastic" chat: read and reply there.

TV dashboard: add --hdmi auto to /etc/hoptics-zero/hoptics-zero.env and restart Hoptics (sudo systemctl restart
hoptics-zero). Plug the TV in before or after: one plugged in later shows the dashboard within seconds. The TV
shows packets per minute (MeshCore and Meshtastic), the noise floor over 24 hours, the most-heard nodes, the
repeaters you hear through, and a live list. It starts from the packet log, so the last 24 hours are there right
away. Add --hdmi-mirror to show the Zero's screens instead.
TV showing only a zoomed-in corner? Some TVs don't offer 1080p to the Zero, so HDMI falls back to a smaller mode
under the 1080p picture (Hoptics says so on the Zero about 8 seconds after the TV comes on). Fix it with
sudo hoptics-tv-mode 1080p (or 720p), then sudo reboot. It backs up the boot line first (cmdline.txt.hoptics-bak);
sudo hoptics-tv-mode auto takes it out again, and plain hoptics-tv-mode shows what's set. The installer's
--tv-mode 1080p does the same. Set before 0.16.11? Run it once more and reboot: the old 1080p setting didn't work on
a TV that lists no 1080p, and it made the Zero think a TV was always plugged in.
Next to each section's title, tabs show unread messages (who from), new nodes and a radio that dropped out (one
set up but never plugged in only says "not connected" in the top line).
Click the unread tab and the Messages page opens on the newest unread chat. Click the new nodes tab and Nodes shows
only the nodes first heard in the last hour (the New filter).
Messages (a tab in the header too): your chats down the left, newest first, and the chosen one's latest lines on
the right. Click a chat to read it; showing it marks it read on the Zero too. Message text shows on the TV, so
anyone in the room can read it. To write, click the box under the conversation and type on any keyboard; Enter sends
(up to 140 characters). With the keys already on the TV (ctrl+T) just start typing. A half-written message stays with
its own chat, and one that can't be sent stays in the box and says why. "Reply on the Zero" opens the chat there instead.

Insights (a tab in the header): two views of three charts each, Mesh and Radio (the buttons next to the title),
updated every 5 seconds. Mesh:
  Relay flow (MeshCore, since Hoptics started, with the log's last 24 hours): who you hear on the left, the
  repeater that passed each packet to you last in the middle ("Direct" when you heard the sender itself), you on
  the right. The wider a band, the more packets went that way. The quietest nodes are joined as "Others" and the
  quietest repeaters as "Other repeaters". "Hash ab" is a repeater Hoptics can't name: it isn't in your contacts,
  or two repeaters share that start of a key. Meshtastic isn't in it: its packets don't say which node relayed them.
  Activity, 24 h: one row per busy node (MeshCore and Meshtastic), one square per hour, this hour on the right.
  The lighter a square, the more was heard from that node (its own packets and what it relayed) in that hour.
  Link quality: each node with a signal of its own, further right the stronger (RSSI, its average), higher the
  cleaner (SNR, its last). Bigger means more packets in the last 24 hours; a diamond is a repeater; the colour is
  how its latest packet reached you (direct, or through 1, 2, 3 or more hops; a repeater that passes packets on
  to you is direct, as you hear it yourself). The axes zoom to the nodes heard.
  The green band (SNR +5 dB and up) is a solid link, amber is usable, and red, under the dashed line, is at the
  edge: that line is the weakest SNR your MeshCore radio's spreading factor can still decode (SF7 -7.5 dB,
  SF9 -12.5 dB, SF12 -20 dB).
Radio:
  Where they are: a scope with you in the middle, north up. Each node heard in the last 24 hours that put a
  position in its adverts sits at its bearing and distance from yours; the rings say how far. It needs your own
  position: the one your MeshCore radio advertises (set it in its settings), or a GPS fix. A position farther than
  300 km is taken as a mistake and only counted. Colours and diamonds as in Link quality.
  Traffic, 24 h: packets an hour, this hour on the right, stacked by how they reached you: heard straight from the
  sender, through one repeater, through two or more (MeshCore by the path a flood took, Meshtastic by the hop count
  it reports). A MeshCore packet sent on a fixed route doesn't say how many hops it took, so it isn't in it. The line
  is the noise floor, the average of that hour's readings.
  Packet mix: what kinds of packets were heard (both radios, the last 24 hours, or as far back as its packet log
  goes if less), the busiest kinds by name and the rest as Other. Beside it three gauges, each against a mark:
    Your transmit time: how much of the last hour your MeshCore radio spent sending, from its own counter, against
    your average since the readings began (Hoptics started, the radio restarted or was swapped, or its stats
    stopped for over 10 minutes: each starts the readings again). It needs 10 minutes of readings. No legal
    limit is drawn: the US 915 MHz band has none for this, and Hoptics doesn't know which rules apply where you are.
    Noise floor: the radio's latest reading against its usual (the middle of the last 24 hours' readings; it
    needs half an hour of readings, and until then there is no mark).
    Time receiving: how much of the last hour the radio spent receiving packets, from its own counter, against
    your average, as for transmit time. Packets only: noise and signals it couldn't decode aren't counted, so it
    is not how busy the channel is. If the radio's firmware doesn't report it, the gauge says so.
  The radar's key, bottom left: diamond a repeater, dot any other node, the colour how it came, bigger a stronger
  signal.

Packets (from any chart): click a part of a chart with the mouse and the Packets page opens on just the packets
behind it, from the last 24 hours, newest first:
  Relay flow: a node on the left (its packets), a repeater in the middle (what it carried to you last; "Direct",
  "Other repeaters" too). Activity: a node's name (its packets and what it relayed), or one square (that hour).
  Link quality and Where they are: a node. Traffic: an hour, or one colour in it (that hour, that way of coming).
  Packet mix: a kind (Other: every kind not named).
  With the keys, OK on a chart opens all of its packets. A node's own page has "Its packets" too.
  Each part of what's shown is a button at the top: click it to drop it and see more. Click a packet for all of it:
  when and by which radio, its kind, who sent it, the signal, whether it was flooded or routed, its path hop by hop
  (each repeater named where Hoptics knows it), its size, hash, the sender's key and position. For packets heard
  since Hoptics started, the bytes too, as they came off the air, with MeshCore's header taken apart (route,
  kind, path, and the advert, message or channel fields that aren't sealed). The buttons under it open the
  sender's page, or the packets from the same node, through the same last repeater, or of the same kind.
  The list stays put while you read it: "N new" at the top brings it up to date. Page up/down or the wheel scroll it.

Chasqui (your team on the mesh, no internet): More > Messages > CHASQUI TEAM creates a team (the Zero is then its
command post, as the P4 Console is) or joins one with its name and code. ctrl+G opens the team page, map first:
  Tab next teammate   Enter what to do for them (on my way, answer, role)   arrows or F X Z C, + -, A for all: the map
  S status   R quick report   P share position   M marker at the cross   L teammates   K markers   G log
  H NEED HELP: a tap asks first, held for 1.5 seconds it goes at once
  O the command post (ops): call the roll, ask again those who haven't answered, status names, quick reports
The TV has it as the Team tab: drag the map, wheel to zoom, click a teammate; the list, the log and every action are
beside it. A call for help shows over the map until someone deals with it.
To take a marker away on the TV: click it on the map or its line in the team log (violet while it is still there), then
Remove, or press Delete. Yours comes off everyone's map; a teammate's is only hidden on this Zero, as only they can
remove it for everyone. With the keys on the TV you can type a name for a marker before OK places it. All of it: docs/CHASQUI.md on GitHub.

Using the TV: the dashboard has five pages, Deck (the overview), Nodes (every node heard in 24 hours), Messages,
Insights and Team, each node has its own page, and every chart opens its packets (Packets, above). Plug a USB mouse into the Zero (or use a Bluetooth one already paired) and click anything: a
tile opens the Nodes page filtered or sorted to match, a name opens that node, a point on a chart shows its time
and counts. The wheel scrolls the Nodes list, the right button goes back. A cursor shows while the mouse is in use and hides after 30 seconds at rest.
Keyboards: ctrl+T on the Zero hands its keys to the TV (the header says "Keys on the TV"); ctrl+T again, or ESC
on the Deck, gives them back. A USB or Bluetooth keyboard works the same way. With the keys on the TV:
  arrows               move the highlight (on a chart: pick a point)
  OK / Enter / Space   open or press the highlighted thing
  ESC / Backspace      back (clears a picked point first)
  Tab                  the next control                PgUp / PgDn   page through a list, or zoom a map
  letters              write a message (Messages), or name a marker being placed (Team)
  Delete               the marker chosen, or the letter after the cursor
  F1 / F2              Deck / Nodes
Other ctrl shortcuts (ctrl+D, ctrl+P, ...) still work while the TV has the keys.
The Nodes page: show All, MeshCore or Meshtastic; sort by Recent, Most heard, Strongest or Name. Zero-hop advert
and Flood advert are there too (a flood needs a second click within 5 seconds, as it crosses the whole mesh).
A node's page: its signal over 24 hours (RSSI and SNR per quarter hour), how it reaches you (MeshCore: direct or
through which repeater; Meshtastic: how many hops), its details, and actions: message it, see it on the map, open
it on the Zero, or reset a MeshCore path.
The node map (See on map on a node's page, or Map on the Nodes page): every node that shares its position, by kind,
hollow when not heard for a day. Drag it, zoom with the wheel, click a node for how far it is, its page and a message.
With the keys: arrows move it, PgUp and PgDn zoom, Tab goes to the next node by distance, ESC lets go.

The TV and the Pi desktop: with --hdmi, the TV is Hoptics' from boot and the Pi desktop isn't started, which also
leaves Hoptics more memory. ctrl+D on the Zero, then OK, gives the TV to the desktop, along with your USB or
Bluetooth keyboard; the Zero's own keys stay with Hoptics. ctrl+D and OK again bring the TV back to Hoptics, which
closes the desktop and anything open in it. Hoptics restarts by itself each time (the radio keeps running). The
desktop keeps the TV until you switch back or the Zero reboots. Over SSH: sudo hoptics-tv desktop, or
sudo hoptics-tv hoptics. To keep the desktop at boot instead, leave --hdmi out: Hoptics then leaves the TV alone.

Themes: Settings > Display > Theme. Eight are the Zero's own: 8-Bit, Containment, Terminal, Rainbow, Waifu, Field Ops,
Bunker and Bluffman. The TV follows the theme picked here, straight away: its colours, picture and (8-Bit, Terminal, Bunker) letters.

Your own wallpaper: Settings > Display > Wallpaper > My picture. Put a PNG named hoptics-wallpaper.png (up to 2560x1600)
on the SD card's boot drive, the one a PC shows when the card is in it (/boot/firmware on the Zero). To change it, replace
the file, pick None, then My picture again.
Favourites: a contact's page has a Favourite button, on the Zero and on the TV. Favourites come first in Nodes, are never
replaced when the radio's list is full, and can be the only ones allowed to ask for your telemetry.

Map: on Wi-Fi, the street map downloads OpenStreetMap tiles as you look at an area and keeps them on the card, so
places you've viewed work offline later (up to 500 MB). Tiles you copy to /var/lib/hoptics-zero/tiles/<z>/<x>/<y>.png
are used first. Map data (c) OpenStreetMap contributors.

Phone app: connect the MeshCore app to this Zero's IP address, port 5001 (not 5000). Hoptics passes its commands
to the radio and the answers back, so the app and the screens use the radio at the same time.
The first time, the Zero asks on its screen whether to let that phone in: OK, or ESC for no (until Hoptics restarts).
It asks again if the phone's address changes. To forget every phone: sudo rm /var/lib/hoptics-zero/app-allowed, then
sudo systemctl restart hoptics-zero.
Every message reaches both: the Zero keeps the last 256 for the app (until a restart), so it gets the ones it missed when it
connects. A channel joined in the app shows on the Zero at once; one joined on the Zero shows in the app after it
reconnects. Off: remove --app-port 5001 --app-lan from /etc/hoptics-zero/hoptics-zero.env.

GPS: read from the cap's GPS on /dev/serial0 (the map shows where you are once it has a fix).
Packet log: every packet heard, one line each, in /var/lib/hoptics-zero/packets/<date>.jsonl (30 days kept).

Field flasher: copy Hoptics .factory.bin builds (from the Hoptics download page) to the Zero:
  scp hoptics-*.factory.bin pi@<zero>:/var/lib/hoptics-firmware/
Plug the board into the Zero's USB, press ctrl+F, pick the build, OK, then OK again to flash. The radios Hoptics is
using are never offered. Needs esptool (sudo apt install esptool).

QR scan: needs the camera, and two programs (rpicam-apps, zbar-tools). If they're missing, ctrl+S offers to install them.
Nothing is added to your contacts or channels until you press OK.

RTL-SDR waterfall: nothing to install. Hoptics brings its own rtl_sdr, built from the RTL-SDR Blog drivers, so the
RTL-SDR Blog V3, V4 and V4 Lite work (Debian's rtl-sdr 0.6 can't tune the V4), as do Nooelec NESDR, generic RTL2832U
and the DVB-T / DAB sticks: 42 USB ids in all. It takes the stick from the TV-tuner driver itself, so a stick plugged in
before the install works without unplugging. To check yours: sudo hoptics-rtl-test -t (it names the tuner: R828D on a
V4, R820T on a V3). If the waterfall still says the stick is busy, unplug it and plug it in again.
Plug an RTL-SDR (RTL2832U) into USB, through a hub with the Meshtastic radio, and within a few seconds the TV's noise
panel becomes a live waterfall 1 MHz wide around the MeshCore radio's frequency. Each packet MeshCore decodes is
ticked at its edges. ctrl+W shows it on the Zero's screen. Settings: --sdr-freq MHz, --sdr-gain dB (40), --sdr-rate
(1024000), --sdr off, or --sdr on for a stick with another USB id.

#alerts: see /etc/hoptics-zero/hoptics-zero.env. Join the channel first (Chats, join #alerts). Off by default.

Updates (ctrl+U)
ctrl+U opens Software update: C checks for a newer Hoptics Zero, I installs it after you confirm with OK. A small
root helper (hoptics-update.service) does the work: it downloads the newest build over HTTPS, checks its SHA-256
and every file name in it, keeps the programs it replaces in /usr/local/lib/hoptics-zero/previous, and runs the
installer, which keeps your settings, data and the radio's identity. Hoptics restarts by itself. What it did:
journalctl -u hoptics-update. A Zero installed before 0.11 needs this installer run once to get the updater.

The home screen (the M5Stack launcher or Ground0)
Hoptics is in the home screen's list of apps. ctrl+Q (or ESC held for 3 seconds) closes Hoptics and goes to the home screen; pick Hoptics there
to come back. The radio keeps running either way, so the node stays on the mesh and the phone app stays connected.
At boot Hoptics has the screen. To have the home screen at boot instead (Hoptics opens from it), run the installer
with --boot launcher; --boot hoptics puts it back. Updates keep your choice.
The start-up splash: one of four short animations, picked at random at every start, in place of the M5Stack logo that
Linux shows while it starts (the stock logo stays when the home screen has the screen at boot). To keep the stock one
with Hoptics: sudo systemctl mask hoptics-splash
Your own splash: Settings > Display > Start-up splash. Pick one animation for every start, or My picture: put a PNG
named hoptics-splash.png on the SD card's boot drive, the one a PC shows when the card is in it (/boot/firmware on the
Zero). 320x170 fits exactly; other sizes, up to 2560x1600, are made to fit. My picture is shown at power-on too. To change
it, replace the file, pick another splash, then My picture again.
The first picture, at power-on, comes from the Zero's firmware, before Linux. The installer puts Hoptics' picture there
too, when Hoptics has the screen at boot. sudo hoptics-logo stock puts the M5Stack logo back, and updates then leave it;
sudo hoptics-logo hoptics changes it again. Removing Hoptics puts the stock one back.
MeshZero (the stock Zero's Meshtastic service on the cap) is turned off at install: only one program can drive the
cap's radio. Whatever starts MeshZero later (Ground0's M key, or by hand) stops Hoptics Radio cleanly instead
of fighting over the radio; opening Hoptics starts Hoptics Radio again and stops MeshZero.
Ground0: the installer points Ground0's radio switch at Hoptics Radio (radio_unit=hoptics-radio.service in
~/.config/ground0/settings, unless you've set one), so the MESH/FREE chip shows Hoptics Radio, and radio apps from
the Store (MeshCore, CardMesh and the rest) get the cap when they open and give it back to Hoptics Radio when they
close. Installed Ground0 after Hoptics? Opening Hoptics from Ground0 once sets it up; Ground0 uses it from its next
start. Apps that need MeshZero itself (1999 Online) won't find it while Hoptics is installed.

Going back to the stock Zero: sudo hoptics-zero-uninstall. It removes Hoptics, turns MeshZero back on if Hoptics
turned it off, and gives the home screen back. The radio's identity (/var/lib/hoptics-radio) and Hoptics' data
(/var/lib/hoptics-zero) are kept, so installing again brings the same node back; delete them yourself to wipe them.
