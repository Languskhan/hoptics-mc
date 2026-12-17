#!/usr/bin/env bash
# The TV dashboard on a PC: a 1920x1080 file stands in for the TV, the mock MeshCore and Meshtastic radios talk to it,
# a packet log seeds 24 hours of history, and keys, the pointer and clicks drive it. Saves PNGs of each step.
# usage: tv_shots.sh [OUT]   (after ARCH=host bash zero/build.sh). MIT licence.
set -euo pipefail
Z="$(cd "$(dirname "$0")/.." && pwd)"; OUT=${1:-/tmp/tvshots}; D=/tmp/zt-tv; PC=5061; PM=5062
rm -rf "$OUT" "$D"; mkdir -p "$OUT" "$D/packets"
python3 - "$D/packets" <<'P'
import json, random, sys, time
random.seed(4); now = int(time.time()); d = sys.argv[1]
mc = [("Folsom Ridge Rptr", -78, 9), ("Auburn W6EK", -101, -3), ("Hilltop Base", -88, 5), ("SacMesh Room", -92, 3),
      ("Orangevale Port", -96, 1)]
mt = [("Roof Node", -95, 4), ("Dave V4-R8", -99, 2)]
lines = []
for t in range(now - 86400, now - 60, 37):
    hour = time.localtime(t).tm_hour; busy = 0.45 + 0.4 * (8 <= hour <= 22)
    if random.random() > busy: continue
    n, r, s = random.choice(mc)
    hops = random.choice([0, 0, 1, 2]); hs = random.choice([1, 2, 2])
    # the last hop: a known repeater (one or two bytes of its key) or one nobody knows
    pool = ["11", "22", "55", "7c"] if hs == 1 else ["1111", "2222", "5555", "7c3e"]
    path = "".join(random.choice(pool) for _ in range(hops))
    lines.append({"t": t, "via": "cap", "type": random.choice(["ADVERT", "GROUP_TEXT", "TEXT", "ACK", "PATH"]), "hops": hops,
                  "hs": hs, "path": path, "rssi": r + random.randint(-6, 6), "snr": s + random.randint(-8, 8) / 4, "name": n})
    if random.random() < 0.5:
        n, r, s = random.choice(mt); h = random.choice([0, 1, 1, 2])
        lines.append({"t": t + 5, "via": "mt0", "type": random.choice(["POSITION", "TELEMETRY", "TEXT", "NODEINFO"]), "hops": 0,
                      "rssi": r + random.randint(-5, 5), "snr": s + random.randint(-6, 6) / 4, "name": "MT %s%s" % (n, " %dh" % h if h else "")})
for day in sorted({time.strftime("%Y-%m-%d", time.gmtime(l["t"])) for l in lines}):
    with open("%s/%s.jsonl" % (d, day), "w") as f:
        for l in lines:
            if time.strftime("%Y-%m-%d", time.gmtime(l["t"])) == day: f.write(json.dumps(l, separators=(",", ":"), ensure_ascii=False) + "\n")
P
# chats on the Zero: a channel with unread lines (an emoji, a hostile one with control characters, a long one) and a
# read direct chat, for the TV's Messages page
python3 - "$D/chats" <<'C'
import struct, sys, time
now = int(time.time()); o = bytearray(b"HXC2")
def s(t): b = t.encode(); o.extend(struct.pack("<H", len(b)) + b)
def conv(dm, ch, key, title, unread, lines):
    o.extend(struct.pack("<BB", dm, ch) + key); s(title); o.extend(struct.pack("<HIH", unread, lines[-1][2], len(lines)))
    for frm, text, t, mine in lines:
        o_line(frm, text, t, mine)
def o_line(frm, text, t, mine):
    s(frm); s(text); o.extend(struct.pack("<IBBbBB", t, mine, 4 if mine else 0, -1 if mine else 2, 0, 0))
conv(0, 0, bytes(6), "Public", 2, [("Auburn W6EK", "Net check-in tonight at 7 \U0001F4FB", now - 900, 0),
     ("", "Copy, I'll be on.", now - 800, 1), ("Hilltop Base", "Bell\x07 and\r\nnew line\x1b[31m red? #ff0000 recolor", now - 300, 0),
     ("SacMesh Room", "A long one: " + "the mesh is looking good from up here " * 12, now - 120, 0)])
