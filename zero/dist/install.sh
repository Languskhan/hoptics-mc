#!/bin/sh
# Installs (or updates) Hoptics Zero on the Cardputer Zero: Hoptics Radio (MeshCore, driving the Cap LoRa-1262) and
# Hoptics Zero (the screens).  sudo ./install.sh [--import-from DIR] [--boot hoptics|launcher] [--tv-mode 1080p|720p|auto]
# Keeps /etc/hoptics-zero/hoptics-zero.env, the data in /var/lib/hoptics-zero and the radio's identity, contacts and
# channels in /var/lib/hoptics-radio on an update. --import-from DIR: on the first install, carry the radio's identity,
# contacts and channels over from another MeshCore companion's data folder (MeshCoreRPI's is found by itself).
# --boot hoptics (the default): Hoptics has the screen from boot. --boot launcher: the home screen (the M5Stack launcher
# or Ground0) comes up at boot and Hoptics opens from it; the radio runs from boot either way. Updates keep the choice.
# --tv-mode 1080p|720p: for a TV that shows only a zoomed-in corner of the dashboard, force that HDMI mode at boot
# (auto takes it out again); the same as sudo hoptics-tv-mode later. Takes a reboot.
set -eu
[ "$(id -u)" = 0 ] || { echo "run it with sudo: sudo ./install.sh"; exit 1; }
cd "$(dirname "$0")"
IMPORT=""
BOOT=""
TVMODE=""
while [ $# -gt 0 ]; do
  case "$1" in
    --import-from) [ $# -ge 2 ] || { echo "--import-from needs a folder"; exit 2; }; IMPORT="$2"; shift 2 ;;
    --boot) [ $# -ge 2 ] && case "$2" in hoptics|launcher) true ;; *) false ;; esac || { echo "--boot needs hoptics or launcher"; exit 2; }
      BOOT="$2"; shift 2 ;;
    --tv-mode) [ $# -ge 2 ] && case "$2" in 1080p|720p|auto) true ;; *) false ;; esac || { echo "--tv-mode needs 1080p, 720p or auto"; exit 2; }
      TVMODE="$2"; shift 2 ;;
    *) echo "unknown option: $1 (sudo ./install.sh [--import-from DIR] [--boot hoptics|launcher] [--tv-mode 1080p|720p|auto])"; exit 2 ;;
  esac
done
# the .deb and this script don't mix: units here would hide the package's own
if [ -e /usr/lib/hoptics-zero/hoptics-update.sh ]; then
  echo "Hoptics Zero is installed here as a package: update it with ctrl+U in Hoptics, or sudo apt install ./hoptics-zero.deb"
  echo "(to use this installer instead: sudo apt remove hoptics-zero, then run it again; your settings and identity stay)"
  exit 1
fi
[ "$(uname -m)" = aarch64 ] || { echo "this build is for the Cardputer Zero (aarch64), not $(uname -m)"; exit 1; }
install -d -m 0755 /etc/hoptics-zero
# the Zero's own user (the one the home screen runs as, pi on a stock Zero): who ran sudo, else the one found the first
# time (an update from ctrl+U runs as root with nobody's sudo)
OWNER=""
case "${SUDO_USER:-}" in ''|root) ;; *) OWNER=$SUDO_USER ;; esac
[ -n "$OWNER" ] || OWNER=$(head -c 32 /etc/hoptics-zero/launcher-user 2>/dev/null | tr -cd 'a-z0-9_-')
[ -n "$OWNER" ] || OWNER=pi
printf '%s' "$OWNER" | grep -Eq '^[a-z_][a-z0-9_-]{0,31}$' && id "$OWNER" >/dev/null 2>&1 || { echo "can't tell which user the Zero's home screen runs as (tried $OWNER): run this with sudo from that user"; exit 1; }
printf '%s\n' "$OWNER" > /etc/hoptics-zero/launcher-user
# where Hoptics opens at boot: what this install was asked for, else what the last one was, else Hoptics
[ -n "$BOOT" ] || BOOT=$(head -c 16 /etc/hoptics-zero/boot 2>/dev/null | tr -cd 'a-z')
case "$BOOT" in hoptics|launcher) ;; *) BOOT=hoptics ;; esac
APPS=/usr/share/APPLaunch
if [ "$BOOT" = launcher ] && [ ! -d "$APPS/applications" ]; then
  echo "--boot launcher: no M5Stack launcher or Ground0 here to open Hoptics from; using --boot hoptics"; BOOT=hoptics
