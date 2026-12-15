#!/bin/sh
# Checks the pieces that put Hoptics on the Cardputer Zero's home screen (the M5Stack launcher and Ground0) and the
# installer's shell scripts, on a PC: no root, no Zero, no systemd needed. MIT licence.   sh zero/test/launcher_test.sh
set -eu
Z=$(cd "$(dirname "$0")/.." && pwd)
D="$Z/dist"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fails=0
ok() { echo "ok   $1"; }
bad() { echo "FAIL $1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

for f in install.sh hoptics-open.sh hoptics-hold.sh hoptics-uninstall.sh hoptics-update.sh hoptics-tv.sh hoptics-cap-pins.sh; do
  check "$f parses" "sh -n '$D/$f'"
done

# --- the .desktop entry, as the launcher reads it (desktop_entry.cpp and its Exec policy)
E="$D/hoptics-zero.desktop"
val() { sed -n "/^\[Desktop Entry\]/,/^\[/{s/^$1=//p}" "$E" | head -n 1; }
check "desktop: one [Desktop Entry]" "[ \"\$(grep -c '^\[Desktop Entry\]' '$E')\" = 1 ]"
check "desktop: Type=Application" "[ \"\$(val Type)\" = Application ]"
check "desktop: Name" "[ -n \"\$(val Name)\" ]"
exe=$(val Exec)
check "desktop: Exec is an absolute path" "case '$exe' in /*) true ;; *) false ;; esac"
check "desktop: Exec has no shell characters" "! printf '%s' '$exe' | grep -q '[][;&|<>\$\`\"\\\\(){}*?~!#'\"'\"'[:space:]]'"
check "desktop: Exec is what the installer links" "[ '$exe' = /usr/local/bin/hoptics-open ] && grep -q 'ln -sfn /usr/local/lib/hoptics-zero/hoptics-open.sh /usr/local/bin/hoptics-open' '$D/install.sh'"
check "desktop: Icon is the installed image" "[ \"\$(val Icon)\" = share/images/hoptics_100.png ] && grep -q 'share/images/hoptics_100.png' '$D/install.sh'"
check "desktop: Ground0 leaves the radio alone" "[ \"\$(val X-Ground0-Radio)\" = none ]"
check "icon: 100x100 PNG" "python3 -c \"import struct,sys;d=open('$D/hoptics_100.png','rb').read(32);sys.exit(0 if d[:8]==b'\\x89PNG\\r\\n\\x1a\\n' and struct.unpack('>II',d[16:24])==(100,100) else 1)\""
# every file the updater unpacks must pass its name check
for f in "$D"/*; do
  n=$(basename "$f")
  printf 'hoptics-zero/%s\n' "$n" | grep -Eq '^hoptics-zero(/[A-Za-z0-9_][A-Za-z0-9._-]*)*/?$' || bad "updater accepts the name $n"
done
ok "updater accepts every file name"

# --- the units: the radio gives way to MeshZero and MeshZero to it
check "radio conflicts with MeshZero" "grep -Eq '^Conflicts=.*meshzero\.service' '$D/hoptics-radio.service'"
check "the home screen is kept paused while Hoptics runs" "grep -q '^ExecStartPost=+-/usr/local/lib/hoptics-zero/hoptics-hold.sh' '$D/hoptics-zero.service' && grep -q 'hoptics-hold.sh /usr/local/lib/hoptics-zero/hoptics-hold.sh' '$D/install.sh'"
check "and woken after it stops" "grep -q '^ExecStopPost=+-/usr/bin/pkill -CONT -f M5CardputerZero' '$D/hoptics-zero.service'"
check "radio conflicts with MeshCoreRPI" "grep -Eq '^Conflicts=.*raspberrypimc-companion\.service' '$D/hoptics-radio.service'"
if command -v systemd-analyze >/dev/null; then
  mkdir -p "$T/units"
  for u in hoptics-radio.service hoptics-zero.service hoptics-update.service hoptics-update.path hoptics-tv.service hoptics-tv.path; do
    sed -e 's#^ExecStart=\([^ ]*\)#ExecStart=/bin/true#' -e 's#^ExecStartPre=.*##' -e 's#^ExecStopPost=.*##' "$D/$u" > "$T/units/$u"
  done
  out=$(cd "$T/units" && SYSTEMD_LOG_LEVEL=warning systemd-analyze verify --man=no ./*.service ./*.path 2>&1 | grep -v -E 'not found|Failed to (prepare|load)|loading' || true)
  if [ -z "$out" ]; then ok "units verify"; else bad "units verify: $out"; fi
fi

# --- the sudo rule the installer writes: exactly three commands, and valid
rule=$(sed -n "s/^printf '# Hoptics Zero[^\\\\]*\\\\n\(.*\)\\\\n' .*/\1/p" "$D/install.sh")
S=/usr/bin/systemctl
# shellcheck disable=SC2059
printf "# t\n$rule\n" pi "$S" "$S" "$S" > "$T/sudoers"
check "sudo rule: only hoptics start/stop" "grep -qx 'pi ALL=(root) NOPASSWD: /usr/bin/systemctl start hoptics-zero.service, /usr/bin/systemctl start hoptics-radio.service, /usr/bin/systemctl stop hoptics-radio.service' '$T/sudoers'"
if command -v visudo >/dev/null; then check "sudo rule: visudo accepts it" "visudo -cqf '$T/sudoers'"; fi

# --- hoptics-open with stand-ins for ground0, sudo and systemctl
B="$T/bin"; mkdir -p "$B"
sed "s#^PATH=.*#PATH=$B:/usr/bin:/bin#" "$D/hoptics-open.sh" > "$T/open.sh"
printf '#!/bin/sh\nexit 0\n' > "$B/ground0"
printf '#!/bin/sh\n[ "$1" = -n ] && shift\necho "$*" >> "%s/sudo.log"\n[ -f "%s/sudo-fails" ] && exit 1\nexit 0\n' "$T" "$T" > "$B/sudo"
# systemctl show: "active" for as many calls as states.txt has lines, then "inactive"
printf '#!/bin/sh\nn=$(cat "%s/calls" 2>/dev/null || echo 0); n=$((n+1)); echo $n > "%s/calls"\nsed -n "${n}p" "%s/states.txt" | grep . || echo inactive\n' "$T" "$T" "$T" > "$B/systemctl"
printf '#!/bin/sh\nexit 0\n' > "$B/sleep"
chmod +x "$B"/*
H="$T/home"; mkdir -p "$H"
G="$H/.config/ground0/settings"
run() { env -i HOME="$H" sh "$T/open.sh" "$@"; }

run --link-ground0 >/dev/null
check "ground0: radio_unit added to a new settings file" "[ \"\$(cat '$G')\" = radio_unit=hoptics-radio.service ]"
run --link-ground0 >/dev/null
check "ground0: not added twice" "[ \"\$(grep -c '^radio_unit=' '$G')\" = 1 ]"
printf 'fav=meshterm\nradio_unit=meshzero.service' > "$G"
run --link-ground0 >/dev/null
check "ground0: a radio_unit you set is kept" "[ \"\$(grep '^radio_unit=' '$G')\" = radio_unit=meshzero.service ]"
printf 'fav=meshterm' > "$G" # no line end at the end
run --link-ground0 >/dev/null
check "ground0: added on its own line after a last line with no line end" "[ \"\$(sed -n 2p '$G')\" = radio_unit=hoptics-radio.service ] && [ \"\$(sed -n 1p '$G')\" = fav=meshterm ]"
run --unlink-ground0 >/dev/null
check "ground0: unlink takes only our line out" "[ \"\$(cat '$G')\" = fav=meshterm ]"
printf 'radio_unit=meshzero.service\n' > "$G"
run --unlink-ground0 >/dev/null
check "ground0: unlink leaves someone else's radio_unit" "grep -qx radio_unit=meshzero.service '$G'"
rm -f "$G"; ln -s "$T/elsewhere" "$G"
run --link-ground0 >/dev/null
check "ground0: a linked settings file is never written through" "[ ! -e '$T/elsewhere' ]"
rm -f "$G"
env -i HOME="$H" XDG_CONFIG_HOME="$T/xdg" sh "$T/open.sh" --link-ground0 >/dev/null
check "ground0: follows XDG_CONFIG_HOME like Ground0 does" "grep -qx radio_unit=hoptics-radio.service '$T/xdg/ground0/settings'"
mv "$B/ground0" "$T/ground0.off"
rm -rf "$H/.config"
run --link-ground0 >/dev/null
check "ground0: nothing written when Ground0 isn't installed" "[ -d /usr/lib/ground0 ] || [ ! -e '$G' ]"
mv "$T/ground0.off" "$B/ground0"

printf 'active\nactivating\nactive\n' > "$T/states.txt"; rm -f "$T/calls" "$T/sudo.log"
run > /dev/null 2>&1; rc=$?
check "open: starts the service through sudo" "grep -qx 'systemctl start hoptics-zero.service' '$T/sudo.log'"
check "open: waits through a restart until it stops" "[ \"\$(cat '$T/calls')\" = 4 ] && [ $rc = 0 ]"
touch "$T/sudo-fails"; rm -f "$T/calls"
if run > /dev/null 2>&1; then bad "open: a refused start is reported"; else ok "open: a refused start is reported"; fi
check "open: doesn't wait when it couldn't start" "[ ! -f '$T/calls' ]"
rm -f "$T/sudo-fails"
if run --bogus > /dev/null 2>&1; then bad "open: unknown options refused"; else ok "open: unknown options refused"; fi

# --- the uninstaller undoes what the installer adds
for p in /etc/sudoers.d/hoptics-zero applications/hoptics-zero.desktop share/images/hoptics_100.png /usr/local/bin/hoptics-open \
  /usr/local/bin/hoptics-zero-uninstall hoptics-radio.service lightdm.service.d/hoptics-tv.conf meshzero; do
  check "uninstall removes or restores $p" "grep -q '$p' '$D/hoptics-uninstall.sh'"
done

[ "$fails" = 0 ] && echo "launcher_test: all ok" || { echo "launcher_test: $fails failed"; exit 1; }
