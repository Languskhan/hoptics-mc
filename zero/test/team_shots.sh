#!/usr/bin/env bash
# The Chasqui team on a PC, on both screens: a made-up team ("Ridge-7") reports in, one of them calls for help, and
# keys and clicks drive the Zero's page and the TV's. Saves PNGs of each step, and checks what went out on the air.
# usage: team_shots.sh [OUT]   (after ARCH=host bash zero/build.sh). MIT licence.
set -euo pipefail
Z="$(cd "$(dirname "$0")/.." && pwd)"; OUT=${1:-/tmp/teamshots}; D=/tmp/zt-teamd; PC=5071
rm -rf "$OUT" "$D"; mkdir -p "$OUT" "$D"
[ -d "${TILES:-}" ] && cp -r "$TILES" "$D/tiles"
python3 - "$D" <<'P'
import hashlib, sys
key = bytes((0xC3 ^ (i * 41)) & 255 for i in range(16)); fp = hashlib.sha256(key + bytes(16)).hexdigest()[:8]
q = "HERE=I'm here|CP=At checkpoint|WATER=Need water|MED=Need medic|HAZ=Hazard here|CLEAR=All clear|LATE=Running late|RTB=Heading back"
open(sys.argv[1] + "/chasqui", "w").write(f"v2\tRidge-7\t0\t0\t{fp}\t||||||\t{q}\t01")
open(sys.argv[1] + "/chasqui_post", "w").write(f"p1\t{fp}\t11\t0\nR\t2\tKai\n")
P
python3 "$Z/test/mock_companion.py" $PC --team > "$OUT/mock.log" 2>&1 & M1=$!
trap 'kill $M1 2>/dev/null' EXIT
sleep 1
# steps: "name:keys"; ~x sends x as typed; p is the Zero's picture, P the TV's
STEPS=(
  "z-alarm:"               # NEED HELP asks on the Zero
  "z-map:re"               # Open team: straight to the caller
  "z-who:e"                # what can be done for them
  "z-going:e.....e"        # on my way (twice: the first may meet a line the Zero sent by itself)
  "z-status:~s"
  "z-report:~r"
  "z-list:~l"
  "z-post:~o"              # the command post's menu
  "z-roll:~1.....~1"       # the roll goes out, and the answers come in
  "z-names:~o~3"
  "z-edit:e~S~A~F~E"
  "z-names2:e"
  "z-mark:bb~m"
  "z-label:~2~W~i~r~e"
  "z-hold:bb~{"            # H held: the bar fills...
  "z-help:"                # ...and it went
  "z-ok:~}........~s~1.....~s~1"
  "z-askhelp:b~{~}"        # a tap on H asks first
  "z-map2:b"
)
{
  sleep 11
  for s in "${STEPS[@]}"; do
    k="${s#*:}"
    while [ -n "$k" ]; do [ "${k:0:1}" = "." ] || printf '%s' "${k:0:1}"; [ "${k:0:1}" = "~" ] || sleep 0.35; k="${k:1}"; done
    sleep 1.2; printf 'p'; sleep 0.3
  done
  for s in "@924,40;[]" "@1268,214;[]" "@1268,146;[]" "@1500,320;[]" "@400,1020;[]" "@426,846;[]" "@700,500;[]" "@500,500;[@700,420;]" "@600,420;+" "@860,1020;[]" "@1230,1020;[]" "@1240,830;[]" "T" "dd" "b"; do
    k="$s"
    while [ -n "$k" ]; do
      if [ "${k:0:1}" = "@" ]; then printf '%s' "${k%%;*};"; k="${k#*;}"; else printf '%s' "${k:0:1}"; k="${k:1}"; fi
      sleep 0.35
    done
    sleep 1.5; printf 'P'; sleep 0.6
  done
} | timeout 150 "$Z/build-${ARCH:-host}/hoptics-zero" --radio cap=tcp:127.0.0.1:$PC --fb "$OUT/fb.raw" --size 320x170 \
      --hdmi "$OUT/tv.raw" --data "$D" --no-map-download --gps off 2> "$OUT/zero.log" &
wait $! || true
python3 - "$OUT" "${STEPS[@]}" <<'P'
import glob, sys
from PIL import Image
out, names = sys.argv[1], [s.split(":")[0] for s in sys.argv[2:]]
def pics(pre, w, h):
    fs = sorted(glob.glob(f"{out}/{pre}.raw.*"), key=lambda f: int(f.rsplit(".", 1)[1]))
    r = []
    for i, f in enumerate(fs):
        d = open(f, "rb").read()[:w * h * 2]
        im = Image.frombytes("RGB", (w, h), d, "raw", "BGR;16")
        im.save(f"{out}/{pre}-{i:02d}{'-' + names[i] if pre == 'fb' and i < len(names) else ''}.png")
        r.append(im)
    return r
z = pics("fb", 320, 170); t = pics("tv", 1920, 1080)
sheet = Image.new("RGB", (4 * 326, 176 * ((len(z) + 3) // 4)), "white")
for i, im in enumerate(z): sheet.paste(im, (i % 4 * 326, i // 4 * 176))
sheet.save(out + "/zero.png")
sheet = Image.new("RGB", (2 * 966, 546 * ((len(t) + 1) // 2)), "white")
for i, im in enumerate(t): sheet.paste(im.resize((960, 540)), (i % 2 * 966, i // 2 * 546))
sheet.save(out + "/tv.png")
print(len(z), "Zero and", len(t), "TV shots in", out)
P
grep 'channel send: 4' "$OUT/mock.log"
