# Chasqui: your team on the mesh

Chasqui gives a team a shared picture over the mesh, with no internet, Wi-Fi or server: who is where, who is
moving, who needs help. It is named after the Inca relay runners, who passed messages hand to hand between
waystations. A **command post** leads the team: the **Hoptics P4 Console** (CrowPanel 10.1"), **Hoptics Scope**, or a
**Cardputer Zero** (below). People in the field are **runners**, on a Hoptics-MC handheld, a Cardputer Zero, or any
MeshCore app.

**Status: beta.** Please report problems in the Hoptics Discord.

| | T-Deck Plus | ThinkNode M9, Heltec V4 / V4-R8 kits |
|---|---|---|
| Join, leave, show the team code | yes | yes |
| Status (OK / MOVE / RALLY / OUT), share position | yes | yes |
| Quick reports (one tap, with your position) | yes | yes |
| NEED HELP, and a teammate's NEED HELP alarm | yes | yes |
| "Help is coming": who answered your call | yes | yes |
| Roll call answer | yes | yes |
| Position beacon (smart, or every 5, 10 or 15 minutes) | yes | yes |
| Teammates: status, age, hops, distance and direction | yes | yes |
| Markers (see, drop, remove your own) | yes | - |
| Teammates and markers on the map | yes | - |

The **Cardputer Zero** (Hoptics Zero 0.15.6 and later) has all of it, and the command post: see "On the Cardputer Zero".

The bare Heltec boards, the RC32 and the Station G2 (Hoptics-MC Lite) don't have Chasqui on the radio. They can
still take part through the MeshCore phone app (see the last section).

## How it works

- A team is a **private MeshCore channel**. Its key is a random 128-bit number made by the command post.
- The **team code** is that key, written as 26 characters: `XXXX-XXXX-XXXX-XXXX-XXXX-XXXX-XX`. Dashes and spaces
  don't matter, lower case is fine, and O reads as 0 and I or L as 1.
- Every Chasqui message is one short line of text on the team channel, starting with `^`. MeshCore encrypts it
  with the team key, and adds your node's name.
- **Anyone with the code can read the team's messages and send as any name.** Share the code the way you would
  share a radio password: in person, or over a channel you trust.

## Join a team

1. Get the **team name** and **team code** from the command post (on the console: Chasqui > Code).
2. On the handheld: **More > Messages > CHASQUI TEAM**.
3. Type the team name and the code, then tap **Join team**.
4. The team page opens. Set your status to tell the command post you're on.

Joining adds the team's channel to the radio. It also shows under **Chats** as "Team: <name>", where Chasqui
lines read as words (for example `[Chasqui] Position 38.70120,-121.18050 · MOVE`), not codes.

**To pass the code on:** More > Messages > CHASQUI TEAM > **Code** shows it. Tap again to hide it.

**To leave:** More > Messages > CHASQUI TEAM > **Leave**, then confirm. The team's channel is removed from the
radio, and you need the code to join again.

## Quick reports

The team page has a **QUICK REPORTS** card: one tap sends a short report with your position (if the GPS has a fix),
for example **Need water**, **At checkpoint** or **Hazard here**. It shows on the command post's map and ops log,
and on your teammates' radios under your name (and on the T-Deck Plus map as a pin). Remove your own pin with its
**X** in the markers list, as with a marker.

Every radio starts with the same eight: I'm here, At checkpoint, Need water, Need medic, Hazard here, All clear,
Running late, Heading back. The command post can give the team its own (Setup > Quick reports on the console), and
your radio picks them up from the team channel.

## Your status

Open the team page from the **CHASQUI TEAM** card on Home (or More > Messages > CHASQUI TEAM > Open the team page).

- Tap **OK**, **MOVE**, **RALLY** or **OUT**. One tap sends it to the team.
- Tap **Share position** (Position on the Heltec kits) to send your GPS position with your status. It needs a GPS
  fix.

### The team's own button names

The command post can rename OK, MOVE, RALLY and OUT, and add up to three more buttons (S1, S2, S3), for example SAFE,
EN ROUTE, AT CP, STAGING. Your radio picks the names up from the team channel and keeps them. Only the command post
can change them. Names of 8 letters or fewer per word fit best on the buttons. NEED HELP always stays NEED HELP.

## NEED HELP

1. Tap **NEED HELP** on the team page. The radio asks first: tap **Send HELP**, or Cancel.
   Or **hold NEED HELP for 1.5 seconds**: it goes at once, without the question.
2. The team is alerted, with your position if the GPS has a fix (without it, the alert still goes).
3. **YOUR CALL FOR HELP** opens at the top of the team page. When the command post answers, it says so ("Ridge Base
   has your call"), and so does a teammate on the way ("Kai is on the way"). Your radio beeps and wakes for each.
4. Until someone answers, the radio sends the call again every 30 seconds, three times at most (switch this off
   under More > Messages > CHASQUI TEAM > **Repeat NEED HELP**).
5. When you're safe, tap **OK**. That clears it for everyone.

From 0.3.18 (Hoptics Zero 0.16.16): the call never waits for the gap between messages, and if the radio is too busy to take it, it keeps trying
until it goes. A radio that restarts during your call carries on with it. **OK** goes twice more by itself, so a lost one
doesn't leave you red on someone's screen.

When a **teammate** calls for help, your radio wakes, plays the alert tone and shows who it is, how far and which
way, and their note. **Open team** shows them at the top of the list, in red. If their call itself got lost, the next
message that says HELP (a position, a status, an answer) sounds it instead.

## Roll call

When the command post calls a roll call, your radio wakes and asks. Tap **Answer** to send your status (and your
position, if the GPS has a fix). **Later** closes the box; the roll call stays on the team page with its
**Answer** button until you answer. Each roll call takes one answer.

The command post can **ask again** only those who haven't answered: if that's you, the box comes back. Under
More > Messages > CHASQUI TEAM, **Auto-answer roll calls** answers a roll call by itself after a minute (off unless
you switch it on), and up to 20 seconds more, so a whole team doesn't answer at the same moment.

When you join, the command post answers your first message: "The command post hears you".

## Position beacon

Off unless you choose. **More > Messages > CHASQUI TEAM > Position beacon**: **Smart** (when you've moved 150 m,
at most once a minute, and every 15 minutes when you stay put), or every 5, 10 or 15 minutes.

- It needs a GPS fix; without one, it tries again a whole gap later.
- When the mesh is busy (more than a quarter of the last minute on air), it waits twice as long.
- It uses airtime: leave it off unless the command post asks for it.

## Markers (T-Deck Plus)

- The team page's **MARKERS** list shows each marker's kind, label, distance and direction, and who placed it.
- **Drop a marker**: pick the kind (rally point, hazard, water, medical, checkpoint, note), add a label if you
  like, and tap **Drop**. It goes at your position, or at the cross on the map: move the Map first so the cross is where
  you want it, then pick **At the cross on the map**.
- Remove one of **your own** markers with its **X**. You can have 16 at once.
- When the list is full (32), the oldest marker of whoever placed the most goes, never one of yours.
- On the **Map** tab, teammates show as dots in their status colour (green OK, cyan moving, amber rally, red help,
  grey out) and markers as violet tags. A hollow dot with an age is an old position (15 minutes or more): where they
  were, not where they are.

## What goes on air, and when

Nothing is sent unless you tap something, apart from the beacon if you switch it on. On top of MeshCore's own
limits:

- at least 3 seconds between Chasqui messages
- at least 20 seconds between position shares (the beacon counts)
- one answer per roll call

## On the Cardputer Zero

The Zero can be a runner or a command post, on its own screen and on the TV (HDMI).

**Start or join a team:** More > Messages > CHASQUI TEAM.

- **Create a new team:** type a team name, no code. The Zero makes the code and is the command post. **Code** shows it
  for the others (and the key in hex, for a MeshCore phone app).
- **Join team:** the name and code from another command post. The Zero is a runner; switch **Command post** on to help
  lead the team as well.

**The team page:** Home > CHASQUI TEAM, or **ctrl+G**. The map comes first, with one key for each action:

| Key | |
|---|---|
| Tab | the next teammate (whoever needs help first); the map follows |
| Enter | what you can do for them: **I'm on my way**, answer their call, their role |
| arrows (or F, X, Z, C), + and -, A | move, zoom, show the whole team |
| S, R, P | your status, a quick report, share your position |
| M | a marker at the cross on the map, with a label if you like |
| L, K, G | teammates, markers (X removes yours from everyone's map, and hides a teammate's on this Zero; **Clear all markers** is the last line), the team log |
| H | **NEED HELP**: a tap asks first; hold it for 1.5 seconds and it goes at once |
| O | the command post (Ops): call the roll, ask again, the status names, the quick reports, the log, the markers |

**Clear all markers** (K, or O > Markers) takes yours off everyone's map, one message each, and hides the others' on this
Zero. A hollow dot with an age is an old position: where they were, not where they are.

**On the TV:** the **Team** tab. Drag the map, zoom with the wheel, click a teammate. The team and its log are beside
it and the actions under it (NEED HELP always asks there). With ctrl+T the keys work it too: OK on the map, then the
arrows move it, PgUp and PgDn zoom, TAB goes to the next teammate or marker, ESC lets go.

To take a marker away, click it on the map or click its line in the team log (violet while the marker is still there),
then **Remove**, or press Delete. It asks first. Your own comes off everyone's map. A teammate's is only hidden on this
Zero: the mesh lets nobody but its owner remove it for the whole team. While a marker is being placed, type a name for it.

**As a command post** it follows the P4 Console's rules, line for line on the air:

- It tells each new runner once that the command post hears them, and sends the team's own status names and quick
  reports with it if it created the team (10 minutes apart at most). These go one by one, 10 seconds apart, so what you
  send never waits behind them.
- One roll call a minute; **Ask again** (at most every 30 seconds) names only those who haven't answered.
- At most 10 messages a minute, 1 second apart, and 3 seconds between your own.
- Only the command post that created the team sets the status names and quick reports.
- With other command posts on the team, the latest roll call is the one that counts, whoever called it.
- Without a GPS fix its position is the one set on its radio, as a command post needn't move.
- Roles, markers and the roll call's number are kept across a restart. The log of each day is in
  `/var/lib/hoptics-zero/chasqui_log/` (UTC; not written with `--no-log`).

## On my way

When a teammate calls for help, a Cardputer Zero can tell them **you're on the way** (`^K ENRT`). Every radio on Chasqui
v2 shows it to them as "Rosa is on the way".

## On the radio's web page

Signed in to the radio's web page (More > Connect > Web page), the **Team** tab shows the same team page: your
status buttons, Share position, NEED HELP (it asks first) and who answered it, the roll call with **Answer**, the
quick reports, your teammates with their distance and direction, the markers (drop one at your position or pick its place on the map, remove your
own), and the beacon, Auto-answer and Repeat NEED HELP settings. Joining, leaving and the team code stay on the
radio's screen: the code never goes to the page.

The P4 Console's web dashboard has a **Chasqui team** card for the command post (see the console's `docs/chasqui.md`).

## A command post on the Hoptics dashboard (ThinkNode M7, Station G2, RC32, bare Heltec V4)

The observer and repeater dashboard (`http://<node>/hoptics`, dashboard 0.6.8 and later) has a **Team** tab that makes
the node a command post. These boards have no team screen, so the team is made or joined on the page: **Create**
gives a code for the radios, or **Join** takes a code from a radio or the console. Then:

- runners and markers on the **Live map** tab too, from dashboard 0.7.6: tap one for its status, age and hops, or untick
  **Team** to hide them
- runners on a map and in a table: status (with the team's names for it), last heard, position, signal and roll call
- calls for help at the top, with **Answer** (`^K ACK`), who is on the way, and the nearest teammate and medic
  (roles: Runner, Lead, Medic, Sweep, Driver, kept in the browser)
- **Roll call**, then **Ask again** for those who haven't answered
- **Share position** (the node's own), markers dropped by coordinates or a click on the map (remove your own)
- **Team setup** (the creator only): the status buttons' names and the quick reports, sent as on the console
- new runners get "the command post hears you" while the page is open, and the team's setup (10 minutes apart at most)
- the ops log, and a TEAM lamp and a beep for a call for help or a medic request

The team code is kept in that browser only, like the dashboard's hashtag channels: the node never stores it and
gets it only with each line it sends (one at a time, 6 s apart). The page follows the team while it is open, and
catches up from the node's last 1024 packets when it opens again; it is admin only, and viewers never see it. A
**mesh link** that carries channel messages carries the team's lines too (still encrypted), so only link to a mesh
you'd share the team's airtime with.

## On the radio's web page

From Hoptics-MC 0.3.15 the web page's **Map** has a **Team** layer while the radio is on a team: teammates in their
status colour, a red ring round anyone who needs help, and the team's markers. Tap one for its status, age and hops.
From 0.3.17 its diamond button places a marker: tap the map, pick the kind and a label, then send it.

A radio keeps the markers it placed across a restart (from 0.3.17), so it can still remove them from everyone's map.
Teammates' markers aren't kept: only a command post on the Cardputer Zero keeps those.

## Planned

- M9 as a Chasqui command post (create a team, roll call, ask again, ACK help, roles, markers, ^L/^U settings): planned.
  Needs chasquiPost() true on the M9 and the chasqui_post save file.

## Radios on older firmware

Hoptics-MC 0.3.5 and the P4 Console 0.5.2 add quick reports (`^Q`), the team's list of them (`^U`), answers to a
call for help and "heard you" (`^K`) and roll call again by name (`^R 12 Kai,Lena`). A radio on an older version
keeps working on the same team: it shows those lines as plain chat, and the rest (status, position, help, roll
call, markers) works as before. Update every radio on the team for the full picture.

## On a MeshCore phone app

Add a **private channel** with the team's name and its key in hex (the console shows both under Code). Chasqui
lines then show as text starting with `^`. You can type them too, for example `^S OK` for your status, or
`^H - fell at the ford` to call for help, or `^Q WATER -` for a quick report. The full list is in the console's
`docs/chasqui.md`.
