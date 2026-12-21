# Chasqui: your team on the mesh

Chasqui gives a team a shared picture over the mesh, with no internet, Wi-Fi or server: who is where, who is
moving, who needs help. It is named after the Inca relay runners, who passed messages hand to hand between
waystations. The **Hoptics P4 Console** (CrowPanel 10.1") is the command post. People in the field are
**runners**, on a Hoptics-MC handheld, or on any MeshCore app.

**Status: beta.** Please report problems in the Hoptics Discord.

| | T-Deck Plus | ThinkNode M9, Heltec V4 / V4-R8 kits |
|---|---|---|
| Join, leave, show the team code | yes | yes |
| Status (OK / MOVE / RALLY / OUT), share position | yes | yes |
| NEED HELP, and a teammate's NEED HELP alarm | yes | yes |
| Roll call answer | yes | yes |
| Position beacon | yes | yes |
| Teammates: status, age, hops, distance and direction | yes | yes |
| Markers (see, drop, remove your own) | yes | - |
| Teammates and markers on the map | yes | - |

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

1. Tap **NEED HELP** on the team page.
2. The radio asks first. Tap **Send HELP**, or Cancel.
3. The team is alerted, with your position if the GPS has a fix (without it, the alert still goes).
4. When you're safe, tap **OK**. That clears it for everyone.

When a **teammate** calls for help, your radio wakes, plays the alert tone and shows who it is, how far and which
way, and their note. **Open team** shows them at the top of the list, in red.

## Roll call

When the command post calls a roll call, your radio wakes and asks. Tap **Answer** to send your status (and your
position, if the GPS has a fix). **Later** closes the box; the roll call stays on the team page with its
**Answer** button until you answer. Each roll call takes one answer.

## Position beacon

Off unless you choose. **More > Messages > CHASQUI TEAM > Position beacon**: every 5, 10 or 15 minutes.

- It needs a GPS fix; without one, it tries again a whole gap later.
- When the mesh is busy (more than a quarter of the last minute on air), it waits twice as long.
- It uses airtime: leave it off unless the command post asks for it.

## Markers (T-Deck Plus)

- The team page's **MARKERS** list shows each marker's kind, label, distance and direction, and who placed it.
- **Drop a marker**: pick the kind (rally point, hazard, water, medical, checkpoint, note), add a label if you
  like, and tap **Drop**. It goes at your position, or at the centre of the map without a GPS fix.
- Remove one of **your own** markers with its **X**.
- On the **Map** tab, teammates show as dots in their status colour (green OK, cyan moving, amber rally, red help,
  grey out) and markers as violet tags.

## What goes on air, and when

Nothing is sent unless you tap something, apart from the beacon if you switch it on. On top of MeshCore's own
limits:

- at least 3 seconds between Chasqui messages
- at least 20 seconds between position shares (the beacon counts)
- one answer per roll call

## On a MeshCore phone app

Add a **private channel** with the team's name and its key in hex (the console shows both under Code). Chasqui
lines then show as text starting with `^`. You can type them too, for example `^S OK` for your status, or
`^H - fell at the ford` to call for help. The full list is in the console's `docs/chasqui.md`.