fi
printf '%s\n' "$BOOT" > /etc/hoptics-zero/boot
id hoptics >/dev/null 2>&1 || useradd --system --no-create-home --home-dir /var/lib/hoptics-zero --shell /usr/sbin/nologin hoptics
for g in video input tty dialout plugdev; do getent group "$g" >/dev/null && usermod -aG "$g" hoptics; done
install -m 0755 -o root -g root hoptics-zero /usr/local/bin/hoptics-zero

# --- Hoptics Radio: MeshCore on the cap, run as its own user with only the radio's devices
for g in spi gpio i2c; do getent group "$g" >/dev/null || groupadd --system "$g"; done
id hoptics-radio >/dev/null 2>&1 || useradd --system --no-create-home --home-dir /var/lib/hoptics-radio --shell /usr/sbin/nologin hoptics-radio
usermod -aG spi,gpio,i2c hoptics-radio
install -m 0755 -o root -g root hoptics-radio /usr/local/bin/hoptics-radio
install -m 0644 hoptics-radio.service /etc/systemd/system/hoptics-radio.service
install -d -m 0755 /usr/local/lib/hoptics-zero
install -m 0755 -o root -g root hoptics-cap-pins.sh /usr/local/lib/hoptics-zero/hoptics-cap-pins.sh
install -m 0644 90-hoptics-cap.rules /etc/udev/rules.d/90-hoptics-cap.rules
REBOOT=""
if [ ! -e /dev/spidev0.1 ] || [ ! -e /dev/i2c-1 ]; then
  if command -v raspi-config >/dev/null; then
    [ -e /dev/spidev0.1 ] || { raspi-config nonint do_spi 0 && echo "turned SPI on (the cap's radio needs it)"; }
    [ -e /dev/i2c-1 ] || { raspi-config nonint do_i2c 0 && echo "turned I2C on (the cap's antenna switch needs it)"; }
    REBOOT=1
  else
    echo "SPI or I2C is off and raspi-config isn't here: turn both on, reboot, then run this again"; exit 1
  fi
fi
# only one program can drive the cap's radio. MeshZero (the stock Zero's mesh service, Meshtastic on the cap) holds it
# from boot and would leave Hoptics Radio hearing but never sending: it's turned off (hoptics-zero-uninstall turns it
# back on). Hoptics Radio's service conflicts with it, so whatever starts it later stops Hoptics Radio cleanly instead
# of the two fighting over the radio's pins.
if systemctl is-enabled meshzero >/dev/null 2>&1 || systemctl is-active meshzero >/dev/null 2>&1; then
  systemctl disable --now meshzero >/dev/null 2>&1 || true
  touch /etc/hoptics-zero/meshzero-was-on
  echo "turned MeshZero off: Hoptics Radio drives the cap now (sudo hoptics-zero-uninstall turns it back on)."
fi
if systemctl -q is-active meshtasticd 2>/dev/null; then
  echo "note: meshtasticd is running. If it's set up for the cap's radio (not a USB one), stop it: sudo systemctl disable --now meshtasticd"
fi
# a MeshCoreRPI companion is stopped too (it can be started again later)
OLD=/var/lib/raspberrypimc/userdata
if systemctl is-enabled raspberrypimc-companion >/dev/null 2>&1 || systemctl is-active raspberrypimc-companion >/dev/null 2>&1; then
  systemctl disable --now raspberrypimc-companion >/dev/null 2>&1 || true
  echo "stopped the MeshCoreRPI companion: Hoptics Radio drives the cap now."
  echo "  to go back: sudo systemctl disable --now hoptics-radio && sudo systemctl enable --now raspberrypimc-companion"
