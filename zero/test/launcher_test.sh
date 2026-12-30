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

for f in install.sh hoptics-open.sh hoptics-hold.sh hoptics-uninstall.sh hoptics-update.sh hoptics-tv.sh hoptics-cap-pins.sh hoptics-tv-mode.sh hoptics-logo.sh; do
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
check "the stock boot logo is stopped first" "grep -q '^ExecStartPre=+-/usr/bin/systemctl --no-block stop fb_load.service' '$D/hoptics-zero.service'"
check "the splash lets go of the screen first" "grep -q '^ExecStartPre=+-/usr/bin/systemctl stop hoptics-splash.service' '$D/hoptics-zero.service'"
check "the splash is turned on and off with Hoptics" "grep -qx 'Also=hoptics-splash.service' '$D/hoptics-zero.service'"
check "the splash takes the stock logo's place" "grep -q '^ExecStartPre=+-/usr/bin/systemctl --no-block stop fb_load.service' '$D/hoptics-splash.service' && ! grep -q '^OnFailure=' '$D/hoptics-splash.service'"
check "the splash may use a screen that isn't there yet" "grep -qx 'DeviceAllow=char-fb rw' '$D/hoptics-splash.service' && ! grep -q '^DeviceAllow=/dev/' '$D/hoptics-splash.service'"
check "and woken after it stops" "grep -q '^ExecStopPost=+-/usr/bin/pkill -CONT -f M5CardputerZero' '$D/hoptics-zero.service'"
check "radio conflicts with MeshCoreRPI" "grep -Eq '^Conflicts=.*raspberrypimc-companion\.service' '$D/hoptics-radio.service'"
if command -v systemd-analyze >/dev/null; then
  mkdir -p "$T/units"
  for u in hoptics-radio.service hoptics-splash.service hoptics-zero.service hoptics-update.service hoptics-update.path hoptics-tv.service hoptics-tv.path hoptics-logo.service hoptics-logo.path; do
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

# --- hoptics-tv-mode: the TV's HDMI mode in the kernel's boot line (a copy here, through HOPTICS_CMDLINE)
B="$T/cmdline.txt"; M="$T/tv-mode"
tvm() { HOPTICS_CMDLINE="$B" HOPTICS_TVMODE_MARK="$M" sh "$D/hoptics-tv-mode.sh" "$@"; }
ORIG='console=tty1 root=PARTUUID=5199adf2-02 rootfstype=ext4 fsck.repair=yes rootwait quiet fbcon=map:off'
printf '%s\n' "$ORIG" > "$B"
tvm 1080p > /dev/null
check "tv-mode: 1080p added at the end, the rest kept" "[ \"\$(cat '$B')\" = '$ORIG video=HDMI-A-1:1920x1080MR@60' ]"
check "tv-mode: still one line" "[ \"\$(wc -l < '$B')\" = 1 ]"
check "tv-mode: the old line backed up" "[ \"\$(cat '$B.hoptics-bak')\" = '$ORIG' ]"
check "tv-mode: marked as Hoptics' own" "grep -q 1920x1080 '$M'"
tvm 1080p > /dev/null
check "tv-mode: setting it twice changes nothing" "[ \"\$(grep -o 'video=HDMI-A-1' '$B' | wc -l)\" = 1 ]"
tvm 720p > /dev/null
check "tv-mode: 720p replaces 1080p" "grep -q ' video=HDMI-A-1:1280x720@60\$' '$B' && ! grep -q 1920x1080 '$B'"
check "tv-mode: the backup is the first line, kept" "[ \"\$(cat '$B.hoptics-bak')\" = '$ORIG' ]"
tvm auto > /dev/null
check "tv-mode: auto gives the line back" "[ \"\$(cat '$B')\" = '$ORIG' ] && [ ! -e '$M' ]"
check "tv-mode: shows what's set" "tvm | grep -q 'auto'"
printf '%s  video=HDMI-A-1:1024x768@60  \r\n' "$ORIG" > "$B"
tvm 1080p > /dev/null
check "tv-mode: a mode set by hand is replaced, spaces tidied" "[ \"\$(cat '$B')\" = '$ORIG video=HDMI-A-1:1920x1080MR@60' ]"
printf '%s video=HDMI-A-1:1920x1080@60D\n' "$ORIG" > "$B"
tvm 1080p > /dev/null
check "tv-mode: the setting of before 0.16.11 is replaced" "[ \"\$(cat '$B')\" = '$ORIG video=HDMI-A-1:1920x1080MR@60' ]"
printf '%s\nsecond line\n' "$ORIG" > "$B"; cp "$B" "$T/two"
if tvm 1080p > /dev/null 2>&1; then bad "tv-mode: a two-line boot file is refused"; else ok "tv-mode: a two-line boot file is refused"; fi
check "tv-mode: and left as it was" "cmp -s '$B' '$T/two'"
: > "$B"
if tvm 1080p > /dev/null 2>&1; then bad "tv-mode: an empty boot file is refused"; else ok "tv-mode: an empty boot file is refused"; fi
printf '%s\n' "$ORIG" > "$T/real"; rm -f "$B"; ln -s "$T/real" "$B"
if tvm 1080p > /dev/null 2>&1; then bad "tv-mode: a symlinked boot file is refused"; else ok "tv-mode: a symlinked boot file is refused"; fi
rm -f "$B"
if tvm 4k > /dev/null 2>&1; then bad "tv-mode: unknown modes refused"; else ok "tv-mode: unknown modes refused"; fi
check "install: --tv-mode runs it" "grep -q 'hoptics-tv-mode.sh \"\$TVMODE\"' '$D/install.sh' && grep -q 'ln -sfn /usr/local/lib/hoptics-zero/hoptics-tv-mode.sh /usr/local/bin/hoptics-tv-mode' '$D/install.sh'"

