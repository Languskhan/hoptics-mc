# Testing Hoptics-MC

Hoptics-MC is in public beta. Thank you for trying it. This page covers installing it, updating it, going back to stock
MeshCore, what to try, and how to tell us when something is wrong.

## Boards

| Board | Screen | Typing |
|---|---|---|
| LilyGO T-Deck / T-Deck Plus | landscape, touch | keyboard and trackball |
| Elecrow ThinkNode M9 | landscape | keys (see below) |
| Heltec V4 Expansion Kit | portrait, touch | on-screen keyboard (tap a text field) |
| Heltec V4-R8 Expansion Kit V2 | portrait, touch | on-screen keyboard (tap a text field) |

Use Chrome or Edge on a computer, and a USB data cable (some cables only charge).

## First install

Open the Hoptics-MC page of the [Hoptics website](https://languskhan.github.io/hoptics-mt/mc-test/) in Chrome or
Edge, plug the radio in, pick your board, choose **Install** and let it **erase** the radio. (Without the website:
flash the `.factory.bin` for your board from the [latest release](https://github.com/Languskhan/hoptics-mc/releases/latest)
at address 0x0 with the [ESP web tool](https://espressif.github.io/esptool-js/), erasing first.) Erasing removes its MeshCore identity (keys), contacts, channels
and settings, and it starts as a new node. To keep an existing MeshCore identity, export its private key in the
MeshCore app first and import it afterwards.

If the browser doesn't see the radio, put it in download mode: T-Deck, hold the trackball down while you plug it
in; Heltec, hold the BOOT button while you plug it in.

After it starts:

1. **More → Radio**: pick your country's radio band, then your mesh's preset (Sacramento / Foothills is listed as
   **SMF**). Your mesh not listed? Ask its people for frequency, bandwidth and SF, and enter them under Custom radio.
2. **More → System**: set your time zone.
3. **More → Connect**: pair the MeshCore app with the PIN shown there, if you use it.

## Updating

On the website choose **Update** (it writes the app only), or, with the web page on, use Web page → Device →
Firmware update with the `.update.bin` from the release. Your keys, contacts, channels, chat history, saved repeater passwords
and screen settings all stay.

## With Launcher (T-Deck Plus, ThinkNode M9, Heltec V4-R8 kit V2)

[Launcher](https://github.com/bmorcelli/Launcher) keeps several firmwares on one radio and starts the one you pick.

1. Back up first (Web page → Device → Backup, and export the private key in the MeshCore app): putting Launcher on
   the radio erases what is on it.
2. Put Launcher on the radio with its [web flasher](https://bmorcelli.github.io/Launcher/webflasher.html).
3. Copy your board's **`.launcher.bin`** from the release to a FAT32 microSD card, open Launcher (click the trackball on its start
   screen), choose **SD**, the file, then **Install**.

It is the same firmware as the `.factory.bin`, with its saved data in a place of its own, so another mesh firmware
installed beside it can't erase it. Two things differ from a normal install: updates come from Launcher (choose
**Update** for the newer `.launcher.bin`; your settings stay), not from the web page, and there is less room on the
radio itself (about 448 KB), so keep a microSD card in for saved map tiles.

To leave Launcher, install Hoptics from the website as usual and let it erase.

## Going back to stock MeshCore

Flash any firmware from [flasher.meshcore.io](https://flasher.meshcore.io), and let it erase when it asks, so the
radio starts clean.

## ThinkNode M9 keys

Arrows move, OK opens, Back goes back. From the left on the top row:

- **Message bubble**: Chats.
- **House**: Home.
- **Second bubble**: the Public channel, ready to type.
- **Map**: the live map.
- **GPS pin**: send an advert to your neighbours. Hold it to send one across the whole mesh.

On the T-Deck and the M9, Left from a page moves onto the menu down the left side; Up and Down pick a page.
On the Heltec kits, the user button is Back.

## What to try

- Send and receive in a channel and a direct message, with emoji. Restart the radio and check that the chats
  are still there.
- **Tap or hold a message** (or press OK on it with the trackball or keys; Up from the empty message box moves
  onto the messages): when it was sent, the channel, how many repeaters it came through and its signal, or for yours
  whether it was delivered and how fast. Try **Reply** (puts `@[Name]` in the message box), **Private**, **Node
  info**, **Send again** and **Delete**.
- Tap a new message's pop-up to jump to that chat; with a keyboard, **R** (outside a text box) opens the chat the
  last message came in on. A half-typed message stays with the chat it was typed in.
- Tap each number on Home for its detail screen.
- **Nodes → find one**: with a keyboard just start typing a name (or the start of a key); without one, tap **Find**.
  Enter opens the first match, Backspace with nothing typed (or Back) closes the search. The list itself shows the
  newest 120; the search covers every contact.
- **Chats on the T-Deck and the M9** use the whole screen: the title bar has the battery, the clock and how many other
  messages are waiting. The arrow, Left, or Backspace in an empty message box goes back.
- **Map**: with a GPS fix (or a position set in the app), watch packets travel along their routes.
- **Nodes → a repeater you run → Manage**: log in with its admin password. Check its status, the nodes it hears,
  read its settings, and send `ver` from the console. Change something harmless, such as the advert interval,
  and change it back.
- **More → Connect → Wi-Fi**: find your network and connect. Then look at the map: the streets fill in as you move around.
- **More → Connect → Live feed** (needs Wi-Fi): turn it on and watch the map draw routes across the region. Messages on
  your channels that only the observers heard show "via internet". Send on a channel and the bubble says how
  many observers heard it.
- **Reach:** set a server for your area (More → Connect → Live feed), then More → Reach. Send a channel message and open it
  under Packets: the map should replay its trip, and the feed should come back within half a minute of leaving Reach. Try
  Test, Hears and Trace, then the Reach tab on the web page. Note the free memory on the page's Device tab before and
  after, above all on the Heltec V4 kit. Without a server, Packets should still show who repeated what you sent.
- **Feed region:** on a server that covers several regions, save yours (web page: Device → Internet feed → Save region; USB:
  `hx feed region SMF`; kits: More → Connect → Live feed). `hx status` should show the region and how many observers it has,
  and only messages those observers heard should arrive. A code nobody uses (`hx feed region ZZZ`) should say so and show
  nothing; `hx feed region all` brings everything back. Leave it on for over 3 hours once: the list is read again then.
- **Bare Heltec V4 / V4-R8 (Lite):** with the web page up, Device tab → Internet feed → "Turn it on on the node" (or
  `hx feed on` over USB; `hx status` shows how it stands). Check that a channel message only the observers heard
  shows in Messages as via internet, and that a sent one says how many observers heard it. Then turn it off again.
- **More → Connect → Web page** (needs Wi-Fi): turn it on, open the address it shows on a phone or computer on the same
  Wi-Fi, and sign in with the PIN. Try each tab, the line-of-sight tool between your radio and a repeater, and
  "Download the device log". Press **New PIN** on the radio and check the browser has to sign in again.
- **Web page → Messages**: send on a channel from the browser. It goes out from the radio and shows in the
  radio's own chat too.
- **Web page → Device → Firmware update**: choose the newest `.update.bin` for your board and install it. The
  radio restarts into it "on trial" and keeps it after a healthy minute; if it doesn't start properly it goes
  back to the build it had. Updating over USB afterwards works as before.
- **Web page → Device → Offline map tiles**: send a folder of `zoom/x/y.png` tiles (for example from Mobile
  Atlas Creator, from a tile source that allows keeping tiles offline) and check the radio's map shows them
  with Wi-Fi off.
- **City locator** (T-Deck Plus, ThinkNode M9, V4-R8 Kit V2, with GPS on): put your state's file, renamed
  `cities.bin`, in the card's top folder (or upload it on Web page → Files), restart and go outside. Within about a
  minute of a fix: a "Now in ..." pop-up and the place in the status bar; Home → this radio shows **Place**, and the
  web page's Overview shows it too. Walk or drive across a boundary: the name changes about 20 s later, and goes back
  to the node's name outside every place. Things to try: no card ("Needs a microSD card"), no file ("Put cities.bin
  on the card"), a file that isn't one (a renamed photo: "isn't a city file", and nothing else breaks).
- **microSD card** (T-Deck Plus, ThinkNode M9, V4-R8 Kit V2; FAT32, put in with the radio off): the start-up log
  says `sd: card mounted`. Then:
  - **Web page → Files**: open folders, make one, upload a few files (and one big one, tens of MB), download one
    and compare it, delete a file and an empty folder. A folder with something in it can't be deleted.
  - **Map** with Wi-Fi on: the streets fill in as before; More → Location says they are saved on the card, and
    `hoptics/tiles` appears on it. Copy a Meshtastic map pack (`maps/<style>/z/x/y.png`) or a MeshCore one
    (`tiles/z/x/y.png`) onto the card, restart, and check the map shows it with Wi-Fi off.
  - **Web page → Device → Offline map tiles**: the tiles go to the card.
  - After a few minutes, `hoptics/logs/hoptics.log` is on the card. **More → System → Device log** and the web
    page's **Download the device log** each leave a `report-...txt` there too. Open them: no messages, names,
    positions, network names or addresses.
  - **Web page → Device → Backup → Back up now**: a file downloads and one appears in `hoptics/backup`. On a
    second radio (or after deleting a contact and a channel), restore it, from the file or from the list of
    backups on the card, and check the contact and the channel come back. Try **Settings** only on a radio you
    can fix by hand: it sets the radio too.
  - The map, the web page and the radio itself keep working smoothly while files go up and down.
  - Take the card out (radio off) and check everything works as before without it.
- **More → Display → Distances / Clock**: kilometres or miles, 24-hour or 12-hour. Check a node's page, the map's scale
  and rings, a chat and the lock screen.
- **Screen off (T-Deck)**: let the screen time out, then wake it with a key, the trackball and a touch. It should come
  straight back, with no flash, stripes or stale picture. With the lock screen on, rolling the trackball only wakes
  it; a key, a click or holding the screen unlocks, and left locked it goes dark again after 15 seconds.
- **More → Display → Sound**: pick a message sound and set the volume (each change plays it). Have someone send you a
  message: it should chirp. The T-Deck plays through its speaker; the M9 and the Heltec kits use their buzzer.
- **More → Display**: try a wallpaper, the lock screen (it shows when the screen comes back on; a key or a long
  press opens it) and Large chat text.
- **More → Display**: change the theme, brightness and screen timeout. Restart and check they stay.
- **More**: the quick switches (tap flips, hold opens the page), the summaries on the six categories, and a
  preset change asking **Apply radio change?** (Cancel leaves the radio as it was). Back, Left or More again
  returns to the six.
- Leave it running overnight on USB.

## Testing the site check ("do I need a filter?")

The site check is being tested, and it gets better with every report. It only listens: nothing is transmitted for it.

1. **Put the node where it lives**, on its own antenna and coax, and leave it on for a day. The noise floor is built
   up over 24 hours, and after a check the node keeps watching 860-960 MHz for 24 hours (a few points a minute).
2. **Run the check**: More > Radio > Site check on a colour screen, the Site check page on a bare Heltec (hold the
   button), or the **Site check** tab on the node's web page.
3. **On the web page's Site check tab**, under **Help test it**, describe your setup (for example "roof mast 20 ft,
   5 dBi, LMR-400"), pick whether a filter is fitted, and type its make and model if there is one.
4. **Save test report** downloads a small file. Post it in **#site-check-tests** on the
   [Hoptics Discord](https://discord.gg/sPsYFkdVFq), with a line on where the node is (a town or area is plenty) and
   anything nearby (cell tower, water tower, pager or radio site).
5. **Run it again the next day** and post that one too: by then the 24-hour watch has swept the whole band many times,
   so the answer is fuller.

**Trying a filter?** That is the most useful test of all:

1. Save a report with no filter, and write down the SNR of two or three repeaters you hear (Nodes or Live page).
2. Fit the filter, keep everything else the same, and leave it a day.
3. Save a report at about the same time of day, with the filter picked and named, and note the same repeaters' SNR.
4. Post both reports and both sets of SNR together, and type the setup text the same way both times.

**What's in the file:** the check's numbers (noise floor over the day, amplifier and gain tests, the scan), your
board, firmware and radio settings (frequency, bandwidth, spreading factor, power), and what you typed. No node name,
keys, position, contacts or messages.

For the maintainers: save the files into one folder and run `python3 tools/sitecheck_reports.py FOLDER --csv out.csv`
for a summary (per board: how the floor compares with physics, the amplifier test, verdicts, signals found,
before/after pairs).

## Testing map packs (new)

A map pack puts a whole region's map on the card, so the map works with Wi-Fi off. Full instructions, including
where to download one, are in [Map packs](MAPPACKS.md). In short:

1. **Get a pack** for your area from <https://download.tiles.coalition.space/bundles> (a US state is a few hundred
   MB and goes to street level).
2. **Put it on a FAT32 card** as `/<name>.pmtiles`, or at `/maps/<name>/<name>.pmtiles` as the bundles ship it.
   Cards over 32 GB are usually exFAT and must be formatted FAT32 first.
   - **T-Deck Plus, V4-R8 Kit V2:** radio off, card out, copy it across, card back in. Any size.
   - **ThinkNode M9:** the card is built in, so upload it on the web page's **Files** tab over Wi-Fi. Start with a
     small pack (tens of MB): the card bus tops out at 4 MHz, so a state-sized one takes a long time.
   - **Cardputer Zero:** copy it into `/var/lib/hoptics-zero/tiles/` on its card.
3. **Start the radio and open the map.** Above the scale bar it should name the pack and its zoom levels, e.g.
   `alabama  z0-15`.

Worth trying, and worth reporting either way:

- **Turn Wi-Fi off and pan around your area.** The map should keep drawing, everywhere in the pack.
- **Zoom all the way in and all the way out.** With Wi-Fi off it should stop at the pack's own levels and say so,
  rather than showing empty squares.
- **Look somewhere the pack does not cover.** The line should say it doesn't cover there, and the zoom should move
  freely again.
- **How long a pack takes to start up**, and whether panning feels slower than the old folder tiles.
- **A big pack** (several hundred MB and up) on a slow card: does the map stutter?
- **On the M9**, how long a pack of a known size takes to upload on the Files tab — that number is worth having,
  since nobody has measured it yet and it decides what size to tell people to use.
- **Anything odd in the log** when the pack is opened.

If a pack will not load, the same line turns amber and says why in a few words; the log has the longer version.
Post that line, the pack's file name and where you got it.

## Reporting a problem

Post it in **#bug-reports** on the [Hoptics Discord](https://discord.gg/sPsYFkdVFq) (one post per problem), or open a
GitHub issue. Say which board and build, what you did, and what happened. A photo of the screen helps. Then attach its log:

1. Plug the radio into a computer and open the install page in Chrome or Edge.
2. Press **Connect**, pick the radio, then **Logs & Console**.
3. On the radio, **More → System → Device log → Send the log to USB**. (Or press **Reset device** on the page: the radio
   prints the last session's log each time it starts.)
4. Press **Download logs** and send the file.

With the web page on, **Device → Download the device log** in the browser gets the same file without a cable.

The radio keeps its last three sessions on its own flash, so this works even if the problem happened hours ago or
the radio restarted since. After a crash, the next start adds where it crashed (task, address and backtrace).
The log has no messages, names, positions, network names or passwords in it.

What the lines mean:

- `start 8/8 running` means it started; a start that stops early names the step, and the next start says
  `the last start stopped after '...'`.
- Every 10 seconds (every 5 minutes in the kept log) it prints how long it has been up, its free memory and how the
  GPS is doing. If the free memory keeps falling over hours, that is worth reporting.

## Known limits

- Emoji are drawn in one colour (the text colour).
- The Heltec V4 Expansion Kit has 2 MB of PSRAM; very busy meshes are better on the V4-R8, T-Deck or M9.
- The live feed only shows what the region's observers hear, a few seconds late, and only on the radio and its web
  page (not in the phone app). It is receive only.
- Only the companion role so far: repeater, room server and observer builds are planned.
- Map packs: one at a time. With more than one `.pmtiles` on the card, the first found is used.
- microSD cards: FAT32 only (this Arduino core has no exFAT: format cards over 32 GB as FAT32). The card runs at
  4 MHz for now (the V4-R8 kit's card only read reliably that slowly), so big uploads take a while. Put a card in
  or take it out with the radio off; the ThinkNode M9's card is built in, so files go on it over Wi-Fi
  (web page, Files tab). The Heltec V4 Expansion Kit has no card slot.
