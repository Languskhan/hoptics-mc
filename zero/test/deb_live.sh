#!/usr/bin/env bash
# The .deb on a running system: a container with its own systemd, apt and sudo, and stand-ins for the two programs, the
# download server and MeshZero. Installs it fresh, over a script install, updates it as ctrl+U does (tampered downloads
# too), removes it and installs it again. Needs docker. MIT licence.
#   zero/test/deb_live.sh [IMAGE] [REAL.deb]     IMAGE: debian:trixie (what the Zero runs) unless you name another
set -euo pipefail
Z="$(cd "$(dirname "$0")/.." && pwd)"; IMAGE=${1:-debian:trixie}; REAL=${2:-}
N=hz-deb-test-$$; T=$(mktemp -d); fails=0
trap 'docker rm -f "$N" >/dev/null 2>&1 || true; rm -rf "$T"' EXIT
in_() { docker exec -i "$N" sh -c "umask 022; $1"; }
check() { if in_ "$2" >"$T/out" 2>&1; then echo "ok   $1"; else echo "FAIL $1"; sed 's/^/       /' "$T/out" | tail -n 15; fails=$((fails + 1)); fi; }
boot() { # a fresh machine
  docker rm -f "$N" >/dev/null 2>&1 || true
  docker run -d --name "$N" --privileged --cgroupns=private --network none --hostname zero --add-host zero:127.0.1.1 --tmpfs /run --tmpfs /tmp hz-deb-test /sbin/init >/dev/null
  for _ in $(seq 60); do case "$(in_ 'systemctl is-system-running' 2>/dev/null || true)" in running|degraded) break ;; esac; sleep 1; done
  docker cp -q "$T/x" "$N:/srv/x"
  in_ 'useradd -m -s /bin/bash pi; echo "pi ALL=(ALL) NOPASSWD: ALL" > /etc/sudoers.d/pi; chmod 440 /etc/sudoers.d/pi; mknod -m 660 /dev/spidev0.1 c 1 3; mknod -m 660 /dev/i2c-1 c 1 3; chmod -R a+rX /srv/x
    printf "[Unit]\nDescription=MeshZero stand-in\n[Service]\nExecStart=/bin/sleep infinity\n[Install]\nWantedBy=multi-user.target\n" > /etc/systemd/system/meshzero.service
    systemctl daemon-reload; systemctl enable --now meshzero 2>/dev/null
    mv /usr/bin/curl /usr/bin/curl.real; install -m 0755 /srv/x/curl /usr/bin/curl; mkdir -p /srv/pub
    mkdir -p /usr/share/APPLaunch/applications /usr/share/APPLaunch/share/images'
}
docker build -q -t hz-deb-test - >/dev/null <<D
FROM $IMAGE
RUN command -v systemctl >/dev/null && command -v sudo >/dev/null && command -v curl >/dev/null && command -v udevadm >/dev/null && command -v ip >/dev/null || (apt-get update -qq && apt-get install -y -qq --no-install-recommends systemd systemd-sysv udev sudo procps curl ca-certificates dbus passwd iproute2 kmod >/dev/null)
D
ARCH=$(docker run --rm hz-deb-test dpkg --print-architecture)

