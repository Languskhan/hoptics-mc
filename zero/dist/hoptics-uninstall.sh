#!/bin/sh
# Takes Hoptics Zero off the Cardputer Zero and gives it back as it came (MIT licence).  sudo hoptics-zero-uninstall
# Stops and removes Hoptics Zero, Hoptics Radio and their helpers, takes Hoptics off the home screen, and turns
# MeshZero back on if Hoptics turned it off. The radio's identity, contacts and channels (/var/lib/hoptics-radio) and
# Hoptics' data (/var/lib/hoptics-zero) are kept, so installing again later brings the same node back; delete those
# two folders yourself to wipe them.
set -u
[ "$(id -u)" = 0 ] || { echo "run it with sudo: sudo hoptics-zero-uninstall"; exit 1; }
LIB=/usr/local/lib/hoptics-zero
APPS=/usr/share/APPLaunch

systemctl disable --now hoptics-zero.service hoptics-radio.service hoptics-update.path hoptics-tv.path hoptics-logo.path 2>/dev/null
systemctl stop hoptics-update.service hoptics-tv.service hoptics-logo.service 2>/dev/null
OWNER=$(head -c 32 /etc/hoptics-zero/launcher-user 2>/dev/null | tr -cd 'a-z0-9_-')
if [ -n "$OWNER" ] && [ -x "$LIB/hoptics-open.sh" ] && id "$OWNER" >/dev/null 2>&1; then
  home=$(getent passwd "$OWNER" | cut -d: -f6)
  [ -n "$home" ] && runuser -u "$OWNER" -- env HOME="$home" sh "$LIB/hoptics-open.sh" --unlink-ground0 || true
fi
# a TV mode set with hoptics-tv-mode comes out of the boot line (one set by hand stays)
if [ -f /etc/hoptics-zero/tv-mode ] && [ -x "$LIB/hoptics-tv-mode.sh" ]; then
  sh "$LIB/hoptics-tv-mode.sh" auto || true
fi
# the stock power-on picture goes back
if [ -x "$LIB/hoptics-logo.sh" ]; then sh "$LIB/hoptics-logo.sh" restore || true; fi
rm -f /etc/systemd/system/hoptics-zero.service /etc/systemd/system/hoptics-radio.service /etc/systemd/system/hoptics-splash.service \
  /etc/systemd/system/hoptics-update.service /etc/systemd/system/hoptics-update.path \
  /etc/systemd/system/hoptics-tv.service /etc/systemd/system/hoptics-tv.path \
  /etc/systemd/system/hoptics-logo.service /etc/systemd/system/hoptics-logo.path \
  /etc/systemd/system/lightdm.service.d/hoptics-tv.conf /etc/systemd/system/fb_load.service.d/hoptics.conf \
  /etc/udev/rules.d/90-hoptics-cap.rules /etc/udev/rules.d/90-hoptics-backlight.rules \
  /etc/udev/rules.d/90-hoptics-rtlsdr.rules /etc/modprobe.d/hoptics-rtlsdr-blacklist.conf /etc/sudoers.d/hoptics-zero \
  "$APPS/applications/hoptics-zero.desktop" "$APPS/share/images/hoptics_100.png" \
  /usr/local/bin/hoptics-zero /usr/local/bin/hoptics-radio /usr/local/bin/hoptics-tv /usr/local/bin/hoptics-open /usr/local/bin/hoptics-tv-mode /usr/local/bin/hoptics-logo \
  /usr/local/bin/hoptics-rtl-test /usr/local/bin/hoptics-zero-uninstall
rmdir /etc/systemd/system/lightdm.service.d /etc/systemd/system/fb_load.service.d 2>/dev/null
systemctl daemon-reload
udevadm control --reload 2>/dev/null
# the home screen was paused while Hoptics had the screen: wake it
pkill -CONT -f M5CardputerZero 2>/dev/null
if [ -f /etc/hoptics-zero/meshzero-was-on ]; then
  systemctl enable --now meshzero.service >/dev/null 2>&1 && echo "MeshZero is back on, as it was before Hoptics."
fi
rm -rf /etc/hoptics-zero "$LIB" /run/hoptics-tv
echo "Hoptics Zero is removed. Kept: the radio's identity in /var/lib/hoptics-radio and Hoptics' data in"
echo "/var/lib/hoptics-zero (delete both to wipe them). A reboot puts everything back as it was."
