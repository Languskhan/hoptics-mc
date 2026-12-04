#!/usr/bin/env bash
# Drives a PC build of Hoptics Zero against the mock companion and saves screenshots (PNG) of each tab.
set -euo pipefail
Z="$(cd "$(dirname "$0")/.." && pwd)"; OUT=${1:-/tmp/zshots}; SIZE=${SIZE:-320x170}; PORT=${PORT:-5055}
rm -rf "$OUT" /tmp/zt-data; mkdir -p "$OUT"
python3 "$Z/test/mock_companion.py" $PORT ${HOSTILE:-} > "$OUT/mock.log" 2>&1 & MP=$!
trap 'kill $MP 2>/dev/null' EXIT
sleep 1
{ sleep 5; for k in p 2 p 3 p 4 p 5 p 6 p 1 e p; do printf '%s' $k; sleep 1.2; done; printf 'q'; sleep 1.5; printf 't'; sleep 1; printf 'p'; sleep 0.5; printf 'e'; sleep 3; printf 'p'; sleep 1; } \
  | timeout 30 ${RUNNER:-} "$Z/build-${ARCH:-host}/hoptics-zero" --radio cap=tcp:127.0.0.1:$PORT --radio usb0=tcp:127.0.0.1:$PORT \
      --fb "$OUT/fb.raw" --size $SIZE --data /tmp/zt-data 2> "$OUT/zero.log" || true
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