conv(1, 0, bytes.fromhex("1111aabbccdd"), "Folsom Ridge Rptr", 0, [("Folsom Ridge Rptr", "Battery 4.1 V, all good", now - 2 * 86400, 0)])
open(sys.argv[1], "wb").write(o)
C
python3 "$Z/test/mock_companion.py" $PC > "$OUT/mock.log" 2>&1 & M1=$!
python3 "$Z/test/mock_meshtastic.py" $PM > "$OUT/mockmt.log" 2>&1 & M2=$!
trap 'kill $M1 $M2 2>/dev/null' EXIT
sleep 1
# steps: each "name:keys" waits, sends the keys, then snapshots the TV
STEPS=(
  "deck:"                        # the Deck, keys on the Zero
  "deck-keys:T"                  # keys to the TV: the first tile highlighted
  "deck-move:rrd"                # arrows: across, then down
  "chart-pick:@330,580;[]llll"   # a click on the rate chart picks a point; the arrows move it
  "nodes:@489,40;[]"             # the Nodes tab, clicked
  "nodes-mt:@362,182;[]"         # filter: Meshtastic
  "node-mt:@400,292;[]"          # a Meshtastic node, clicked
  "nodes-back:b"                 # ESC: back to Nodes
  "nodes-all:@114,182;[]"        # filter: All
  "node-mc:ddde"                 # with the keys: down to a MeshCore node, OK
  "node-pick:@700,400;[]rrrr"    # its signal chart: a point picked
  "back-deck:bbb"                # ESC back to the Deck, and the keys back to the Zero
  "node-hop:@500,788;[]"         # a repeater from Last hop, clicked: what it relayed, its signal, its emoji name
  "deck-again:@383,40;[]"        # the Deck tab
  "msgs-mail:@340,110;[]"        # MeshCore's unread pill: Messages, on the newest unread chat (read now: the pill goes)
  "msgs-dm:@200,511;[]"          # another chat, clicked
  "msgs-tab:@630,40;[]"          # the Messages tab in the header
  "insights:@779,40;[]"          # the Insights tab: relay flow, activity per hour, link quality
  "insights-radio:@330,122;[]"   # its Radio view: where the nodes are, traffic by hops, packet mix and gauges
  "pkts-radar:@563,377;[]"       # a node on the radar, clicked: its packets
  "pkt-pick:@400,330;[]"         # a packet in the list, clicked: its fields, path and bytes
  "pkts-traffic:b@1700,420;[]"  # back to Insights; an hour of traffic, clicked: that hour's packets, by how they came
  "pkts-mix:b@1030,760;[]"       # back; a slice of the packet mix: that kind's packets
)
{
  sleep 6
  for s in "${STEPS[@]}"; do
    keys="${s#*:}"
    while [ -n "$keys" ]; do
      if [ "${keys:0:1}" = "@" ]; then pt="${keys%%;*};"; printf '%s' "$pt"; keys="${keys#*;}"
      else printf '%s' "${keys:0:1}"; keys="${keys:1}"; fi
      sleep 0.4
    done
    sleep 2.2; printf 'P'; sleep 0.8
  done
  printf 'q'
} | timeout 140 "$Z/build-${ARCH:-host}/hoptics-zero" --radio cap=tcp:127.0.0.1:$PC --radio mt0=mt-tcp:127.0.0.1:$PM \
      --fb "$OUT/fb.raw" --size 320x170 --hdmi "$OUT/tv.raw" --data "$D" --no-map-download --gps off 2> "$OUT/zero.log" || true
python3 - "$OUT" "${STEPS[@]}" <<'P'
import sys, glob, struct
from PIL import Image
out, names = sys.argv[1], [s.split(":")[0] for s in sys.argv[2:]]
# the last place each step pointed to (none: the step only used keys)
pts = [tuple(map(int, s.split(":", 1)[1].rsplit("@", 1)[1].split(";")[0].split(","))) if "@" in s else None for s in sys.argv[2:]]
bad = []
fs = sorted(glob.glob(out + "/tv.raw.*"), key=lambda f: int(f.rsplit(".", 1)[1]))
for i, f in enumerate(fs):
    d = open(f, "rb").read(); im = Image.frombytes("RGB", (1920, 1080), bytes(
        b for (c,) in struct.iter_unpack("<H", d[:1920 * 1080 * 2]) for b in (((c >> 11) & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31)))
    im.save("%s/%02d-%s.png" % (out, i, names[i] if i < len(names) else "extra"))
    # a step that points somewhere must show the pointer there (its white fill, just below and right of the tip)
    if i < len(pts) and pts[i]:
        x, y = pts[i]; px = im.load()
        if not any(min(px[x + dx, y + dy]) >= 230 for dx in range(2, 12) for dy in range(6, 30)):
            bad.append(names[i])
print(len(fs), "TV shots in", out)
if bad:
    sys.exit("the pointer is missing after: " + ", ".join(bad))
P