# --- the RTL-SDR waterfall: its own rtl_sdr goes where hx_sdr.cpp runs it from, and every stick the code starts for is
# one the udev rule opens to the service (the same ids, both ways)
check "install: the bundled rtl_sdr and rtl_test" "grep -q 'for p in rtl_sdr rtl_test' '$D/install.sh' && grep -q 'install -m 0755 -o root -g root \"\$p\" \"/usr/local/lib/hoptics-zero/\$p\"' '$D/install.sh' && grep -q 'libDir() + \"/rtl_sdr\"' '$Z/hx_sdr.cpp' && grep -q ': \"/usr/local/lib/hoptics-zero\"' '$Z/zero_paths.h'"
check "install: no apt rtl-sdr when Hoptics' own is there" "grep -q 'BUNDLED_SDR\" = 1 \] || command -v rtl_sdr' '$D/install.sh'"
code_ids=$(grep -o '{0x[0-9a-f]\{4\}, 0x[0-9a-f]\{4\}}' "$Z/hx_sdr.cpp" | tr -d '{}x ' | sed 's/^0//; s/,0/:/' | sort)
rule_ids=$(sed -n 's/^SUBSYSTEM=="usb", ATTR{idVendor}=="\([0-9a-f]\{4\}\)", ATTR{idProduct}=="\([0-9a-f]\{4\}\)", MODE="0660", GROUP="plugdev"$/\1:\2/p' "$D/90-hoptics-rtlsdr.rules" | sort)
n_ids=$(echo "$code_ids" | grep -c .)
check "udev: the rule and hx_sdr.cpp list the same $n_ids sticks" "[ \"$n_ids\" -ge 40 ] && [ \"$code_ids\" = \"$rule_ids\" ] && echo \"$code_ids\" | grep -qx 0bda:2838"
check "build: ships rtl_sdr with its licences and source" "grep -q 'sdr/build.sh' '$Z/build.sh' && grep -q 'source/rtl-sdr-blog.tar.gz' '$Z/build.sh' && grep -q 'source/libusb.tar.gz' '$Z/build.sh'"
check "sdr/build.sh: both sources pinned to a commit" "[ \$(grep -c '^fetch [a-z-]* https://github.com/[^ ]* [^ ]* [0-9a-f]\{40\}$' '$Z/sdr/build.sh') = 2 ]"

# --- the package (zero/deb): the same settings, sudo rule and services as the installer; zero/test/deb_live.sh runs it
for f in postinst prerm postrm hoptics-boot.sh hoptics-import.sh hoptics-uninstall.sh; do
  check "deb: $f parses" "sh -n '$Z/deb/$f'"
done
check "deb: the installer's sudo rule, word for word" "[ \"\$(grep -A0 \"^ *printf '# Hoptics Zero\" '$D/install.sh' | tr -d ' ')\" = \"\$(grep -A0 \"^ *printf '# Hoptics Zero\" '$Z/deb/postinst' | tr -d ' ')\" ]"
check "deb: the updater checks the checksum and what the package says it is" "grep -q 'get SHA256SUMS-deb.txt' '$D/hoptics-update.sh' && grep -q 'dpkg-deb --showformat' '$D/hoptics-update.sh' && grep -q -- '--no-remove' '$D/hoptics-update.sh'"
check "deb: install.sh refuses to run over the package" "grep -q '/usr/lib/hoptics-zero/hoptics-update.sh' '$D/install.sh'"

