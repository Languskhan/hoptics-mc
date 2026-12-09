#!/bin/sh
# Installs (or updates) Hoptics Zero on the Cardputer Zero: Hoptics Radio (MeshCore, driving the Cap LoRa-1262) and
# Hoptics Zero (the screens).  sudo ./install.sh [--import-from DIR]
# Keeps /etc/hoptics-zero/hoptics-zero.env, the data in /var/lib/hoptics-zero and the radio's identity, contacts and
# channels in /var/lib/hoptics-radio on an update. --import-from DIR: on the first install, carry the radio's identity,
# contacts and channels over from another MeshCore companion's data folder (MeshCoreRPI's is found by itself).
set -eu
[ "$(id -u)" = 0 ] || { echo "run it with sudo: sudo ./install.sh"; exit 1; }
cd "$(dirname "$0")"
IMPORT=""
while [ $# -gt 0 ]; do
  case "$1" in
    --import-from) [ $# -ge 2 ] || { echo "--import-from needs a folder"; exit 2; }; IMPORT="$2"; shift 2 ;;
    *) echo "unknown option: $1 (sudo ./install.sh [--import-from DIR])"; exit 2 ;;
  esac
done
[ "$(uname -m)" = aarch64 ] || { echo "this build is for the Cardputer Zero (aarch64), not $(uname -m)"; exit 1; }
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
# only one program can drive the cap's radio: a MeshCoreRPI companion is stopped (it can be started again later)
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
OWNER=${SUDO_USER:-pi}
install -d -m 2750 -o "$OWNER" -g hoptics /var/lib/hoptics-firmware
install -d -m 0755 /etc/hoptics-zero
[ -f /etc/hoptics-zero/hoptics-zero.env ] || install -m 0644 hoptics-zero.env /etc/hoptics-zero/hoptics-zero.env
install -m 0644 hoptics-zero.env /etc/hoptics-zero/hoptics-zero.env.example
# the 0.1 settings file had only the cap: add the phone-app relay that 0.2 turns on by default
if grep -qx "HOPTICS_ARGS=--radio cap=tcp:127.0.0.1:5000" /etc/hoptics-zero/hoptics-zero.env; then
  install -m 0644 hoptics-zero.env /etc/hoptics-zero/hoptics-zero.env
fi
grep -q -- "--app-port" /etc/hoptics-zero/hoptics-zero.env || echo "note: the phone-app relay is off in your settings; see /etc/hoptics-zero/hoptics-zero.env.example to turn it on"
install -m 0644 hoptics-zero.service /etc/systemd/system/hoptics-zero.service
install -m 0644 90-hoptics-backlight.rules /etc/udev/rules.d/90-hoptics-backlight.rules
install -m 0644 90-hoptics-rtlsdr.rules /etc/udev/rules.d/90-hoptics-rtlsdr.rules
udevadm control --reload && udevadm trigger --subsystem-match=backlight --subsystem-match=usb \
  --subsystem-match=leds --subsystem-match=spidev --subsystem-match=gpio --subsystem-match=i2c-dev || true
missing=""
for t in esptool:esptool rpicam-still:rpicam-apps zbarimg:zbar-tools python3:python3 rtl_sdr:rtl-sdr; do
  command -v "${t%%:*}" >/dev/null || { [ "${t%%:*}" = esptool ] && command -v esptool.py >/dev/null; } || missing="$missing ${t##*:}"
done
[ -z "$missing" ] || echo "optional tools not installed:$missing  (field flasher: esptool; QR scan: rpicam-apps zbar-tools; #alerts: python3; RTL-SDR waterfall: rtl-sdr)
  to add them: sudo apt install$missing"
systemctl daemon-reload
systemctl enable hoptics-radio hoptics-zero >/dev/null
systemctl enable --now hoptics-update.path >/dev/null 2>&1 || echo "note: the updater (ctrl+U) couldn't be turned on"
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
systemctl restart hoptics-zero
sleep 2
systemctl --no-pager --lines=4 status hoptics-radio || true
systemctl --no-pager --lines=4 status hoptics-zero || true
echo
echo "Hoptics Zero installed. Logs: journalctl -u hoptics-radio -u hoptics-zero -f   Settings: /etc/hoptics-zero/hoptics-zero.env"
echo "First time? Set your region in More > Radio > Preset before you advert or send: the radio sends no adverts by itself."
echo "TV (--hdmi): ctrl+D on the Zero gives the TV to the Pi desktop and back (over SSH: sudo hoptics-tv desktop|hoptics)."
echo "To stop Hoptics and get the stock M5Stack launcher back: sudo systemctl disable --now hoptics-zero hoptics-radio"
