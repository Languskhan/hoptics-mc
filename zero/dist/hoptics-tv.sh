#!/bin/sh
# Hoptics Zero TV switch (MIT licence): gives the TV on HDMI to Hoptics' dashboard or to the Pi desktop (lightdm).
#   sudo hoptics-tv hoptics | desktop   over SSH
#   hoptics-tv request                  hoptics-tv.service, when Hoptics Zero (an unprivileged user) has written one
#                                       word, "hoptics" or "desktop", to /var/lib/hoptics-zero/tv-request (ctrl+D on
#                                       the Zero, or a TV plugged in). That one word is all it takes from the app.
#   hoptics-tv may-start                lightdm's ExecCondition (exit 1: don't start the desktop now, 0: go ahead)
# Hoptics Zero is restarted after a switch, so it opens the TV, or leaves the TV and the USB keyboards to the desktop.
# Who has the TV is kept in /run/hoptics-tv/owner until the next boot. At boot the TV is Hoptics' when Hoptics Zero
# is enabled and set up for one (--hdmi in /etc/hoptics-zero/hoptics-zero.env); otherwise the desktop starts as usual.
DM=lightdm.service
RUN=/run/hoptics-tv
REQ=/var/lib/hoptics-zero/tv-request
ENV=/etc/hoptics-zero/hoptics-zero.env

if [ "${1:-}" = may-start ]; then
  # any doubt and the desktop starts: this only holds it back while booting, for a Hoptics set up to use the TV.
  # When the desktop does start, it has the TV: that's written down, so a Hoptics opened later from the home screen
  # leaves the TV to it (ctrl+D hands it over) instead of both drawing on it.
  go() {
    { mkdir -p "$RUN" && printf 'desktop\n' > "$RUN/owner.tmp" && chmod 0644 "$RUN/owner.tmp" && mv -f "$RUN/owner.tmp" "$RUN/owner"; } 2>/dev/null || true
    exit 0
  }
  [ "$(head -c 16 "$RUN/owner" 2>/dev/null)" = desktop ] && exit 0
  systemctl -q is-enabled hoptics-zero.service 2>/dev/null || go
  grep -Eq '^[[:space:]]*HOPTICS_ARGS=.*--hdmi' "$ENV" 2>/dev/null || go
  case "$(systemctl is-system-running 2>/dev/null)" in
    initializing|starting)
      echo "hoptics-tv: the TV is Hoptics' at boot (ctrl+D on the Zero, or sudo hoptics-tv desktop, starts the desktop)"
      # the desktop is what ends the start-up splash: without it the splash, and so the start-up, would never finish
      timeout 5 plymouth quit > /dev/null 2>&1 || true
      exit 1 ;;
  esac
  go
fi

set -eu
umask 022
[ "$(id -u)" = 0 ] || { echo "run it as root: sudo hoptics-tv hoptics|desktop" >&2; exit 1; }
word=${1:-}
if [ "$word" = request ]; then
  word=""
  if [ -f "$REQ" ] && [ ! -L "$REQ" ]; then
    word=$(head -c 16 "$REQ" 2>/dev/null || true)
  fi
  rm -f "$REQ"
  case "$word" in hoptics|desktop) ;; *) exit 0 ;; esac
fi
case "$word" in
  hoptics|desktop) ;;
  *) echo "usage: sudo hoptics-tv hoptics|desktop   (who has the TV on HDMI)" >&2; exit 2 ;;
esac

desktop_up() {
  case "$(systemctl is-active "$DM" 2>/dev/null || true)" in active|activating|reloading) return 0 ;; esac
  return 1
}
owner() { # who has the TV until the next boot, replaced whole (Hoptics Zero reads it when it starts)
  install -d -m 0755 "$RUN"
  printf '%s\n' "$1" > "$RUN/owner.tmp"
  chmod 0644 "$RUN/owner.tmp"
  mv -f "$RUN/owner.tmp" "$RUN/owner"
}

if [ "$word" = desktop ]; then
  if [ "$(systemctl show --property=LoadState --value "$DM" 2>/dev/null || true)" != loaded ]; then
    echo "hoptics-tv: there's no Pi desktop (lightdm) on this Zero, so the TV stays with Hoptics" >&2
    exit 0
  fi
  owner desktop
  systemctl try-restart hoptics-zero.service # it lets go of the TV and the USB keyboards
  systemctl start "$DM"
  echo "hoptics-tv: the TV is the Pi desktop's (ctrl+D on the Zero gives it back to Hoptics)"
else
  owner hoptics
  if desktop_up; then
    systemctl stop "$DM"
  fi
  systemctl try-restart hoptics-zero.service # it opens the TV
  echo "hoptics-tv: the TV is Hoptics' (ctrl+D on the Zero gives it to the Pi desktop)"
fi