# --- stand-in builds: the real scripts and units, programs that only wait
mkdir -p "$T/x"
make_build() { # version, folder
  mkdir -p "$2/hoptics-zero/licenses"; cp -r "$Z/dist/." "$2/hoptics-zero/"
  for p in hoptics-zero hoptics-radio; do printf '#!/bin/sh\n# %s\nexec sleep infinity\n' "$1" > "$2/hoptics-zero/$p"; done
  for p in rtl_sdr rtl_test hoptics-splash; do printf '#!/bin/sh\nexit 0\n' > "$2/hoptics-zero/$p"; done
  echo "$1" > "$2/hoptics-zero/version"; echo stand-in > "$2/hoptics-zero/licenses/x.txt"
  chmod 0755 "$2"/hoptics-zero/*.sh "$2"/hoptics-zero/hoptics-{zero,radio}
  DEB_ARCH=$ARCH bash "$Z/deb/build.sh" "$2/hoptics-zero" "$2" >/dev/null
}
# a stand-in for the stock boot logo's service
fb_unit='printf "[Unit]\nDescription=Stock logo stand-in\nDefaultDependencies=no\n[Service]\nExecStart=/bin/sleep infinity\n[Install]\nWantedBy=sysinit.target\n" > /etc/systemd/system/fb_load.service; systemctl daemon-reload; systemctl enable fb_load'
make_build 9.1.0-beta "$T/x/v1"; make_build 9.2.0-beta "$T/x/v2"
sed -i 's/ = aarch64 / != x /' "$T/x/v1/hoptics-zero/install.sh" # (the script install on this machine's own processor)
# another package under our file name
mkdir -p "$T/evil/DEBIAN"; printf 'Package: evil\nVersion: 9.2.0~beta\nArchitecture: %s\nMaintainer: x <x@x>\nDescription: x\n' "$ARCH" > "$T/evil/DEBIAN/control"
dpkg-deb -Zxz --root-owner-group -b "$T/evil" "$T/x/evil.deb" >/dev/null
printf '#!/bin/sh\nwhile [ $# -gt 1 ]; do [ "$1" = -o ] && o=$2; shift; done\nexec cp "/srv/pub/${1##*/}" "$o"\n' > "$T/x/curl"
publish='rm -f /srv/pub/*; cp /srv/x/v2/hoptics-zero.deb /srv/x/v2/SHA256SUMS-deb.txt /srv/pub/; echo 9.2.0-beta > /srv/pub/version.txt'
ask() { in_ "rm -f /var/lib/hoptics-update/status; echo $1 > /var/lib/hoptics-zero/update-request; for i in \$(seq 90); do grep -Eq 'state=(done|error|available|current)' /var/lib/hoptics-update/status 2>/dev/null && break; sleep 1; done; sleep 1"; }
up='systemctl is-active hoptics-radio hoptics-zero hoptics-update.path hoptics-tv.path hoptics-logo.path'
inst() { echo "sudo -u pi sudo apt-get install -y --no-install-recommends $1"; }

echo "== a fresh Zero"; boot
check "apt installs it" "$(inst /srv/x/v1/hoptics-zero.deb)"
check "everything is running" "$up"
check "and on at boot" "systemctl is-enabled hoptics-radio hoptics-zero hoptics-splash hoptics-update.path hoptics-tv.path hoptics-logo.path"
check "each program runs as its own user" "[ \"\$(ps -o user= -p \$(systemctl show -p MainPID --value hoptics-zero))\" = hoptics ] && ps -o user:20= -p \$(systemctl show -p MainPID --value hoptics-radio) | grep -qx 'hoptics-radio *'"
# the start-up splash and the stock logo, which sysinit.target starts again with anything started later
check "installing doesn't start the splash over Hoptics" "[ -d /run/hoptics-splash ] && ! systemctl is-active hoptics-splash && [ \"\$(systemctl show -p ExecMainStartTimestampMonotonic --value hoptics-splash)\" = 0 ]"
in_ "rm -rf /run/hoptics-splash; $fb_unit; systemctl start fb_load" >/dev/null 2>&1 || true # as at the next boot
check "the stock logo runs until the splash does" "systemctl is-active fb_load && [ ! -e /run/hoptics-splash ]"
in_ 'systemctl start hoptics-splash; sleep 1' >/dev/null 2>&1 || true
check "the splash stops it" "[ -d /run/hoptics-splash ] && ! systemctl is-active fb_load"
in_ 'systemctl start sysinit.target; systemctl start fb_load hoptics-splash; sleep 1' >/dev/null 2>&1 || true
check "and it stays off, and the splash runs once a boot" "! systemctl is-active fb_load && ! systemctl is-active hoptics-splash && [ \"\$(systemctl show -p ConditionResult --value fb_load)\" = no ] && [ \"\$(systemctl show -p ConditionResult --value hoptics-splash)\" = no ]"
check "a splash picked in Settings starts the power-on picture's helper" "printf 5 > /var/lib/hoptics-zero/splash; echo 1 > /var/lib/hoptics-zero/logo-request; for i in 1 2 3 4 5 6 7 8 9 10; do [ -e /var/lib/hoptics-zero/logo-request ] || break; sleep .5; done; rm -f /var/lib/hoptics-zero/splash; [ ! -e /var/lib/hoptics-zero/logo-request ] && systemctl is-active hoptics-logo.path"
check "MeshZero is off" "! systemctl is-active meshzero && ! systemctl is-enabled meshzero"
check "the sudo rule: three commands for pi, valid" "visudo -c && grep -qx 'pi ALL=(root) NOPASSWD: /usr/bin/systemctl start hoptics-zero.service, /usr/bin/systemctl start hoptics-radio.service, /usr/bin/systemctl stop hoptics-radio.service' /etc/sudoers.d/hoptics-zero && [ \"\$(stat -c %a:%U /etc/sudoers.d/hoptics-zero)\" = 440:root ]"
check "nothing in /usr/local" "! find /usr/local -name '*hoptics*' | grep ."
check "the packaged files are whole" "dpkg --verify hoptics-zero && ! dpkg --verify hoptics-zero | grep ."
check "the units verify" "systemd-analyze verify --man=no hoptics-radio.service hoptics-splash.service hoptics-zero.service hoptics-update.service hoptics-tv.service hoptics-logo.service"
check "the script installer refuses to run over it" "cd /srv/x/v1/hoptics-zero && ! sh ./install.sh && [ ! -e /usr/local/lib/hoptics-zero ]"
in_ 'mkdir -p /var/lib/hoptics-radio/identity; echo KEY1 > /var/lib/hoptics-radio/identity/_main.id; echo "# mine" >> /etc/hoptics-zero/hoptics-zero.env'

