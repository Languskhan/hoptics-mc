# Hoptics M7

Firmware for the Elecrow ThinkNode M7 (ESP32-S3, LR1110, Ethernet + PoE): a MeshCore observer and repeater
with the Hoptics dashboard at `http://<node-ip>/hoptics`.

## What it adds

- Dashboard: overview with repeater health (0-100), graphs you can click into, live map, neighbours,
  packets with full decoding, insights, MQTT status, settings advisor and console
- Mesh-impact warnings based on what the node hears at its spot
- 30 days of 5-minute history, kept on flash so it survives restarts and updates
- Role switching (observer, repeater, room server, companion, KISS) and one-click updates
- Discord alerts (optional): quiet repeaters, daily summary, new nodes
- Chat tab: read and send Public and hashtag channel messages as this node; tap a name or type @ to mention someone (`@[Name]`, like the apps)
- Direct messages (off until you turn them on): a second chat identity beside the repeater that people add from its advert; DMs with delivery receipts, direct paths and retries, up to 16 saved contacts
- Regional map: point it at your area's CoreScope analyzer on the System tab (off by default) to name repeaters on the map and in packet paths
- Overview links to this node on your CoreScope and the MeshCore map (LetsMesh and MeshMapper open their main pages)
- Discord alert when the spot changes from one day to the next: more repeaters heard well, a busier channel, or a louder noise floor
- Hold the button 5 s for the setup hotspot (open Wi-Fi, ends after 10 idle minutes); Ethernet first with Wi-Fi as backup, and back to Ethernet about 10 s after the cable works again (the switching comes from the base firmware and runs while MQTT is on)
- Status LED (green): short blip every 3 s online, slow blink offline, fast blink while the setup hotspot is on, solid while the button is held
- Trace route on the Neighbours tab: out through the repeaters you list and back, with the signal at every hop
- Settings backup and restore on the System tab (no passwords, tokens or keys in the file)
- Room posts on the Chat tab in the room roles: read the last 32 posts and post as the room
- Remote admin on the Neighbours tab: sign in to another repeater or room with its password (sent once, never stored) and run commands, with quick buttons for status and stats
- Path ID size on the System tab: 1, 2 or 3-byte IDs in this node's adverts (MeshCore 1.14+), kept in settings backups
- Insights: "Who carries this node", the repeaters that pick up this node's own floods, from the echoes it hears back
- Mesh check: warns when this node's short ID is shared by a repeater on the regional map
- Graphs: download the 30-day history as CSV
- Discord alert when the chip runs hot (80 C) and when it cools down
- Viewer access: a second, read-only password (System tab) so others can watch stats, graphs, map, packets and public channels
- Update channel: Stable (main) or Beta (the beta branch) in System → Updates
- Alerts can go to an ntfy topic (ntfy.sh or your own server) as well as a Discord webhook
- Scheduled weekly restart, set in local time on the System tab (never within 2 hours of starting)
- Reach tab (0.7.0): follow a packet across the mesh, test a node with one advert, see who hears you and which links are one-way, and trace a route step by step. It uses the CoreScope server you set for the regional map; with none set it shows only what this node heard. Admin only; nothing is sent or asked until you open the tab or press a button. **Map** puts streets under it (off at first: your browser then fetches them from OpenStreetMap, which sees the area you look at)
- Regional feed on the MQTT tab: the newest 50 packets every observer in the area uploaded, from your regional CoreScope, with the ones this node also heard marked (fetched every 20 s, only while the tab is open)
- Live map style picker: Dark, Streets, Satellite, Topographic (Esri), OpenStreetMap, OpenTopoMap, CARTO dark; no API keys
- Live map area filter: tick which of the analyzer's areas (SMF, SFO, ...) show their region nodes, one or several, or "Only nearest"
- Stats feed for Home Assistant / Prometheus (read-only token); automatic rollback after a bad update
- Home Assistant discovery (System tab): announces the node and a dozen sensors to one of your own MQTT servers, so it appears as a device with no YAML; a shared public analyzer cannot be picked
- Web page always on while the network is up; advert at boot
- Chat: tap a message (or its ⋯) for its details, the route it took and what the Hoptics-MC screens offer: reply, private
  message, node info, path on the map, send again, where it went (Reach), block sender, delete. Block and Delete are kept
  in the browser only; Chasqui team lines are never blocked
- Chat: reply button on every channel message (the apps' `@[Name]` + quote format); mesh control strip with traffic
  lamps and a live ticker; animated mesh graphics
- Regions card (System): see, add, allow or stop regions, set home and default scope, and ask neighbours which
  regions they carry
- Forward rules (System, off by default): airtime reserve, per-type flood caps, path ID sizes, block list, plus
  MeshCore's hop limits and loop detection
- HTTPS (System, off by default): TLS in front of the page with the node's own certificate, plain HTTP redirected
- Per-server MQTT options: packet types each server gets, status interval, area code
- Mesh link (MQTT tab, off by default): joins two meshes through a server both owners run, signed frames, rate
  limits, three warnings and a typed confirmation before it turns on
- Neighbours filter and ping; packet types over time on the Graphs tab
- Chasqui tab (admin only): the node as a Chasqui command post for a team of Hoptics-MC radios, the P4 Console and
  Hoptics Scope. Create or join a team, see runners on a map, answer calls for help, call the roll and ask again,
  drop markers, set the team's buttons and quick reports. The team code stays in your browser (see docs/CHASQUI.md)
- Light on the node (0.6.8): an open page fetches only new history and unchanged direct messages cost a few bytes;
  a page in a background tab polls rarely; with HTTPS on, the browser's connection is kept open between requests
  instead of a new TLS handshake for each
- More free memory (0.6.9): the region list, the alert queue and the mesh tables sit in PSRAM, and alerts share the
  region task. On an M7 with a 1600-node region the lowest free RAM went from 4 KB to 60 KB
- Leaflet (the map library) is served by the node, so the map works without reaching a CDN and the page's CSP allows
  only its own scripts (each inline script by its SHA-256)
- Names from short IDs: this node's own adverts show as this node; the repeater that handed a packet over is matched
  to the repeaters heard directly first; a guess is marked "?"
- Graphs keep the range picked even where data is missing, break the line where the node was off, and shade the gap;
  round axis numbers; neighbour SNR on its own axis
- Weekly restart in local time with daylight saving handled (the browser sends the time-zone changes ahead)

## How it is built

`.github/workflows/m7.yml` fetches the observer firmware at the commit in `OBSERVER_PIN`, applies
`patches/`, copies `src/` and gzips `web/hoptics.html` into the firmware. Images land on the `m7-builds` branch.

## Credits

Built on [agessaman's MeshCore observer firmware](https://github.com/agessaman/MeshCore) (MIT): the MQTT
uploader, broker presets, Ethernet support and settings page are theirs. MeshCore itself is by Scott Powell
and contributors (MIT).