fi
# the first time: carry the radio's identity, contacts and channels over, so it stays the same node on the mesh.
# Only plain files and folders with plain names are copied (never links), made private to the radio.
DATA=/var/lib/hoptics-radio
[ -n "$IMPORT" ] || { [ -f "$OLD/identity/_main.id" ] && IMPORT="$OLD"; } || true
if [ -n "$IMPORT" ] && [ ! -f "$DATA/identity/_main.id" ]; then
  [ -f "$IMPORT/identity/_main.id" ] && [ ! -L "$IMPORT/identity/_main.id" ] || { echo "$IMPORT has no MeshCore identity (identity/_main.id)"; exit 1; }
  install -d -m 0700 -o hoptics-radio -g hoptics-radio "$DATA"
  (cd "$IMPORT" && find . -mindepth 1 -maxdepth 3 \( -type d -o -type f \) ! -name '.*' -print) | while IFS= read -r p; do
    case "$p" in *[!A-Za-z0-9._/-]*|*..*) continue ;; esac
    if [ -d "$IMPORT/$p" ] && [ ! -L "$IMPORT/$p" ]; then install -d -m 0700 -o hoptics-radio -g hoptics-radio "$DATA/$p"
    elif [ -f "$IMPORT/$p" ] && [ ! -L "$IMPORT/$p" ]; then install -m 0600 -o hoptics-radio -g hoptics-radio "$IMPORT/$p" "$DATA/$p"; fi
  done
  echo "carried the radio's identity, contacts and channels over from $IMPORT"
fi
command -v curl >/dev/null || echo "note: curl is missing, so the map can't download tiles (sudo apt install curl)"
install -d -m 0755 /usr/local/lib/hoptics-zero
install -m 0644 -o root -g root alerts.py /usr/local/lib/hoptics-zero/alerts.py
install -m 0644 -o root -g root reach.py /usr/local/lib/hoptics-zero/reach.py
# updates from the Zero itself (ctrl+U): a root helper, started when Hoptics Zero asks, that downloads, checks and
# installs a newer build; Hoptics Zero only asks and shows its status
install -m 0755 -o root -g root hoptics-update.sh /usr/local/lib/hoptics-zero/hoptics-update.sh
install -m 0644 hoptics-update.service /etc/systemd/system/hoptics-update.service
install -m 0644 hoptics-update.path /etc/systemd/system/hoptics-update.path
install -d -m 0755 -o root -g root /var/lib/hoptics-update
[ -f version ] && install -m 0644 -o root -g root version /usr/local/lib/hoptics-zero/version
# the TV switch (ctrl+D): a root helper that gives the TV on HDMI to Hoptics or to the Pi desktop when Hoptics Zero
# asks, and holds the desktop back while booting when Hoptics is set up to use a TV (--hdmi). Hoptics Zero only asks.
install -m 0755 -o root -g root hoptics-tv.sh /usr/local/lib/hoptics-zero/hoptics-tv.sh
ln -sfn /usr/local/lib/hoptics-zero/hoptics-tv.sh /usr/local/bin/hoptics-tv
install -m 0644 hoptics-tv.service /etc/systemd/system/hoptics-tv.service
install -m 0644 hoptics-tv.path /etc/systemd/system/hoptics-tv.path
install -d -m 0755 /etc/systemd/system/lightdm.service.d
install -m 0644 hoptics-tv-lightdm.conf /etc/systemd/system/lightdm.service.d/hoptics-tv.conf
# an install or update never takes the TV from a desktop that's running: it keeps it until ctrl+D or the next boot
if systemctl -q is-active lightdm 2>/dev/null; then
  install -d -m 0755 /run/hoptics-tv
  printf 'desktop\n' > /run/hoptics-tv/owner
  chmod 0644 /run/hoptics-tv/owner
