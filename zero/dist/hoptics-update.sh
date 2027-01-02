#!/bin/sh
# Hoptics Zero updater (MIT licence). Runs as root, started by hoptics-update.path when Hoptics Zero (an unprivileged
# user) writes "check", "install" or "tools" to /var/lib/hoptics-zero/update-request. That one word is all it takes from the
# app: what to download, the checks and the install are all decided here.
#   check:   is the published Hoptics Zero newer than the one installed?
#   install: download it over HTTPS, check its SHA-256 against the published one, check every name in the archive,
#            keep the running programs in /usr/local/lib/hoptics-zero/previous, then run its installer (which keeps
#            settings, data and the radio's identity, and restarts Hoptics).
#   tools:   the QR scan's two programs, rpicam-apps and zbar-tools, from the system's own package sources. Those two
#            names are fixed here. Its status goes to tools-status, next to the other one.
# The status goes to /var/lib/hoptics-update/status (root's own folder; the app only reads it).
set -eu
umask 022
REQ=/var/lib/hoptics-zero/update-request
OUT=/var/lib/hoptics-update
LIB=/usr/local/lib/hoptics-zero
BASE=https://raw.githubusercontent.com/Languskhan/hoptics-mc/zero-builds
install -d -m 0755 "$OUT"

word=""
if [ -f "$REQ" ] && [ ! -L "$REQ" ]; then
  word=$(head -c 16 "$REQ" | tr -cd 'a-z')
fi
rm -f "$REQ"
case "$word" in check|install|tools) ;; *) exit 0 ;; esac

if [ "$word" = tools ]; then
  tsay() { # replaced whole, as the other status
    printf '%s\n' "$@" > "$OUT/tools.tmp"
    chmod 0644 "$OUT/tools.tmp"
    mv -f "$OUT/tools.tmp" "$OUT/tools-status"
  }
  tsay state=installing
  export DEBIAN_FRONTEND=noninteractive
  # a fresh system's package lists can be empty or stale. Nothing is ever removed, and nothing is asked
  apt-get update -q -o DPkg::Lock::Timeout=120 < /dev/null > /dev/null 2>&1 || true
  if apt-get install -y -q --no-install-recommends --no-remove -o DPkg::Lock::Timeout=120 rpicam-apps zbar-tools < /dev/null; then
    tsay state=done
  else
    tsay state=error "msg=Couldn't install them (no internet?)."
  fi
  exit 0
fi

CUR=$(head -c 32 "$LIB/version" 2>/dev/null | tr -cd '0-9A-Za-z.+-' || true)
[ -n "$CUR" ] || CUR=0
say() { # the status, replaced whole (a half-written file is never read)
  printf '%s\n' "$@" > "$OUT/status.tmp"
  chmod 0644 "$OUT/status.tmp"
  mv -f "$OUT/status.tmp" "$OUT/status"
}
fail() { say state=error "msg=$1" "current=$CUR"; echo "hoptics-update: $1" >&2; exit 0; }

T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT INT TERM
get() { # file, most bytes, seconds: HTTPS only, certificates checked by curl
  curl -fsS --proto =https --tlsv1.2 --max-redirs 0 --max-time "$3" --max-filesize "$2" -o "$T/$1" "$BASE/$1"
}
newer() { [ "$1" != "$2" ] && [ "$(printf '%s\n%s\n' "$1" "$2" | sort -V | tail -n 1)" = "$1" ]; }

[ "$word" = check ] && say state=checking "current=$CUR"
command -v curl >/dev/null || fail "curl isn't installed (sudo apt install curl)"
get version.txt 64 20 || fail "couldn't reach the update server (no internet?)"
NEW=$(head -c 32 "$T/version.txt" | tr -d '\r\n')
printf '%s' "$NEW" | grep -Eq '^[0-9][0-9A-Za-z.+-]{0,31}$' || fail "the published version isn't valid"
if ! newer "$NEW" "$CUR"; then say state=current "current=$CUR" "latest=$NEW"; exit 0; fi
if [ "$word" = check ]; then say state=available "current=$CUR" "latest=$NEW"; exit 0; fi