echo "== updates (ctrl+U)"
in_ "$publish"; ask check
check "a check finds the new one" "grep -qx state=available /var/lib/hoptics-update/status && grep -qx latest=9.2.0-beta /var/lib/hoptics-update/status"
still='[ "$(dpkg-query -W -f "\${Version}" hoptics-zero)" = 9.1.0~beta ]'
in_ 'echo x >> /srv/pub/hoptics-zero.deb'; ask install
check "a tampered download is refused" "grep -q 'checksum' /var/lib/hoptics-update/status && $still"
in_ "$publish; cp /srv/x/evil.deb /srv/pub/hoptics-zero.deb; cd /srv/pub && sha256sum hoptics-zero.deb > SHA256SUMS-deb.txt"; ask install
check "another package under our name is refused" "grep -q \"isn't Hoptics Zero\" /var/lib/hoptics-update/status && $still && ! dpkg -s evil"
in_ "$publish; cp /srv/x/v1/hoptics-zero.deb /srv/pub/; cd /srv/pub && sha256sum hoptics-zero.deb > SHA256SUMS-deb.txt"; ask install
check "an old version announced as new is refused" "grep -q \"isn't Hoptics Zero\" /var/lib/hoptics-update/status && $still"
in_ "$publish"; ask install
check "a good one installs" "grep -qx state=done /var/lib/hoptics-update/status && [ \"\$(dpkg-query -W -f '\${Version}' hoptics-zero)\" = 9.2.0~beta ] && grep -qx 9.2.0-beta /usr/lib/hoptics-zero/version && [ -f /var/lib/hoptics-update/previous/hoptics-zero ]"
check "the new programs are running" "$up && tr '\\0' ' ' < /proc/\$(systemctl show -p MainPID --value hoptics-zero)/cmdline && [ \$(systemctl show -p ActiveEnterTimestampMonotonic --value hoptics-zero) -gt 0 ] && grep -q 9.2.0 /usr/bin/hoptics-zero"
check "settings and identity kept" "grep -qx '# mine' /etc/hoptics-zero/hoptics-zero.env && grep -qx KEY1 /var/lib/hoptics-radio/identity/_main.id"
ask check
check "then it's up to date" "grep -qx state=current /var/lib/hoptics-update/status"
check "home screen at boot: refused with no launcher" "! hoptics-boot launcher"
in_ 'printf "[Desktop Entry]\nName=x\n" > /usr/share/APPLaunch/applications/other.desktop; hoptics-boot launcher' >/dev/null 2>&1
check "home screen at boot: set, and the splash off with it" "[ \"\$(hoptics-boot)\" = launcher ] && ! systemctl is-enabled hoptics-zero && ! systemctl is-enabled hoptics-splash"
check "reinstalling keeps that choice" "apt-get install -y --reinstall --no-install-recommends /srv/x/v2/hoptics-zero.deb && [ \"\$(hoptics-boot)\" = launcher ] && ! systemctl is-enabled hoptics-zero"

