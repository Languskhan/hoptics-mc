#!/bin/sh
# Installs (or updates) Hoptics Zero on the Cardputer Zero.  sudo ./install.sh
# Keeps /etc/hoptics-zero/hoptics-zero.env and the data in /var/lib/hoptics-zero on an update.
set -eu
[ "$(id -u)" = 0 ] || { echo "run it with sudo: sudo ./install.sh"; exit 1; }
cd "$(dirname "$0")"
[ "$(uname -m)" = aarch64 ] || { echo "this build is for the Cardputer Zero (aarch64), not $(uname -m)"; exit 1; }
id hoptics >/dev/null 2>&1 || useradd --system --no-create-home --home-dir /var/lib/hoptics-zero --shell /usr/sbin/nologin hoptics
for g in video input tty dialout plugdev; do getent group "$g" >/dev/null && usermod -aG "$g" hoptics; done
install -m 0755 -o root -g root hoptics-zero /usr/local/bin/hoptics-zero
command -v curl >/dev/null || echo "note: curl is missing, so the map can't download tiles (sudo apt install curl)"
install -d -m 0755 /usr/local/lib/hoptics-zero
install -m 0644 -o root -g root alerts.py /usr/local/lib/hoptics-zero/alerts.py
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
udevadm control --reload && udevadm trigger --subsystem-match=backlight --subsystem-match=usb || true
# the WADAMESH port uses the same screen: only one at a time (it can be started again later)
if systemctl is-active --quiet wadamesh-zero 2>/dev/null; then
  echo "stopping wadamesh-zero (same screen); start it again any time with: sudo systemctl start wadamesh-zero"
  systemctl stop wadamesh-zero
fi
missing=""
for t in esptool:esptool rpicam-still:rpicam-apps zbarimg:zbar-tools python3:python3 rtl_sdr:rtl-sdr; do
  command -v "${t%%:*}" >/dev/null || { [ "${t%%:*}" = esptool ] && command -v esptool.py >/dev/null; } || missing="$missing ${t##*:}"
done
[ -z "$missing" ] || echo "optional tools not installed:$missing  (field flasher: esptool; QR scan: rpicam-apps zbar-tools; #alerts: python3; RTL-SDR waterfall: rtl-sdr)
  to add them: sudo apt install$missing"
systemctl daemon-reload
systemctl enable hoptics-zero >/dev/null
systemctl restart hoptics-zero
sleep 2
systemctl --no-pager --lines=8 status hoptics-zero || true
echo
echo "Hoptics Zero installed. Logs: journalctl -u hoptics-zero -f   Settings: /etc/hoptics-zero/hoptics-zero.env"
echo "To go back to WADAMESH: sudo systemctl disable --now hoptics-zero && sudo systemctl enable --now wadamesh-zero"
