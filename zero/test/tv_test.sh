#!/usr/bin/env bash
# The TV switch's root helper (dist/hoptics-tv.sh), run against a stand-in systemctl in a scratch folder: the right
# systemctl calls in the right order, only "hoptics" or "desktop" taken from the request file, links and junk
# refused, and lightdm's boot check holding the desktop back only when it should. MIT licence.
set -euo pipefail
Z="$(cd "$(dirname "$0")/.." && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
S="$T/state"; mkdir -p "$S" "$T/bin" "$T/run" "$T/var/lib/hoptics-zero" "$T/etc/hoptics-zero"
# the helper with its four paths moved into the scratch folder (nothing else in it changes)
sed -e "s#/run/hoptics-tv#$T/run/hoptics-tv#g" -e "s#/var/lib/hoptics-zero#$T/var/lib/hoptics-zero#g" \
    -e "s#/etc/hoptics-zero#$T/etc/hoptics-zero#g" "$Z/dist/hoptics-tv.sh" > "$T/tv.sh"
for p in "RUN=$T/run/hoptics-tv" "REQ=$T/var/lib/hoptics-zero/tv-request" "ENV=$T/etc/hoptics-zero/hoptics-zero.env"; do
  grep -qx "$p" "$T/tv.sh" || { echo "FAIL: the helper's paths moved ($p)"; exit 1; }
done
cat > "$T/bin/systemctl" <<EOF
#!/bin/sh
S="$S"
EOF
cat >> "$T/bin/systemctl" <<'EOF'
q=""; [ "$1" = -q ] && { q=1; shift; }
case "$1" in
  is-enabled) [ -e "$S/zero-enabled" ] ;;
  is-system-running) [ -e "$S/fail" ] && exit 1; cat "$S/system-state"; [ "$(cat "$S/system-state")" = running ] ;;
  is-active) if [ -e "$S/dm-active" ]; then [ -n "$q" ] || echo active; exit 0; else [ -n "$q" ] || echo inactive; exit 3; fi ;;
  show) [ -e "$S/dm-loaded" ] && echo loaded || echo not-found ;;
  start) echo "start $2" >> "$S/calls"; touch "$S/dm-active" ;;
  stop) echo "stop $2" >> "$S/calls"; rm -f "$S/dm-active" ;;
  try-restart) echo "try-restart $2" >> "$S/calls" ;;
  *) echo "unexpected systemctl $*" >> "$S/calls"; exit 1 ;;
esac
EOF
cat > "$T/bin/id" <<'ID'
#!/bin/sh
echo "${FAKE_UID:-0}"
ID
printf '#!/bin/sh\necho "$*" >> "%s/splash"\nexit 1\n' "$S" > "$T/bin/plymouth" # (no splash running: it fails)
chmod +x "$T/bin/systemctl" "$T/bin/id" "$T/bin/plymouth"
export PATH="$T/bin:$PATH"

