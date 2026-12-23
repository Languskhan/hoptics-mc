#!/bin/sh
# Carries a MeshCore companion's identity, contacts and channels over to Hoptics Radio, so the Zero stays the same node
# on the mesh. Only when Hoptics Radio has no identity yet. Only plain files and folders with plain names are copied,
# never links, and they're made private to the radio. MIT licence.
#   sudo hoptics-import DIR      from another companion's data folder (the one holding identity/_main.id)
#   hoptics-import --if-new      MeshCoreRPI's, if it's there (the package does this when it's installed)
set -eu
DATA=/var/lib/hoptics-radio
[ "$(id -u)" = 0 ] || { echo "run it with sudo: sudo hoptics-import DIR" >&2; exit 1; }
QUIET=""
FROM=${1:-}
if [ "$FROM" = --if-new ]; then QUIET=1; FROM=/var/lib/raspberrypimc/userdata; fi
[ -n "$FROM" ] || { echo "usage: sudo hoptics-import DIR" >&2; exit 2; }
if [ -e "$DATA/identity/_main.id" ]; then
  [ -n "$QUIET" ] || echo "Hoptics Radio already has an identity ($DATA): nothing changed" >&2
  [ -n "$QUIET" ]; exit
fi
if [ ! -f "$FROM/identity/_main.id" ] || [ -L "$FROM/identity/_main.id" ] || [ -L "$FROM/identity" ]; then
  [ -n "$QUIET" ] || echo "$FROM has no MeshCore identity (identity/_main.id)" >&2
  [ -n "$QUIET" ]; exit
fi
if [ -z "$QUIET" ]; then systemctl stop hoptics-radio.service 2>/dev/null || true; fi
install -d -m 0700 -o hoptics-radio -g hoptics-radio "$DATA"
(cd "$FROM" && find . -mindepth 1 -maxdepth 3 \( -type d -o -type f \) ! -name '.*' -print) | while IFS= read -r p; do
  case "$p" in *[!A-Za-z0-9._/-]*|*..*) continue ;; esac
  if [ -d "$FROM/$p" ] && [ ! -L "$FROM/$p" ]; then install -d -m 0700 -o hoptics-radio -g hoptics-radio "$DATA/$p"
  elif [ -f "$FROM/$p" ] && [ ! -L "$FROM/$p" ]; then install -m 0600 -o hoptics-radio -g hoptics-radio "$FROM/$p" "$DATA/$p"; fi
done
echo "hoptics-zero: carried the radio's identity, contacts and channels over from $FROM"
if [ -z "$QUIET" ]; then systemctl start hoptics-radio.service; fi
