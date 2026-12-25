#!/usr/bin/env bash
# The TV's Reach page on a PC: a message goes out, made-up repeaters pass it on, a made-up server's observers report it,
# then the radio is tested. Keys and clicks drive it. Saves PNGs of each step.
# usage: [TV=1280x720] [DATA=/tmp/dir] [PORT=5073] reach_tv_shots.sh [OUT]   (after ARCH=host bash zero/build.sh; needs
# python3-cryptography). MIT licence.
set -euo pipefail
Z="$(cd "$(dirname "$0")/.." && pwd)"; OUT=${1:-/tmp/reachtvshots}; D=${DATA:-/tmp/zt-reachtvd}; PC=${PORT:-5073}; TV=${TV:-1920x1080}
rm -rf "$OUT" "$D"; mkdir -p "$OUT" "$D"
[ -d "${TILES:-}" ] && cp -r "$TILES" "$D/tiles"
python3 "$Z/test/mock_companion.py" "$PC" --reach > "$OUT/mock.log" 2>&1 & M1=$!
trap 'kill $M1 2>/dev/null' EXIT
sleep 1
# where the Reach tab is, on a 1920x1080 TV or scaled up to one: the header is laid out by its letters, not to scale
TAB=1034; [ "$TV" = 1280x720 ] && TAB=1128
# "name:keys": "." waits a second; @X,Y; points there on a 1920x1080 TV (scaled to a smaller one); [ ] click; the rest as
# hoptics-zero's test keys: on the Zero q t e send a message, E ~v and seven downs set the made-up server (none at first)
STEPS=("empty:@$TAB,40;[]" "sent:qte......" "server:E~vdddddddeE........" "stop:T@1500,652;[]" "stop-hop:@1500,850;[]" "close:b@1500,850;-" "mapkeys:@700,900;[]e" "next:xx"
  "zoomed:<<rru" "fit:b@1268,282;[]" "dot:@531,750;[]" "test:@180,1022;[]" "testing:e......" "verdict:$(printf '.%.0s' {1..42})" "again:e...." "compare:$(printf '.%.0s' {1..45})"
  "log:bdddd")
{
  sleep 6
  for s in "${STEPS[@]}"; do
    k="${s#*:}"
    while [ -n "$k" ]; do
      if [ "${k:0:1}" = "@" ]; then
        p="${k%%;*}"; p="${p#@}"; k="${k#*;}"
        printf '@%d,%d;' $((${p%,*} * ${TV%x*} / 1920)) $((${p#*,} * ${TV#*x} / 1080))
      elif [ "${k:0:1}" = "." ]; then sleep 1; k="${k:1}"
      else printf '%s' "${k:0:1}"; k="${k:1}"; fi
      sleep 0.3
    done
    sleep 1; printf 'P'; sleep 0.5
  done
} | HZ_TEST_TV="$TV" HZ_TEST_REACH="$Z/test/fake_reach.py" timeout 280 "$Z/build-${ARCH:-host}/hoptics-zero" --radio cap=tcp:127.0.0.1:"$PC" \
      --fb "$OUT/fb.raw" --size 320x170 --hdmi "$OUT/tv.raw" --data "$D" --no-map-download --gps off > "$OUT/app.log" 2> "$OUT/zero.log" &
wait $! || true
python3 - "$OUT" "$TV" "${STEPS[@]}" <<'P'
import glob, sys
from PIL import Image
out, (w, h), names = sys.argv[1], map(int, sys.argv[2].split("x")), [s.split(":")[0] for s in sys.argv[3:]]
fs = sorted(glob.glob(f"{out}/tv.raw.*"), key=lambda f: int(f.rsplit(".", 1)[1]))
for i, f in enumerate(fs):
    Image.frombytes("RGB", (w, h), open(f, "rb").read()[:w * h * 2], "raw", "BGR;16").save(f"{out}/tv-{i:02d}-{names[i] if i < len(names) else ''}.png")
print(len(fs), "TV shots in", out)
P
