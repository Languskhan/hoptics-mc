#!/bin/sh
# Hoptics from the Cardputer Zero's home screen, the Store edition (MIT licence). An ordinary app: it runs as you, with
# no services, no sudo and nothing left behind when it closes. It starts Hoptics Radio (MeshCore on the LoRa cap),
# opens the screens, and stops both together. The home screen waits until every program here has ended, and holding ESC
# there ends them all, so nothing may be left running.
#   your data      ~/.local/share/hoptics      (radio/ is the node's identity: keep it private)
#   your settings  ~/.config/hoptics/hoptics.env
set -u
umask 077
PATH=/usr/sbin:/usr/bin:/sbin:/bin
LIB=/usr/lib/hoptics
[ "$(id -u)" != 0 ] || { echo "hoptics: run it as yourself, not as root" >&2; exit 1; }
[ -n "${HOME:-}" ] || HOME=$(getent passwd "$(id -u)" | cut -d: -f6)
export HOME
DATA="${XDG_DATA_HOME:-$HOME/.local/share}/hoptics"
CONF="${XDG_CONFIG_HOME:-$HOME/.config}/hoptics"
mkdir -p "$DATA/radio" "$DATA/zero" "$CONF" "$HOME/hoptics-firmware" || exit 1
chmod 700 "$DATA" "$DATA/radio" "$DATA/zero" # the radio insists: its folder holds the node's private key
[ -f "$CONF/hoptics.env" ] || cp "$LIB/hoptics.env" "$CONF/hoptics.env"
exec 9>"$DATA/lock"
flock -n 9 || { echo "hoptics: it's already open" >&2; exit 1; }
exec 3<&0
LOG="$DATA/hoptics.log"
RLOG="$DATA/radio.log"
: > "$LOG"

RADIO="" SCREENS="" END=""
finish() { END=1; [ -z "$SCREENS" ] || kill "$SCREENS" 2>/dev/null; }
trap finish TERM INT HUP

# Hoptics Radio, started again after a crash or when the app asks for a restart (it then exits with 3), 10 times at most
radio_loop() {
  p="" n=0
  trap 'n=99; [ -z "$p" ] || kill "$p" 2>/dev/null' TERM INT HUP
  while [ "$n" -lt 10 ]; do
    "$LIB/hoptics-radio" --data "$DATA/radio" >>"$RLOG" 2>&1 3<&- 9>&- &
    p=$!
    [ "$n" != 99 ] || kill "$p" 2>/dev/null
    wait "$p"; rc=$?
    while kill -0 "$p" 2>/dev/null; do wait "$p"; rc=$?; done
    [ "$rc" != 0 ] || break
    [ "$n" = 99 ] || { n=$((n + 1)); sleep 2; }
  done
}
active() { systemctl -q is-active "$1" 2>/dev/null; }

# only one program can drive the cap. Another's service is never stopped from here: you're told what has it
NOTICE=""
if active hoptics-radio.service; then
  NOTICE="Another Hoptics install on this Zero is using the LoRa cap. Remove it, then open Hoptics again:
sudo hoptics-zero-uninstall"
elif active meshzero.service; then
  NOTICE="MeshZero is using the LoRa cap. To let Hoptics use it, run this in a terminal, then open Hoptics again:
sudo systemctl stop meshzero"
elif active raspberrypimc-companion.service; then
  NOTICE="MeshCoreRPI is using the LoRa cap. To let Hoptics use it, run this in a terminal, then open Hoptics again:
sudo systemctl stop raspberrypimc-companion"
else
  : > "$RLOG"
  radio_loop 9>&- &
  RADIO=$!
  # up in about a second; if it can't start, say why on the screen instead of only "not connected"
  i=0
  while [ "$i" -lt 30 ] && [ -z "$END" ]; do
    if grep -q '^\[radio\] hoptics-radio .* up:' "$RLOG"; then break; fi
    why=$(sed -n 's/^\[radio\] //p' "$RLOG" | grep -v '^antenna switch:' | tail -n 1)
    case "$why" in
      "") ;;
      *"Permission denied"*) NOTICE="Hoptics can't use the LoRa cap yet. Restart the Zero once, then open Hoptics again."; break ;;
      *) NOTICE="The LoRa radio didn't start: $why"; break ;;
    esac
    sleep 0.1; i=$((i + 1))
  done
fi

while [ -z "$END" ]; do
  # the settings' options, as plain words (never run as shell code)
  ARGS=$(sed -n 's/^[[:space:]]*HOPTICS_ARGS=//p' "$CONF/hoptics.env" | tail -n 1 | tr -d "\"'")
  unset HOPTICS_TV_DESKTOP HOPTICS_TV_ON
  if active display-manager.service; then
    export HOPTICS_TV_DESKTOP=1
  else
    case "$(head -c 16 "$DATA/zero/tv" 2>/dev/null)" in
      hoptics*) case " $ARGS " in *" --hdmi "*) ;; *) ARGS="$ARGS --hdmi auto" ;; esac ;;
      off*) ARGS=$(printf '%s\n' " $ARGS " | sed -e 's/ --hdmi [^ ]*//' -e 's/ --hdmi-mirror / /') ;;
    esac
    case " $ARGS " in *" --hdmi "*) export HOPTICS_TV_ON=1 ;; esac
  fi
  export HOPTICS_NOTICE="$NOTICE"
  set -f
  # shellcheck disable=SC2086  # split into words on purpose
  # --no-grab: the home screen must see ESC being held, its way to close an app
  "$LIB/hoptics-zero" --data "$DATA/zero" --firmware-dir "$HOME/hoptics-firmware" --no-grab $ARGS <&3 >>"$LOG" 2>&1 9>&- &
  SCREENS=$!
  set +f
  [ -z "$END" ] || kill "$SCREENS" 2>/dev/null
  wait "$SCREENS"; rc=$?
  while kill -0 "$SCREENS" 2>/dev/null; do wait "$SCREENS"; rc=$?; done
  SCREENS=""
  NOTICE=""
  [ "$rc" = 4 ] || break # 4: open it again (the TV was turned on or off, or changed size)
done

if [ -n "$RADIO" ]; then
  kill "$RADIO" 2>/dev/null
  while kill -0 "$RADIO" 2>/dev/null; do wait "$RADIO"; done
fi
[ -z "$END" ] || exit 0
[ "$rc" = 0 ] || tail -n 3 "$LOG" >&2
exit "$rc"
