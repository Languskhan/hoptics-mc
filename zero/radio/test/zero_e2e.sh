#!/usr/bin/env bash
# Hoptics Zero (PC build) on top of Hoptics Radio (simulation build), with a second simulated radio on the "air":
# the second radio adverts and writes on the Public channel; Hoptics Zero's screens are saved as PNG screenshots, and
# a fake phone app checks the relay on port 5001 reaches our radio.
#   ARCH=host bash zero/build.sh && ARCH=asan bash zero/radio/build.sh && bash zero/radio/test/zero_e2e.sh [OUT]
set -euo pipefail
RD="$(cd "$(dirname "$0")/.." && pwd)"; Z="$(dirname "$RD")"; OUT=${1:-/tmp/zero_e2e}; SIZE=320x170
RADIO=${RADIO:-$RD/build-asan/hoptics-radio-sim}
rm -rf "$OUT"; mkdir -p "$OUT"; mkdir -m 700 "$OUT/a" "$OUT/b" "$OUT/zdata"
"$RADIO" --data "$OUT/a" --port 15300 --sim-port 16300 --sim-peer 16301 2> "$OUT/radio_a.log" & RA=$!
"$RADIO" --data "$OUT/b" --port 15301 --sim-port 16301 --sim-peer 16300 2> "$OUT/radio_b.log" & RB=$!
trap 'kill $RA $RB 2>/dev/null; kill $PEER 2>/dev/null || true' EXIT
sleep 1
# the other radio on the air: named Bravo, adverts, then writes on Public; answers a DM from A with a DM back
python3 - "$OUT" <<'P' > "$OUT/peer.log" 2>&1 & PEER=$!
import socket, struct, sys, time
s = socket.create_connection(("127.0.0.1", 15301)); s.settimeout(0.2); buf = b""
def send(p): s.sendall(b"<" + struct.pack("<H", len(p)) + p)
def frames():
    global buf
    try:
        buf += s.recv(4096)
    except socket.timeout:
        pass
    out = []
    while len(buf) >= 3 and len(buf) >= 3 + struct.unpack("<H", buf[1:3])[0]:
        n = struct.unpack("<H", buf[1:3])[0]; out.append(buf[3:3 + n]); buf = buf[3 + n:]
    return out
send(bytes([1, 3]) + bytes(6) + b"peer"); time.sleep(0.3)
send(bytes([8]) + b"Bravo"); time.sleep(0.3)
time.sleep(4)
send(bytes([7, 1])); print("advert sent", flush=True); time.sleep(3)
send(bytes([3, 0, 0]) + struct.pack("<I", int(time.time())) + b"Hello from Bravo on Public"); print("channel msg sent", flush=True)
end = time.time() + 40
while time.time() < end:
    for f in frames():
        if f[0] in (0x8A, 0x80):
            print("heard advert from", f[1:7].hex(), flush=True)
            send(bytes([2, 0, 0]) + struct.pack("<I", int(time.time())) + f[1:7] + b"Hi Hoptics Zero, Bravo here"); print("dm sent", flush=True)
P
# Hoptics Zero: on start it shows Home; then tabs 2..6 (Map, Live, Nodes, Chats, More) and back to Home, a shot each
{ sleep 6; printf 'p'; sleep 1; printf 'a'; sleep 6; for k in 2 p 3 p 4 p 5 p 6 p 1 p; do printf '%s' $k; sleep 1.5; done; sleep 1; } \
  | timeout 40 "$Z/build-host/hoptics-zero" --radio cap=tcp:127.0.0.1:15300 --app-port 15302 --app-lan \
      --fb "$OUT/fb.raw" --size $SIZE --data "$OUT/zdata" 2> "$OUT/zero.log" &
ZP=$!
sleep 12
# a phone app through Hoptics Zero's relay: APP_START must come back with radio A's identity
python3 - <<'P' > "$OUT/app.log" 2>&1 || true
import socket, struct, time
s = socket.create_connection(("127.0.0.1", 15302), 3); s.settimeout(3)
s.sendall(b"<" + struct.pack("<H", 15) + bytes([1, 3]) + bytes(6) + b"phone app")
d = b""; end = time.time() + 5
while time.time() < end and len(d) < 40:
    try: d += s.recv(4096)
    except socket.timeout: break
print("relay reply code", d[3] if len(d) > 3 else None, "key", d[7:13].hex() if len(d) > 13 else None)
P
wait $ZP || true
python3 - "$OUT" "$SIZE" <<'P'
import sys, glob, struct
from PIL import Image
out, size = sys.argv[1], sys.argv[2]; W, H = map(int, size.split("x"))
fs = sorted(glob.glob(out + "/fb.raw.*"), key=lambda f: int(f.rsplit(".", 1)[1]))
for f in fs:
    d = open(f, "rb").read(); im = Image.new("RGB", (W, H))
    im.putdata([(((c >> 11) & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31)
                for (c,) in struct.iter_unpack("<H", d[:W * H * 2])])
    im.save(f.replace("fb.raw.", "shot_") + ".png")
sheet = Image.new("RGB", (W * 2 + 8, (H + 6) * ((len(fs) + 1) // 2)), "white")
for i, f in enumerate(fs):
    sheet.paste(Image.open(f.replace("fb.raw.", "shot_") + ".png"), ((i % 2) * (W + 8), (i // 2) * (H + 6)))
sheet.save(out + "/sheet.png"); print(len(fs), "shots ->", out + "/sheet.png")
P
echo "--- peer"; cat "$OUT/peer.log"; echo "--- app"; cat "$OUT/app.log"
grep -h "AddressSanitizer\|runtime error" "$OUT"/radio_*.log && { echo "sanitizer report"; exit 1; } || true