echo "== removal"
check "apt removes it" "sudo -u pi sudo apt-get remove -y hoptics-zero"
check "nothing of it is left running or linked" "! systemctl is-active hoptics-radio && ! ls /etc/systemd/system/*/hoptics-* && [ ! -e /etc/sudoers.d/hoptics-zero ] && [ ! -e /usr/share/APPLaunch/applications/hoptics-zero.desktop ] && [ ! -e /usr/lib/hoptics-zero ]"
check "other apps' entries are left alone" "[ -f /usr/share/APPLaunch/applications/other.desktop ]"
check "MeshZero is back" "systemctl is-active meshzero && systemctl is-enabled meshzero"
check "the identity is kept" "grep -qx KEY1 /var/lib/hoptics-radio/identity/_main.id"
check "installing again: same node, running" "$(inst /srv/x/v2/hoptics-zero.deb) && systemctl is-active hoptics-radio && systemctl is-enabled hoptics-radio && grep -qx KEY1 /var/lib/hoptics-radio/identity/_main.id && ! systemctl is-active meshzero"
check "a purge keeps the identity too" "apt-get purge -y hoptics-zero && [ ! -e /etc/hoptics-zero ] && [ ! -e /etc/sudoers.d/hoptics-zero ] && grep -qx KEY1 /var/lib/hoptics-radio/identity/_main.id"

echo "== over an install made with the script"; boot
check "the script install works" "cd /srv/x/v1/hoptics-zero && sudo -u pi sudo sh ./install.sh < /dev/null && systemctl is-active hoptics-radio hoptics-zero && [ -x /usr/local/bin/hoptics-zero ]"
in_ 'mkdir -p /var/lib/hoptics-radio/identity; echo KEY2 > /var/lib/hoptics-radio/identity/_main.id; echo "# mine" >> /etc/hoptics-zero/hoptics-zero.env'
check "the package installs over it" "$(inst /srv/x/v2/hoptics-zero.deb)"
check "nothing of the script install is left" "! find /usr/local /etc/systemd /etc/udev /etc/modprobe.d -name '*hoptics*' ! -type l | grep . && ! find /etc/systemd/system -xtype l | grep hoptics"
check "the package's own programs run" "$up && [ \"\$(systemctl show -p FragmentPath --value hoptics-zero)\" = /usr/lib/systemd/system/hoptics-zero.service ] && systemctl is-enabled hoptics-radio hoptics-zero"
check "settings and identity kept" "grep -qx '# mine' /etc/hoptics-zero/hoptics-zero.env && grep -qx KEY2 /var/lib/hoptics-radio/identity/_main.id"
check "removing it still brings MeshZero back" "apt-get remove -y hoptics-zero && systemctl is-active meshzero"

echo "== coming from a MeshCoreRPI companion"; boot
in_ 'mkdir -p /var/lib/raspberrypimc/userdata/identity; cd /var/lib/raspberrypimc/userdata; echo KEY3 > identity/_main.id; echo c > contacts3; ln -s /etc/shadow stolen'
check "its identity and contacts are carried over, private, links left out" "$(inst /srv/x/v1/hoptics-zero.deb) && grep -qx KEY3 /var/lib/hoptics-radio/identity/_main.id && [ -f /var/lib/hoptics-radio/contacts3 ] && [ ! -e /var/lib/hoptics-radio/stolen ] && [ \"\$(stat -c %U:%a /var/lib/hoptics-radio/identity/_main.id)\" = hoptics-radio:600 ]"

if [ -n "$REAL" ]; then
  echo "== the real package"; boot
  docker cp -q "$REAL" "$N:/srv/real.deb"
  check "it installs" "$(inst /srv/real.deb) && [ \"\$(dpkg-query -W -f '\${Status}' hoptics-zero)\" = 'install ok installed' ] && dpkg --verify hoptics-zero"
fi
[ "$fails" = 0 ] && echo "deb_live: all ok" || { echo "deb_live: $fails failed"; exit 1; }