fi
# builds for the field flasher: you copy them in (as pi), Hoptics only reads them
install -d -m 2750 -o "$OWNER" -g hoptics /var/lib/hoptics-firmware
[ -f /etc/hoptics-zero/hoptics-zero.env ] || install -m 0644 hoptics-zero.env /etc/hoptics-zero/hoptics-zero.env
install -m 0644 hoptics-zero.env /etc/hoptics-zero/hoptics-zero.env.example
# the 0.1 settings file had only the cap: add the phone-app relay that 0.2 turns on by default
if grep -qx "HOPTICS_ARGS=--radio cap=tcp:127.0.0.1:5000" /etc/hoptics-zero/hoptics-zero.env; then
  install -m 0644 hoptics-zero.env /etc/hoptics-zero/hoptics-zero.env
fi
grep -q -- "--app-port" /etc/hoptics-zero/hoptics-zero.env || echo "note: the phone-app relay is off in your settings; see /etc/hoptics-zero/hoptics-zero.env.example to turn it on"
install -m 0644 hoptics-zero.service /etc/systemd/system/hoptics-zero.service
# the start-up splash (turned on and off with hoptics-zero.service) and the power-on picture (sudo hoptics-logo)
install -m 0755 -o root -g root hoptics-splash /usr/local/lib/hoptics-zero/hoptics-splash
install -m 0644 hoptics-splash.service /etc/systemd/system/hoptics-splash.service
install -d -m 0755 /etc/systemd/system/fb_load.service.d
install -m 0644 hoptics-fb-load.conf /etc/systemd/system/fb_load.service.d/hoptics.conf
install -m 0755 -o root -g root hoptics-logo.sh /usr/local/lib/hoptics-zero/hoptics-logo.sh
ln -sfn /usr/local/lib/hoptics-zero/hoptics-logo.sh /usr/local/bin/hoptics-logo
install -m 0644 hoptics-logo.service /etc/systemd/system/hoptics-logo.service
install -m 0644 hoptics-logo.path /etc/systemd/system/hoptics-logo.path
if [ "$BOOT" = hoptics ] && [ ! -e /etc/hoptics-zero/logo-stock ]; then sh /usr/local/lib/hoptics-zero/hoptics-logo.sh hoptics || true; fi
install -m 0644 90-hoptics-backlight.rules /etc/udev/rules.d/90-hoptics-backlight.rules
install -m 0644 90-hoptics-rtlsdr.rules /etc/udev/rules.d/90-hoptics-rtlsdr.rules
udevadm control --reload && udevadm trigger --subsystem-match=backlight --subsystem-match=usb \
  --subsystem-match=leds --subsystem-match=spidev --subsystem-match=gpio --subsystem-match=i2c-dev || true
# the waterfall's sticks: keep the TV-tuner drivers off them (now and at every boot), so a stick plugged in before the
# install works without unplugging it
install -m 0644 hoptics-rtlsdr-blacklist.conf /etc/modprobe.d/hoptics-rtlsdr-blacklist.conf
# the waterfall's own rtl_sdr, built from the RTL-SDR Blog drivers (zero/sdr/build.sh): V3, V4 and V4 Lite (the V4's
# R828D tuner needs these drivers; Debian bookworm's rtl-sdr 0.6 can't tune it) and every other RTL2832U stick. It
# also lets go of the TV-tuner driver by itself. rtl_test checks a stick: sudo hoptics-rtl-test -t
for p in rtl_sdr rtl_test; do
  if [ -f "$p" ]; then install -m 0755 -o root -g root "$p" "/usr/local/lib/hoptics-zero/$p"; fi
