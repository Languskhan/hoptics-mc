#!/bin/sh
# Sets the TV's HDMI mode at boot, for a TV that shows only a zoomed-in corner of the dashboard (its EDID offers
# nothing as big as 1080p, so HDMI falls back to a smaller mode under a 1080p picture). MIT licence.
#   sudo hoptics-tv-mode 1080p | 720p    force that mode (a video=HDMI-A-1 setting in the kernel's boot line)
#   sudo hoptics-tv-mode auto            take it out again: the TV's own EDID decides
#   hoptics-tv-mode                      show what's set
# The boot line is backed up once (cmdline.txt.hoptics-bak) and changed in place: one line, every other setting kept.
# A reboot applies it. hoptics-zero-uninstall takes out a setting this made.
set -eu
CMD=${HOPTICS_CMDLINE:-/boot/firmware/cmdline.txt} # (another file: the tests)
MARK=${HOPTICS_TVMODE_MARK:-/etc/hoptics-zero/tv-mode}
[ -n "${HOPTICS_CMDLINE:-}" ] || [ -f "$CMD" ] || CMD=/boot/cmdline.txt # (an older Pi OS keeps it there)
cur() { tr ' ' '\n' < "$CMD" | grep '^video=HDMI-A-1' || true; }
if [ $# -eq 0 ]; then
  v=$(cur)
  if [ -n "$v" ]; then echo "$v"; else echo "auto (no HDMI mode set: the TV's EDID decides)"; fi
  exit 0
fi
# MR: the reduced-blanking 1080p. Without it, a TV that lists no 1080p gets timings too fast for the Zero, which drops them
case "$1" in
  1080p) TOKEN="video=HDMI-A-1:1920x1080MR@60" ;;
  720p) TOKEN="video=HDMI-A-1:1280x720@60" ;;
  auto) TOKEN="" ;;
  *) echo "usage: sudo hoptics-tv-mode 1080p|720p|auto"; exit 2 ;;
esac
[ -n "${HOPTICS_CMDLINE:-}" ] || [ "$(id -u)" = 0 ] || { echo "run it with sudo: sudo hoptics-tv-mode $1"; exit 1; }
# the boot line: a plain file of one line (a second line would be ignored at boot: refuse rather than guess)
[ -f "$CMD" ] && [ ! -L "$CMD" ] || { echo "can't find the boot line ($CMD)"; exit 1; }
[ "$(grep -c . "$CMD")" = 1 ] || { echo "$CMD isn't one line: change it by hand"; exit 1; }
LINE=$(grep . "$CMD" | tr -s ' \t\r' ' ' | sed 's/^ //; s/ $//')
# every word but an HDMI-A-1 mode, then the new one
NEW=$(printf '%s\n' "$LINE" | tr ' ' '\n' | grep -v '^video=HDMI-A-1' | tr '\n' ' ' | sed 's/ $//')
[ -n "$NEW" ] || { echo "$CMD is empty: change it by hand"; exit 1; }
[ -z "$TOKEN" ] || NEW="$NEW $TOKEN"
if [ "$NEW" = "$LINE" ]; then
  echo "already set: ${TOKEN:-auto}"; exit 0
fi
[ -e "$CMD.hoptics-bak" ] || cp "$CMD" "$CMD.hoptics-bak" # (no -p: the boot partition is FAT, it has no owners)
tmp="$CMD.hoptics-new"
printf '%s\n' "$NEW" > "$tmp"
sync "$tmp" 2>/dev/null || sync
mv -f "$tmp" "$CMD"
sync
if [ -n "$TOKEN" ]; then
  { mkdir -p "$(dirname "$MARK")" && printf '%s\n' "$TOKEN" > "$MARK"; } 2>/dev/null || true
else
  rm -f "$MARK"
fi
echo "TV mode: ${TOKEN:-auto}. Reboot to apply it (sudo reboot). The old boot line is in $CMD.hoptics-bak"