fails=0
REQ="$T/var/lib/hoptics-zero/tv-request" OWN="$T/run/hoptics-tv/owner"
fresh() { rm -rf "${S:?}"/* "$T/run/hoptics-tv" "$REQ"; touch "$S/calls" "$S/dm-loaded"; }
calls() { tr '\n' ';' < "$S/calls"; }
want() { # name, expected calls, expected owner ("" none)
  local got own; got="$(calls)"; own="$(cat "$OWN" 2>/dev/null || true)"
  if [ "$got" != "$2" ] || [ "$own" != "$3" ]; then echo "FAIL $1: calls '$got' owner '$own'"; fails=$((fails + 1)); fi
}

# ctrl+D to the desktop: Hoptics lets go first, then the desktop starts
fresh; printf 'desktop' > "$REQ"
sh "$T/tv.sh" request > /dev/null
want "to the desktop" "try-restart hoptics-zero.service;start lightdm.service;" desktop
[ -e "$REQ" ] && { echo "FAIL: the request was left behind"; fails=$((fails + 1)); }
# ctrl+D back to Hoptics: the desktop stops, then Hoptics restarts and opens the TV
fresh; touch "$S/dm-active"; printf 'hoptics\n' > "$REQ"
sh "$T/tv.sh" request > /dev/null
want "to Hoptics" "stop lightdm.service;try-restart hoptics-zero.service;" hoptics
# a TV plugged in while the desktop isn't running: Hoptics just restarts
fresh; printf 'hoptics' > "$REQ"
sh "$T/tv.sh" request > /dev/null
want "TV plugged in" "try-restart hoptics-zero.service;" hoptics
# no desktop installed: nothing changes
fresh; rm -f "$S/dm-loaded"; printf 'desktop' > "$REQ"
sh "$T/tv.sh" request 2> /dev/null
want "no desktop" "" ""

# anything but the two words, exactly, is ignored (and removed)
for junk in '' 'Desktop' 'desktopx' 'desk top' $'desk\ntop' 'rm -rf /' 'hoptics;reboot' $'desktop\nhoptics' 'toggle'; do
  fresh; printf '%s' "$junk" > "$REQ"
  sh "$T/tv.sh" request > /dev/null
  want "junk '$junk'" "" ""
  [ -e "$REQ" ] && { echo "FAIL: junk request left behind"; fails=$((fails + 1)); }
done
fresh; head -c 1048576 /dev/zero | tr '\0' 'd' > "$REQ"; sh "$T/tv.sh" request > /dev/null; want "1 MB request" "" ""
fresh; printf 'desktop' > "$T/target"; ln -s "$T/target" "$REQ"
sh "$T/tv.sh" request > /dev/null
want "a link" "" ""
{ [ -L "$REQ" ] || [ "$(cat "$T/target")" != desktop ]; } && { echo "FAIL: the link or its target"; fails=$((fails + 1)); }
fresh; sh "$T/tv.sh" request > /dev/null; want "no request" "" ""

# from SSH: the same two words; anything else, or not root, changes nothing
fresh; sh "$T/tv.sh" desktop > /dev/null; want "sudo hoptics-tv desktop" "try-restart hoptics-zero.service;start lightdm.service;" desktop
fresh; set +e; sh "$T/tv.sh" bogus 2> /dev/null; r=$?; set -e
[ $r = 2 ] || { echo "FAIL: a bad word should exit 2 (got $r)"; fails=$((fails + 1)); }; want "bad word" "" ""
fresh; set +e; FAKE_UID=1000 sh "$T/tv.sh" desktop 2> /dev/null; r=$?; set -e
[ $r = 1 ] || { echo "FAIL: not root should exit 1 (got $r)"; fails=$((fails + 1)); }; want "not root" "" ""

# lightdm's boot check: exit 1 (hold the desktop back) only while booting, with Hoptics enabled and set up for a TV
check() { # name, expected exit
  local r; set +e; sh "$T/tv.sh" may-start > /dev/null 2>&1; r=$?; set -e
  [ "$r" = "$2" ] || { echo "FAIL may-start $1: exit $r, wanted $2"; fails=$((fails + 1)); }
}
boot() { fresh; touch "$S/zero-enabled"; echo starting > "$S/system-state"
  echo 'HOPTICS_ARGS=--radio cap=tcp:127.0.0.1:5000 --hdmi auto' > "$T/etc/hoptics-zero/hoptics-zero.env"; }
boot; check "booting, Hoptics on the TV" 1
[ "$(cat "$S/splash" 2>/dev/null)" = quit ] || { echo "FAIL may-start: the desktop held back should end the splash"; fails=$((fails + 1)); }
boot; echo initializing > "$S/system-state"; check "early boot" 1
boot; echo running > "$S/system-state"; check "after boot (a manual start)" 0
boot; echo degraded > "$S/system-state"; check "after boot, degraded" 0
boot; rm "$S/zero-enabled"; check "Hoptics disabled" 0
[ ! -e "$S/splash" ] || { echo "FAIL may-start: a desktop that starts ends the splash itself"; fails=$((fails + 1)); }
boot; echo 'HOPTICS_ARGS=--radio cap=tcp:127.0.0.1:5000' > "$T/etc/hoptics-zero/hoptics-zero.env"; check "no --hdmi" 0
boot; echo '# HOPTICS_ARGS=--hdmi auto' > "$T/etc/hoptics-zero/hoptics-zero.env"; check "--hdmi only in a comment" 0
boot; rm "$T/etc/hoptics-zero/hoptics-zero.env"; check "no settings file" 0
boot; mkdir -p "$T/run/hoptics-tv"; echo desktop > "$OWN"; check "the desktop was chosen" 0
boot; touch "$S/fail"; check "systemctl failing" 0
# when the desktop starts it has the TV, written down for a Hoptics opened later; held back, nothing is written
boot; rm "$S/zero-enabled"; check "Hoptics opens from the home screen" 0
[ "$(cat "$OWN" 2>/dev/null)" = desktop ] || { echo "FAIL may-start: a desktop that starts should own the TV"; fails=$((fails + 1)); }
boot; check "booting, Hoptics on the TV (again)" 1
[ ! -e "$OWN" ] || { echo "FAIL may-start: a desktop held back shouldn't own the TV"; fails=$((fails + 1)); }
boot; mkdir -p "$T/run/hoptics-tv"; echo hoptics > "$OWN"; echo running > "$S/system-state"; check "started by hand after Hoptics had it" 0
[ "$(cat "$OWN")" = desktop ] || { echo "FAIL may-start: the desktop started by hand should own the TV"; fails=$((fails + 1)); }

if [ $fails != 0 ]; then echo "$fails FAILED"; exit 1; fi
echo "tv switch tests: ok"