done
if [ -x /usr/local/lib/hoptics-zero/rtl_test ]; then ln -sfn /usr/local/lib/hoptics-zero/rtl_test /usr/local/bin/hoptics-rtl-test; fi
BUNDLED_SDR=0
if [ -x /usr/local/lib/hoptics-zero/rtl_sdr ]; then BUNDLED_SDR=1; fi
for mod in dvb_usb_rtl28xxu rtl2832_sdr rtl2832 rtl2830; do modprobe -r "$mod" 2>/dev/null || true; done
# the optional tools, installed here when missing: QR scan (ctrl+S) zbar-tools and rpicam-apps, RTL-SDR waterfall
# (ctrl+W) rtl-sdr, field flasher esptool. At a terminal or from the one-line install (zero/get.sh); ctrl+U's updater
# runs with neither and only reports them. A failure (no internet) only leaves each feature saying what to install.
if { [ -t 0 ] || [ "${HOPTICS_INSTALL_TOOLS:-}" = 1 ]; } && command -v apt-get >/dev/null; then
  want=""
  command -v zbarimg >/dev/null || want="$want zbar-tools"
  command -v rpicam-still >/dev/null || want="$want rpicam-apps"
  [ "$BUNDLED_SDR" = 1 ] || command -v rtl_sdr >/dev/null || want="$want rtl-sdr"
  command -v esptool >/dev/null || command -v esptool.py >/dev/null || want="$want esptool"
  if [ -n "$want" ]; then
    echo "installing the optional tools:$want ..."
    # a fresh system's package lists can be empty or stale ("unable to locate package"): bring them up to date first
    apt-get update -q </dev/null >/dev/null 2>&1 || true
    # shellcheck disable=SC2086 # one word per package, from the fixed list above
    DEBIAN_FRONTEND=noninteractive apt-get install -y -q $want </dev/null >/dev/null 2>&1 \
      || echo "couldn't install them now (no internet?): later, sudo apt install$want"
  fi
  # rtl-sdr's own blacklist and udev rule arrive with it: drop the TV-tuner driver again and reread the rules
  for mod in dvb_usb_rtl28xxu rtl2832_sdr rtl2832 rtl2830; do modprobe -r "$mod" 2>/dev/null || true; done
  udevadm control --reload 2>/dev/null && udevadm trigger --subsystem-match=usb 2>/dev/null || true
fi
missing=""
for t in esptool:esptool rpicam-still:rpicam-apps zbarimg:zbar-tools python3:python3 rtl_sdr:rtl-sdr; do
  if [ "${t%%:*}" = rtl_sdr ] && [ "$BUNDLED_SDR" = 1 ]; then continue; fi # Hoptics' own is installed
  command -v "${t%%:*}" >/dev/null || { [ "${t%%:*}" = esptool ] && command -v esptool.py >/dev/null; } || missing="$missing ${t##*:}"
done
[ -z "$missing" ] || echo "optional tools not installed:$missing  (field flasher: esptool; QR scan: rpicam-apps zbar-tools; #alerts: python3; RTL-SDR waterfall: rtl-sdr)
  to add them: sudo apt install$missing"
# the home screen (the M5Stack launcher or Ground0): Hoptics in its list of apps, and a sudo rule that lets the Zero's
# user start Hoptics from it, and lets Ground0's radio switch start and stop Hoptics Radio. Nothing else is allowed.
install -m 0755 -o root -g root hoptics-open.sh /usr/local/lib/hoptics-zero/hoptics-open.sh
install -m 0755 -o root -g root hoptics-hold.sh /usr/local/lib/hoptics-zero/hoptics-hold.sh
ln -sfn /usr/local/lib/hoptics-zero/hoptics-open.sh /usr/local/bin/hoptics-open
install -m 0755 -o root -g root hoptics-tv-mode.sh /usr/local/lib/hoptics-zero/hoptics-tv-mode.sh
ln -sfn /usr/local/lib/hoptics-zero/hoptics-tv-mode.sh /usr/local/bin/hoptics-tv-mode
if [ -n "$TVMODE" ]; then
  sh /usr/local/lib/hoptics-zero/hoptics-tv-mode.sh "$TVMODE" || echo "couldn't set the TV mode (see above)"
fi
install -m 0755 -o root -g root hoptics-uninstall.sh /usr/local/lib/hoptics-zero/hoptics-uninstall.sh
ln -sfn /usr/local/lib/hoptics-zero/hoptics-uninstall.sh /usr/local/bin/hoptics-zero-uninstall
S=/usr/bin/systemctl
printf '# Hoptics Zero: the home screen opens Hoptics, and Ground0 hands the LoRa cap to and from Hoptics Radio\n%s ALL=(root) NOPASSWD: %s start hoptics-zero.service, %s start hoptics-radio.service, %s stop hoptics-radio.service\n' \
  "$OWNER" "$S" "$S" "$S" > /etc/hoptics-zero/sudoers.tmp
