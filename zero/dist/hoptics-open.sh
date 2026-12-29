#!/bin/sh
# Hoptics Zero from the Cardputer Zero's home screen (MIT licence). The M5Stack launcher and Ground0 run this, as
# their own user, when you pick Hoptics; it starts the Hoptics Zero service and waits until it closes (ctrl+Q), so
# the home screen comes back only then. Hoptics itself always runs as its own locked-down service, never as you.
#   hoptics-open                   start Hoptics Zero and wait for it to close
#   hoptics-open --link-ground0    point Ground0's radio switch at Hoptics Radio (only if you haven't set one)
#   hoptics-open --unlink-ground0  take that setting out again (the uninstaller does this)
# The service start is allowed without a password by /etc/sudoers.d/hoptics-zero, for this command only.
PATH=/usr/sbin:/usr/bin:/sbin:/bin
UNIT=hoptics-zero.service
RADIO=hoptics-radio.service

# Ground0's settings file: where Ground0 itself looks (GROUND0_SETTINGS, then XDG_CONFIG_HOME, then ~/.config)
g0_settings() {
  if [ -n "${GROUND0_SETTINGS:-}" ]; then printf '%s\n' "$GROUND0_SETTINGS"; return; fi
  case "${XDG_CONFIG_HOME:-}" in /*) printf '%s\n' "$XDG_CONFIG_HOME/ground0/settings"; return ;; esac
  [ -n "${HOME:-}" ] || return 1
  printf '%s\n' "$HOME/.config/ground0/settings"
}

# Ground0 hands the LoRa cap between one radio program and the apps that drive it themselves. Out of the box that's
# MeshZero, which Hoptics Radio replaces: name Hoptics Radio instead, so the MESH/FREE chip shows Hoptics Radio and
# radio apps from the Store get the cap and give it back. A radio_unit you've set yourself is left alone. Ground0
# reads it when it starts, and keeps lines it doesn't know when it saves, so adding one line here is safe.
link_ground0() {
  command -v ground0 >/dev/null 2>&1 || [ -d /usr/lib/ground0 ] || return 0
  f=$(g0_settings) || return 0
  d=$(dirname "$f")
  [ -L "$f" ] || [ -L "$d" ] && return 0
  if [ -f "$f" ] && grep -q '^radio_unit=' "$f"; then return 0; fi
  mkdir -p "$d" || return 0
  [ -s "$f" ] && [ -n "$(tail -c 1 "$f")" ] && echo >> "$f" # the last line had no line end
  printf 'radio_unit=%s\n' "$RADIO" >> "$f" && echo "hoptics-open: Ground0's radio switch now hands the cap to and from Hoptics Radio"
}

unlink_ground0() {
  f=$(g0_settings) || return 0
  [ -f "$f" ] && [ ! -L "$f" ] && grep -qx "radio_unit=$RADIO" "$f" || return 0
  t="$f.hoptics.$$"
  grep -vx "radio_unit=$RADIO" "$f" > "$t"
  mv -f "$t" "$f"
  echo "hoptics-open: Ground0's radio switch is back to its own default"
}

case "${1:-}" in
  --link-ground0) link_ground0; exit 0 ;;
  --unlink-ground0) unlink_ground0; exit 0 ;;
  "") ;;
  *) echo "usage: hoptics-open [--link-ground0|--unlink-ground0]" >&2; exit 2 ;;
esac

link_ground0
if ! sudo -n systemctl start "$UNIT"; then
  echo "hoptics-open: couldn't start Hoptics Zero (is /etc/sudoers.d/hoptics-zero there? run the installer again)" >&2
  exit 1
fi
# wait while it runs, and through its own restarts (a TV switch or an update restarts it): only a stop ends this
while :; do
  case "$(systemctl show -p ActiveState --value "$UNIT" 2>/dev/null)" in
    inactive|failed|"") break ;;
  esac
  sleep 1
done
exit 0
