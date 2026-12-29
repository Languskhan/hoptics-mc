#!/bin/sh
# Which one has the Zero's screen at boot: Hoptics, or the home screen (Hoptics then opens from it). MIT licence.
#   sudo hoptics-boot hoptics | launcher      hoptics-boot: show what's set
set -eu
F=/etc/hoptics-zero/boot
case "${1:-}" in
  "") cat "$F"; exit 0 ;;
  hoptics|launcher) ;;
  *) echo "usage: sudo hoptics-boot hoptics|launcher" >&2; exit 2 ;;
esac
[ "$(id -u)" = 0 ] || { echo "run it with sudo: sudo hoptics-boot $1" >&2; exit 1; }
if [ "$1" = launcher ] && ! command -v ground0 >/dev/null 2>&1 && [ ! -d /usr/lib/ground0 ]; then
  # the package always leaves its own entry there: the launcher is here if anyone else's is too
  other=$(find /usr/share/APPLaunch/applications -name '*.desktop' ! -name hoptics-zero.desktop 2>/dev/null | head -n 1)
  [ -n "$other" ] || { echo "no M5Stack launcher or Ground0 here to open Hoptics from" >&2; exit 1; }
fi
if [ "$1" = hoptics ]; then systemctl enable hoptics-zero.service; else systemctl disable hoptics-zero.service; fi
printf '%s\n' "$1" > "$F"
echo "from the next boot: $1"
