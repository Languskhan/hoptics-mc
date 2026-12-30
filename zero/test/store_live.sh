#!/usr/bin/env bash
# The Store edition, installed and used on this machine: the real screens (PC build) and the simulated radio, with
# stand-ins for the cap's faults and for MeshZero. It installs a package and adds a user, so only on a machine you can
# throw away (CI does). MIT licence.
#   ARCH=host bash zero/build.sh && ARCH=asan bash zero/radio/build.sh && sudo bash zero/test/store_live.sh [OUT]
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "run it as root, on a machine you can throw away"; exit 1; }
Z="$(cd "$(dirname "$0")/.." && pwd)"; OUT=${1:-/tmp/store_live}; U=hzstore
SIM=${RADIO:-$Z/radio/build-asan/hoptics-radio-sim}
rm -rf "$OUT"; mkdir -p "$OUT/s/licenses" "$OUT/bin"; chmod 0755 "$OUT"
fails=0; check() { if (set -e; eval "$2") > "$OUT/out" 2>&1; then echo "ok   $1"; else echo "FAIL $1"; tail -n 8 "$OUT/out" | sed 's/^/       /'; fails=$((fails + 1)); fi; }
GROUPS_="video input spi gpio i2c dialout plugdev"; for g in $GROUPS_; do groupadd -rf "$g"; done # as on a Zero
clean() { pkill -KILL -u "$U" 2>/dev/null || true; umount /usr/bin/systemctl 2>/dev/null || true; dpkg -P hoptics hoptics-zero >/dev/null 2>&1 || true
  userdel -rf "$U" >/dev/null 2>&1 || true; rm -rf /var/lib/hoptics-radio /var/lib/hoptics-zero; }
trap clean EXIT; clean
useradd -m -s /bin/bash "$U"; H=$(getent passwd "$U" | cut -d: -f6); D="$H/.local/share/hoptics"
cp "$SIM" "$OUT/bin/sim"; chmod 0755 "$OUT/bin/sim"
# the radio: the simulated one, or a fault, as $OUT/mode says
cp -r "$Z/dist/." "$OUT/s/"; cp "$Z/build-host/hoptics-zero" "$OUT/s/"
cat > "$OUT/s/hoptics-radio" <<S
#!/bin/sh
case "\$(cat $OUT/mode)" in
  nocap) echo "[radio] the cap's radio didn't answer: is the Cap LoRa-1262 fitted (power off first) with its antenna on?" >&2; exit 1 ;;
  perm) echo "[radio] /sys/class/leds/ext_5v_out/brightness: can't switch the cap's power on (Permission denied)" >&2; exit 1 ;;
  *) exec $OUT/bin/sim "\$@" --sim-port 16300 --sim-peer 16301 ;;
