#!/usr/bin/env bash
# Reach on a PC: a message goes out, made-up repeaters pass it on, a made-up server's observers report it. Saves PNGs of each
# step of the Zero's page. usage: reach_shots.sh [OUT]   (after ARCH=host bash zero/build.sh; needs python3-cryptography). MIT licence.
set -euo pipefail
Z="$(cd "$(dirname "$0")/.." && pwd)"; OUT=${1:-/tmp/reachshots}; D=/tmp/zt-reachd; PC=5072
rm -rf "$OUT" "$D"; mkdir -p "$OUT" "$D"
[ -d "${TILES:-}" ] && cp -r "$TILES" "$D/tiles"
python3 "$Z/test/mock_companion.py" $PC --reach > "$OUT/mock.log" 2>&1 & M1=$!
trap 'kill $M1 2>/dev/null' EXIT
sleep 1
# "name:keys": ~x sends x as typed; y is Tab; "." waits; p is the picture
STEPS=("z-empty:E" "z-sent:Eqte......." "z-msgmenu:ue" "z-fromchat:re........" "z-log:b" "z-play:e..." "z-trip:........" "z-zoom:~i~i" "z-stop:~ayy" "z-list:~l" "z-server:~v"
  "z-servers:ddddddde" "z-trip2:.............e.........." "z-stop2:y" "z-stop3:yyyyy" "z-list2:~l" "z-who:bbb~w......" "z-trace:b~cede" "z-traced:~t...." "z-test:bb~t" "z-testing:e......"
  "z-testdone:$(printf '.%.0s' {1..165})" "z-tip:y" "z-other:~o" "z-host:~vuuuuuuuude")
{
  sleep 6
  for s in "${STEPS[@]}"; do
    k="${s#*:}"
    while [ -n "$k" ]; do [ "${k:0:1}" = "." ] || printf '%s' "${k:0:1}"; [ "${k:0:1}" = "~" ] || sleep 0.3; k="${k:1}"; done
    sleep 0.7; printf 'p'; sleep 0.3
  done
} | HZ_TEST_REACH="$Z/test/fake_reach.py" timeout 220 "$Z/build-${ARCH:-host}/hoptics-zero" --radio cap=tcp:127.0.0.1:$PC --fb "$OUT/fb.raw" --size 320x170 \
      --data "$D" --no-map-download --gps off 2> "$OUT/zero.log" &
wait $! || true
python3 - "$OUT" "${STEPS[@]}" <<'P'
import glob, sys
from PIL import Image
out, names = sys.argv[1], [s.split(":")[0] for s in sys.argv[2:]]
z = []
for i, f in enumerate(sorted(glob.glob(f"{out}/fb.raw.*"), key=lambda f: int(f.rsplit(".", 1)[1]))):
    im = Image.frombytes("RGB", (320, 170), open(f, "rb").read()[:320 * 170 * 2], "raw", "BGR;16")
    im.save(f"{out}/fb-{i:02d}-{names[i] if i < len(names) else ''}.png")
    z.append(im)
sheet = Image.new("RGB", (3 * 326, 176 * ((len(z) + 2) // 3)), "white")
for i, im in enumerate(z): sheet.paste(im, (i % 3 * 326, i // 3 * 176))
sheet.resize((sheet.width * 3 // 2, sheet.height * 3 // 2)).save(out + "/zero.png")
print(len(z), "shots in", out)
P