say state=installing "current=$CUR" "latest=$NEW"
# installed as a package (the .deb): the update is the new package, put in by apt, so apt's own record stays true
if [ "$LIB" = /usr/lib/hoptics-zero ]; then
  get SHA256SUMS-deb.txt 4096 20 || fail "couldn't download the checksums"
  get hoptics-zero.deb 67108864 600 || fail "couldn't download the update"
  WANT=$(awk '$2 == "hoptics-zero.deb" || $2 == "*hoptics-zero.deb" { print $1; exit }' "$T/SHA256SUMS-deb.txt")
  GOT=$(sha256sum "$T/hoptics-zero.deb" | cut -d' ' -f1)
  printf '%s' "$WANT" | grep -Eq '^[0-9a-f]{64}$' && [ "$WANT" = "$GOT" ] || fail "the download's checksum doesn't match: not installed"
  # it must be this package, for this Zero, in the version that was announced
  PKG=$(dpkg-deb --showformat='${Package} ${Architecture} ${Version}' -W "$T/hoptics-zero.deb" 2>/dev/null) || fail "the package can't be read"
  [ "$PKG" = "hoptics-zero $(dpkg --print-architecture) $(printf '%s' "$NEW" | sed 's/-/~/')" ] || fail "the package isn't Hoptics Zero $NEW: not installed"
  # the running programs, to go back to by hand if the new one misbehaves
  install -d -m 0755 "$OUT/previous"
  cp -f /usr/bin/hoptics-zero /usr/bin/hoptics-radio "$LIB/version" "$OUT/previous/" || true
  # it waits for another apt to finish, never removes anything, and asks nothing
  if ! DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends --no-remove -o DPkg::Lock::Timeout=120 \
    "$T/hoptics-zero.deb" < /dev/null > "$T/log" 2>&1; then
    cat "$T/log" >&2
    fail "apt couldn't install it (journalctl -u hoptics-update shows why)"
  fi
  cat "$T/log"
  CUR=$NEW
  say state=done "current=$NEW" "latest=$NEW"
  exit 0
fi
get SHA256SUMS.txt 4096 20 || fail "couldn't download the checksums"
get hoptics-zero.tar.gz 67108864 600 || fail "couldn't download the update"
WANT=$(awk '$2 == "hoptics-zero.tar.gz" || $2 == "*hoptics-zero.tar.gz" { print $1; exit }' "$T/SHA256SUMS.txt")
GOT=$(sha256sum "$T/hoptics-zero.tar.gz" | cut -d' ' -f1)
printf '%s' "$WANT" | grep -Eq '^[0-9a-f]{64}$' && [ "$WANT" = "$GOT" ] || fail "the download's checksum doesn't match: not installed"
# every name in the archive: plain names under hoptics-zero/, nothing absolute, no "..", only files and folders
tar tzf "$T/hoptics-zero.tar.gz" > "$T/list" 2>/dev/null || fail "the archive can't be read"
if grep -Evq '^hoptics-zero(/[A-Za-z0-9_][A-Za-z0-9._-]*)*/?$' "$T/list" || grep -q '\.\.' "$T/list"; then
  fail "the archive holds unexpected names: not installed"
fi
mkdir "$T/x"
tar xzf "$T/hoptics-zero.tar.gz" -C "$T/x" --no-same-owner --no-overwrite-dir || fail "the archive can't be unpacked"
[ -z "$(find "$T/x" ! -type f ! -type d)" ] || fail "the archive holds links or special files: not installed"
[ -f "$T/x/hoptics-zero/install.sh" ] && [ -f "$T/x/hoptics-zero/hoptics-zero" ] || fail "the archive isn't a Hoptics Zero build"
# the running programs, to go back to by hand if the new one misbehaves (see README.txt)
install -d -m 0755 "$LIB/previous"
for f in /usr/local/bin/hoptics-zero /usr/local/bin/hoptics-radio "$LIB/version"; do
  [ -f "$f" ] && cp -f "$f" "$LIB/previous/" || true
done
if ! (cd "$T/x/hoptics-zero" && sh ./install.sh) > "$T/log" 2>&1; then
  cat "$T/log" >&2
  fail "the installer stopped (journalctl -u hoptics-update shows why)"
fi
cat "$T/log"
printf '%s\n' "$NEW" > "$LIB/version"
CUR=$NEW
say state=done "current=$NEW" "latest=$NEW"