if command -v visudo >/dev/null && visudo -cqf /etc/hoptics-zero/sudoers.tmp; then
  install -m 0440 -o root -g root /etc/hoptics-zero/sudoers.tmp /etc/sudoers.d/hoptics-zero
else
  echo "note: couldn't add the sudo rule, so the home screen can't open Hoptics (it still starts at boot)"
fi
rm -f /etc/hoptics-zero/sudoers.tmp
if [ -d "$APPS/applications" ]; then
  install -d -m 0755 "$APPS/share/images"
  install -m 0644 -o root -g root hoptics_100.png "$APPS/share/images/hoptics_100.png"
  install -m 0644 -o root -g root hoptics-zero.desktop "$APPS/applications/hoptics-zero.desktop"
fi
# Ground0's radio switch: Hoptics Radio in MeshZero's place (as the Zero's user, in its own settings file; an update
# from ctrl+U can't reach home folders, and Hoptics does this itself the next time it's opened from the home screen)
home=$(getent passwd "$OWNER" | cut -d: -f6)
[ -z "$home" ] || runuser -u "$OWNER" -- env HOME="$home" sh /usr/local/lib/hoptics-zero/hoptics-open.sh --link-ground0 2>/dev/null || true
install -d -m 0755 /run/hoptics-splash # this start-up is over: the splash waits for the next one
systemctl daemon-reload
systemctl enable hoptics-radio >/dev/null
if [ "$BOOT" = hoptics ]; then systemctl enable hoptics-zero >/dev/null; else systemctl disable hoptics-zero >/dev/null 2>&1 || true; fi
systemctl enable --now hoptics-update.path >/dev/null 2>&1 || echo "note: the updater (ctrl+U) couldn't be turned on"
systemctl enable --now hoptics-logo.path >/dev/null 2>&1 || echo "note: your own power-on picture (Settings) couldn't be turned on"
systemctl enable --now hoptics-tv.path >/dev/null 2>&1 || echo "note: the TV switch (ctrl+D) couldn't be turned on"
if [ -n "$REBOOT" ]; then
  echo
  echo "Hoptics Zero installed. Reboot once (sudo reboot) so SPI and I2C come on; Hoptics starts by itself after that."
  exit 0
fi
# something else holding the companion port (another MeshCore companion, maybe a per-user one) would stop the radio
systemctl stop hoptics-radio 2>/dev/null || true
if command -v ss >/dev/null && ss -ltnH 'sport = :5000' 2>/dev/null | grep -q .; then
  echo "something else is using port 5000 (another MeshCore companion?). Stop it first, for example:"
  echo "  systemctl --user disable --now meshcore-companion     (then run this installer again)"
  exit 1
fi
systemctl restart hoptics-radio
if [ "$BOOT" = hoptics ]; then systemctl restart hoptics-zero; else systemctl try-restart hoptics-zero; fi
sleep 2
systemctl --no-pager --lines=4 status hoptics-radio || true
systemctl --no-pager --lines=4 status hoptics-zero || true
echo
echo "Hoptics Zero installed. Logs: journalctl -u hoptics-radio -u hoptics-zero -f   Settings: /etc/hoptics-zero/hoptics-zero.env"
echo "First time? Set your region in More > Radio > Preset before you advert or send: the radio sends no adverts by itself."
echo "TV (--hdmi): ctrl+D on the Zero gives the TV to the Pi desktop and back (over SSH: sudo hoptics-tv desktop|hoptics)."
if [ "$BOOT" = hoptics ]; then
  echo "Hoptics has the screen from boot; ctrl+Q goes to the home screen, and Hoptics is in its list of apps to come back."
else
  echo "Hoptics opens from the home screen (it's in the list of apps); ctrl+Q goes back. The radio runs from boot."
fi
echo "Change that: sudo ./install.sh --boot launcher (or --boot hoptics). To remove Hoptics: sudo hoptics-zero-uninstall"