# --- the updater's "tools" word: two fixed packages, nothing removed, and no other word gets anywhere near apt
UB="$T/ubin"; mkdir -p "$UB" "$T/uapp" "$T/uout"
sed -e "s#^REQ=.*#REQ=$T/uapp/update-request#" -e "s#^OUT=.*#OUT=$T/uout#" -e "s#^LIB=.*#LIB=$T/ulib#" "$D/hoptics-update.sh" > "$T/upd.sh"
printf '#!/bin/sh\necho "$*" >> "%s/apt.log"\n[ "$1" = install ] && [ -f "%s/apt-fails" ] && exit 100\nexit 0\n' "$T" "$T" > "$UB/apt-get"
printf '#!/bin/sh\nexit 7\n' > "$UB/curl"
chmod +x "$UB"/*
ask() { rm -f "$T/apt.log"; printf '%s' "$1" > "$T/uapp/update-request"; PATH="$UB:$PATH" sh "$T/upd.sh" > /dev/null 2>&1; }
ask tools
check "updater tools: installs exactly the two, removes nothing" "grep -q '^install .*--no-remove.* rpicam-apps zbar-tools\$' '$T/apt.log' && [ \"\$(grep -c '^install' '$T/apt.log')\" = 1 ]"
check "updater tools: says done" "[ \"\$(cat '$T/uout/tools-status')\" = state=done ]"
check "updater tools: the request is taken away, the update's own status untouched" "[ ! -e '$T/uapp/update-request' ] && [ ! -e '$T/uout/status' ]"
: > "$T/apt-fails"; ask tools; rm -f "$T/apt-fails"
check "updater tools: says when it can't" "grep -qx 'state=error' '$T/uout/tools-status' && grep -q '^msg=' '$T/uout/tools-status'"
for w in 'tools vim' 'tools;reboot' toolsx apt check ''; do
  ask "$w"
  check "updater: no apt for '$w'" "[ ! -e '$T/apt.log' ]"
done

# --- the power-on picture: swapped, put back, and left alone when anything is off
L="$T/logo"; mkdir -p "$L"
printf '#!/bin/sh\n[ "$1" = --power-on ] && grep -q STOCK "$2" && { [ $# -lt 4 ] || [ -s "$4" ]; } && echo "${4:+MINE }HOPTICS" > "$3"\n' > "$T/fake-splash"; chmod 755 "$T/fake-splash"
mkdir -p "$T/data"
logo() { HOPTICS_SPLASH_DIR="$T/data" HOPTICS_BOOT_DIR="$L" HOPTICS_SPLASH="$T/fake-splash" HOPTICS_LOGO_KEEP="$T/logo-keep" sh "$D/hoptics-logo.sh" "$@" > "$T/logo-out" 2>&1; }
printf 'gpu_mem=128\r\nsplash_screen=a_b.bin\r\n' > "$L/config.txt"; echo STOCK > "$L/a_b.bin"
check "logo: starts as stock" "logo && grep -qx stock '$T/logo-out'"
check "logo: hoptics, with the stock one kept" "logo hoptics && grep -qx HOPTICS '$L/a_b.bin' && grep -qx STOCK '$L/a_b.bin.hoptics-bak'"
check "logo: twice is the same" "logo hoptics && grep -qx HOPTICS '$L/a_b.bin' && grep -qx STOCK '$L/a_b.bin.hoptics-bak' && logo && grep -qx hoptics '$T/logo-out'"
check "logo: restore isn't a choice to keep" "logo restore && grep -qx STOCK '$L/a_b.bin' && [ ! -e '$T/logo-keep' ] && logo hoptics"
check "logo: stock again, kept as the choice, nothing left behind" "logo stock && [ -e '$T/logo-keep' ] && grep -qx STOCK '$L/a_b.bin' && [ \"\$(ls '$L' | wc -l)\" = 2 ]"
check "logo: installs leave a picked stock one alone" "grep -q '! -e /etc/hoptics-zero/logo-stock' '$D/install.sh'"
# your own picture, picked in Settings (Hoptics Zero leaves the pick, the picture and a request)
pick() { printf '%s' "$1" > "$T/data/splash"; echo 1 > "$T/data/logo-request"; }
pick 2
check "logo: an animation picked leaves a stock one alone" "logo request && grep -qx STOCK '$L/a_b.bin' && [ -e '$T/logo-keep' ] && [ ! -e '$T/data/logo-request' ]"
pick 5; echo PIXELS > "$T/data/splash.565"
check "logo: your own picture, asked for" "logo request && grep -qx 'MINE HOPTICS' '$L/a_b.bin' && [ ! -e '$T/logo-keep' ] && [ ! -e '$T/data/logo-request' ]"
check "logo: an update keeps yours" "logo hoptics && grep -qx 'MINE HOPTICS' '$L/a_b.bin' && grep -q already '$T/logo-out' && grep -qx STOCK '$L/a_b.bin.hoptics-bak'"
: > "$T/data/splash.565"
check "logo: a picture that's no good: Hoptics' own" "logo hoptics && grep -qx HOPTICS '$L/a_b.bin'"
echo PIXELS > "$T/data/splash.565"; pick 6
check "logo: a mix has Hoptics' at power-on" "logo request && grep -qx HOPTICS '$L/a_b.bin'"
rm -f "$T/data/splash"; echo 5 > "$T/five"; ln -s "$T/five" "$T/data/splash" 2>/dev/null || true
check "logo: no pick read through a link" "[ ! -L '$T/data/splash' ] || { logo request && grep -qx HOPTICS '$L/a_b.bin'; }"
rm -f "$T/data/splash"; echo 1 > "$T/data/logo-request"
mv "$L/config.txt" "$T/config.was"
check "logo: a request is used up even when it can't be done" "! logo request && [ ! -e '$T/data/logo-request' ]"
mv "$T/config.was" "$L/config.txt"; logo restore || true
echo OTHER > "$L/a_b.bin"
check "logo: another kind of file is left alone" "! logo hoptics && grep -qx OTHER '$L/a_b.bin' && [ \"\$(ls '$L' | wc -l)\" = 2 ]"
for n in '' ../x /etc/passwd .hidden 'a b' 'a;b'; do
  printf 'splash_screen=%s\n' "$n" > "$L/config.txt"
  check "logo: no to the name '$n'" "! logo hoptics"
done

# --- the uninstaller undoes what the installer adds
for p in /usr/local/bin/hoptics-rtl-test /etc/sudoers.d/hoptics-zero applications/hoptics-zero.desktop share/images/hoptics_100.png /usr/local/bin/hoptics-open /usr/local/bin/hoptics-tv-mode tv-mode hoptics-splash.service fb_load.service.d/hoptics.conf hoptics-logo.service hoptics-logo.path /usr/local/bin/hoptics-logo \
  /usr/local/bin/hoptics-zero-uninstall hoptics-radio.service lightdm.service.d/hoptics-tv.conf meshzero; do
  check "uninstall removes or restores $p" "grep -q '$p' '$D/hoptics-uninstall.sh'"
done

# --- the one-line install (zero/get.sh): the updater's checks, nothing weaker
G="$Z/get.sh"
check "get.sh: parses" "sh -n '$G'"
check "get.sh: HTTPS only, no redirects" "grep -q -- '--proto =https --tlsv1.2 --max-redirs 0' '$G'"
check "get.sh: the same place the updater downloads from" "[ \"\$(grep -o '^ *BASE=.*' '$G' | tr -d ' ')\" = \"\$(grep -o '^BASE=.*' '$D/hoptics-update.sh')\" ]"
check "get.sh: runs only when whole (main on the last line)" "[ \"\$(tail -n 1 '$G')\" = 'main \"\$@\"' ]"
check "get.sh: the installer adds the QR tools (no terminal when piped)" "grep -q 'HOPTICS_INSTALL_TOOLS=1 sh ./install.sh' '$G' && grep -q 'HOPTICS_INSTALL_TOOLS:-}\" = 1' '$D/install.sh'"
check "get.sh: the checksum must match" "grep -q '\\[ \"\$WANT\" = \"\$GOT\" \\]' '$G'"
check "get.sh: archive names vetted as the updater does" "grep -qF \"\$(grep -o \"grep -Evq '[^']*'\" '$D/hoptics-update.sh')\" '$G' && grep -q 'type f ! -type d' '$G'"
if [ "$(id -u)" != 0 ]; then
  check "get.sh: refuses without root, before downloading" "! sh '$G' > '$T/get.out' 2>&1 && grep -q 'run it with sudo' '$T/get.out'"
fi

[ "$fails" = 0 ] && echo "launcher_test: all ok" || { echo "launcher_test: $fails failed"; exit 1; }
