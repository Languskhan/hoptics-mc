#!/bin/sh
# The picture the Zero shows at power-on, before Linux has started: the stock M5Stack logo or Hoptics'. MIT licence.
#   sudo hoptics-logo hoptics    Hoptics' picture
#   sudo hoptics-logo stock      the one that was there before
#   hoptics-logo                 show which
# Installing Hoptics with the screen at boot puts Hoptics' picture there, unless stock was picked here before.
# It's a file on the boot partition that config.txt names (splash_screen=). The one that was there is kept beside it
# (.hoptics-bak), only its pixels change, and a file laid out any other way is left alone. Removing Hoptics puts the
# stock one back ("restore": as stock, but not kept as your choice).
set -eu
BOOT=${HOPTICS_BOOT_DIR:-/boot/firmware} # (another folder: the tests)
KEEP=${HOPTICS_LOGO_KEEP:-/etc/hoptics-zero/logo-stock} # there: you picked stock, so updates leave it
SPLASH=${HOPTICS_SPLASH:-/usr/local/lib/hoptics-zero/hoptics-splash}
N=$(sed -n 's/^splash_screen=//p' "$BOOT/config.txt" 2>/dev/null | tr -d '\r' | tail -n 1)
case "$N" in ''|.*|*[!A-Za-z0-9._-]*) echo "no power-on picture is set in $BOOT/config.txt"; exit 1 ;; esac
F="$BOOT/$N"; OLD="$F.hoptics-bak"; NEW="$F.hoptics-new"
if [ $# -eq 0 ]; then if [ -f "$OLD" ]; then echo hoptics; else echo stock; fi; exit 0; fi
case "$1" in hoptics|stock|restore) ;; *) echo "usage: sudo hoptics-logo hoptics|stock"; exit 2 ;; esac
[ -n "${HOPTICS_BOOT_DIR:-}" ] || [ "$(id -u)" = 0 ] || { echo "run it with sudo: sudo hoptics-logo $1"; exit 1; }
trap 'rm -f "$NEW"' EXIT
case "$1" in stock) : > "$KEEP" ;; hoptics) rm -f "$KEEP" ;; esac
if [ "$1" != hoptics ]; then
  [ -f "$OLD" ] || { echo "already the stock one"; exit 0; }
  mv -f "$OLD" "$F"
else
  [ -f "$F" ] || { echo "can't find $F"; exit 1; }
  FROM="$F"; [ ! -f "$OLD" ] || FROM="$OLD"
  "$SPLASH" --power-on "$FROM" "$NEW" && [ -s "$NEW" ] || exit 1
  # the old one is safely on the card before the new one takes its name
  [ -f "$OLD" ] || { cp "$F" "$OLD.part" && sync && cmp -s "$F" "$OLD.part" && mv -f "$OLD.part" "$OLD"; } || { rm -f "$OLD.part"; echo "couldn't keep a copy of the old one: nothing changed"; exit 1; }
  sync
  mv -f "$NEW" "$F"
fi
sync
echo "power-on picture: $1"