esac
S
for p in rtl_sdr rtl_test; do printf '#!/bin/sh\nexit 0\n' > "$OUT/s/$p"; done
echo 9.1.0-beta > "$OUT/s/version"; echo x > "$OUT/s/licenses/x.txt"; echo up > "$OUT/mode"
ARCH=$(dpkg --print-architecture)
DEB_ARCH=$ARCH bash "$Z/store/build.sh" "$OUT/s" "$OUT" > /dev/null; V1="$OUT/hoptics_9.1.0~beta_$ARCH.deb"
echo 9.2.0-beta > "$OUT/s/version"; DEB_ARCH=$ARCH bash "$Z/store/build.sh" "$OUT/s" "$OUT" > /dev/null; V2="$OUT/hoptics_9.2.0~beta_$ARCH.deb"
inst() { SUDO_USER=$U dpkg --force-depends -i "$1"; }
procs() { pgrep -u "$U" -f '/usr/lib/hoptics|/usr/bin/hoptics|bin/sim'; }
# opens it as the home screen does: as the user, in a process group of its own; keys come through a pipe
FB="$OUT/fb"; mkdir -p "$FB"; chmod 0777 "$FB"
open_() { rm -f "$FB"/* "$OUT/keys"; mkfifo "$OUT/keys"; chown "$U" "$OUT/keys"
  setsid runuser -u "$U" -- env -i HOME="$H" /usr/bin/hoptics < "$OUT/keys" > "$OUT/app.log" 2>&1 & APP=$!; exec 8> "$OUT/keys"; sleep "${1:-7}"; }
key() { printf '%s' "$1" >&8; sleep "${2:-1.5}"; }
shot() { key p 1; f=$(ls -t "$FB"/fb.raw.* | head -n 1); python3 -c "
import sys,struct
from PIL import Image
d=open('$f','rb').read();im=Image.new('RGB',(320,170));im.putdata([((c>>11&31)*255//31,(c>>5&63)*255//63,(c&31)*255//31) for (c,) in struct.iter_unpack('<H',d[:108800])]);im.save('$OUT/$1.png')"; }
gone() { for _ in $(seq 50); do procs > /dev/null || return 0; sleep 0.1; done; procs -a; return 1; }
close_() { for p in $(pgrep -u "$U" -x hoptics-zero); do kill "$p"; done; exec 8>&-; }
settings() { mkdir -p "$H/.config/hoptics"; echo "HOPTICS_ARGS=--radio cap=tcp:127.0.0.1:5000 --gps off --no-map-download --size 320x170 --fb $FB/fb.raw" > "$H/.config/hoptics/hoptics.env"; chown -R "$U:$U" "$H/.config"; }

echo "== install"
mkdir -p /var/lib/hoptics-radio/identity /var/lib/hoptics-zero/tiles-cache; echo OLDCHAT > /var/lib/hoptics-zero/note; echo big > /var/lib/hoptics-zero/tiles-cache/x
runuser -u "$U" -- mkdir -m 700 "$H/seed"; (timeout 3 runuser -u "$U" -- "$OUT/bin/sim" --data "$H/seed" --port 15999 --sim-port 16399 --sim-peer 16398 >/dev/null 2>&1 || true)
[ -f "$H/seed/identity/_main.id" ]; cp -r "$H/seed/." /var/lib/hoptics-radio/; chmod -R go= /var/lib/hoptics-radio /var/lib/hoptics-zero
check "it installs" "inst '$V1'"
check "the full install's identity and chats are copied, as the user's own, private" "cmp /var/lib/hoptics-radio/identity/_main.id '$D/radio/identity/_main.id' && [ \$(stat -c %U:%a '$D/radio') = $U:700 ] && grep -q OLDCHAT '$D/zero/note' && ! find '$H/.local' ! -user $U | grep ."
check "the map's downloads are left out" "[ ! -e '$D/zero/tiles-cache' ]"
check "nothing of it runs yet, and it has no services" "! procs && ! dpkg -L hoptics | grep -E 'systemd|sudoers|/usr/local'"
check "the user can reach the screen, keys and radio" "for g in $GROUPS_; do id -nG $U | tr ' ' '\n' | grep -qx \$g || exit 1; done"
settings

echo "== open and close"
open_
check "the radio and the screens run, as the user" "pgrep -u $U -x sim && pgrep -u $U -x hoptics-zero && [ -z \"\$(pgrep -u root -x hoptics-zero)\" ]"
check "with the identity it brought" "cmp /var/lib/hoptics-radio/identity/_main.id '$D/radio/identity/_main.id'"
shot home
check "a second one won't open" "! runuser -u $U -- env HOME=$H /usr/bin/hoptics"
key U; shot update; key b; key D; shot tv; key b
close_
check "closed from Hoptics: nothing left running" gone
open_
G=$(ps -o pgid= -p "$(pgrep -u "$U" -x hoptics-zero)" | tr -d ' '); kill -TERM -- "-$G"; exec 8>&-
check "ESC held (the home screen's SIGTERM): nothing left running" gone
open_ 0.4; G=$(pgrep -u "$U" -f /usr/bin/hoptics | head -n 1); G=$(ps -o pgid= -p "$G" | tr -d ' '); kill -TERM -- "-$G"; exec 8>&-
check "and while it's still starting" gone

echo "== the TV"
open_; key D; key e 6
check "turning it on opens Hoptics again, with the dashboard" "[ \$(cat '$D/zero/tv') = hoptics ] && pgrep -u $U -x hoptics-zero -a | grep -q -- '--hdmi auto'"
check "the radio stayed on" "pgrep -u $U -x sim"
key D; key e 6
check "and off again" "[ \$(cat '$D/zero/tv') = off ] && ! pgrep -u $U -x hoptics-zero -a | grep -q -- --hdmi"
close_; check "closes after that" gone

echo "== things in the way"
echo nocap > "$OUT/mode"; open_ 5; shot nocap; close_
check "no cap: the screens still open, and close" "gone && [ -s '$OUT/nocap.png' ]"
echo perm > "$OUT/mode"; open_ 5; shot perm; close_; check "no permission yet: the same" "gone && [ -s '$OUT/perm.png' ]"
echo up > "$OUT/mode"
printf '#!/bin/sh\ncase "$*" in *is-active*meshzero*) exit 0 ;; *) exit 3 ;; esac\n' > "$OUT/bin/systemctl"; chmod 0755 "$OUT/bin/systemctl"
mount --bind "$OUT/bin/systemctl" /usr/bin/systemctl
open_ 5; shot meshzero
check "MeshZero has the cap: Hoptics' radio stays off" "! pgrep -u $U -x sim && pgrep -u $U -x hoptics-zero"
close_; check "and it closes" gone; umount /usr/bin/systemctl

echo "== update and remove"
echo "# mine" >> "$H/.config/hoptics/hoptics.env"; sum=$(sha256sum < "$D/radio/identity/_main.id")
open_; check "an update installs while it's open" "inst '$V2' && [ \$(dpkg-query -W -f '\${Version}' hoptics) = 9.2.0~beta ]"
close_; check "it still closes" gone
check "settings and identity kept" "grep -qx '# mine' '$H/.config/hoptics/hoptics.env' && [ \"\$(sha256sum < '$D/radio/identity/_main.id')\" = '$sum' ]"
open_; check "and opens again" "pgrep -u $U -x sim && pgrep -u $U -x hoptics-zero"; close_; check "and closes" gone
check "removing it leaves only your data" "dpkg -r hoptics && [ ! -e /usr/bin/hoptics ] && [ ! -e /usr/lib/hoptics ] && [ -s '$D/radio/identity/_main.id' ]"
[ "$fails" = 0 ] && echo "all passed; screens in $OUT" || { echo "$fails failed"; exit 1; }
