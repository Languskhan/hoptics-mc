#!/bin/sh
# Hoptics Zero in one line, on the Cardputer Zero itself (MIT licence). In the Zero's terminal (or over ssh):
#   curl -fsSL https://raw.githubusercontent.com/Languskhan/hoptics-mc/main/zero/get.sh | sudo sh
# Options go to the installer after "-s --", e.g.  ... | sudo sh -s -- --boot launcher
# It only works once this is on the main branch. Integrity only: the checksum comes from the same place as the
# build (as for ctrl+U); the builds aren't signed yet (SECURITY.md).
# Rather read it first?  curl -fsSLO https://raw.githubusercontent.com/Languskhan/hoptics-mc/main/zero/get.sh
#                        less get.sh && sudo sh get.sh
# What it does: downloads the published Hoptics Zero over HTTPS (the same build and the same checks as ctrl+U's
# updater: its SHA-256 against the published one, every name in the archive), unpacks it in a private temporary
# folder and runs its install.sh, which keeps any settings, data and radio identity already there. The QR scan's
# camera tools are added by the installer.
set -eu
umask 022
# everything is in main, called on the last line: a download cut short runs nothing
main() {
  BASE=https://raw.githubusercontent.com/Languskhan/hoptics-mc/zero-builds

  say() { printf 'hoptics: %s\n' "$*"; }
  die() { printf 'hoptics: %s\n' "$*" >&2; exit 1; }

  [ "$(id -u)" = 0 ] || die "run it with sudo:  curl -fsSL https://raw.githubusercontent.com/Languskhan/hoptics-mc/main/zero/get.sh | sudo sh"
  [ "$(uname -m)" = aarch64 ] || die "this is for the Cardputer Zero (aarch64), not $(uname -m)"
  command -v curl >/dev/null || die "curl isn't installed: sudo apt install curl, then run this again"
  for t in tar sha256sum awk mktemp; do command -v "$t" >/dev/null || die "$t is missing (is this Raspberry Pi OS?)"; done

  T=$(mktemp -d)
  trap 'rm -rf "$T"' EXIT INT TERM
  get() { # file, most bytes, seconds: HTTPS only, certificates checked, no redirects
    curl -fsS --proto =https --tlsv1.2 --max-redirs 0 --max-time "$3" --max-filesize "$2" -o "$T/$1" "$BASE/$1"
  }

  say "finding the latest Hoptics Zero..."
  get version.txt 64 30 || die "couldn't reach GitHub (is the Zero on Wi-Fi? try: ping -c1 github.com)"
  NEW=$(head -c 32 "$T/version.txt" | tr -d '\r\n')
  printf '%s' "$NEW" | grep -Eq '^[0-9][0-9A-Za-z.+-]{0,31}$' || die "the published version isn't valid"
  say "downloading Hoptics Zero $NEW..."
  get SHA256SUMS.txt 4096 30 || die "couldn't download the checksums"
  get hoptics-zero.tar.gz 67108864 900 || die "couldn't download Hoptics Zero (try again: the Wi-Fi may have dropped)"
  WANT=$(awk '$2 == "hoptics-zero.tar.gz" || $2 == "*hoptics-zero.tar.gz" { print $1; exit }' "$T/SHA256SUMS.txt")
  GOT=$(sha256sum "$T/hoptics-zero.tar.gz" | cut -d' ' -f1)
  printf '%s' "$WANT" | grep -Eq '^[0-9a-f]{64}$' && [ "$WANT" = "$GOT" ] || die "the download's checksum doesn't match: nothing was installed"
  # every name in the archive: plain names under hoptics-zero/, nothing absolute, no "..", only files and folders
  tar tzf "$T/hoptics-zero.tar.gz" > "$T/list" 2>/dev/null || die "the download can't be read: nothing was installed"
  if grep -Evq '^hoptics-zero(/[A-Za-z0-9_][A-Za-z0-9._-]*)*/?$' "$T/list" || grep -q '\.\.' "$T/list"; then
    die "the download holds unexpected names: nothing was installed"
  fi
  mkdir "$T/x"
  tar xzf "$T/hoptics-zero.tar.gz" -C "$T/x" --no-same-owner --no-same-permissions --no-overwrite-dir || die "the download can't be unpacked"
  [ -z "$(find "$T/x" ! -type f ! -type d)" ] || die "the download holds links or special files: nothing was installed"
  [ -f "$T/x/hoptics-zero/install.sh" ] && [ -f "$T/x/hoptics-zero/hoptics-zero" ] || die "the download isn't a Hoptics Zero build"

  say "installing (a minute or two; the camera tools for the QR scan come too)..."
  # stdin is this script when it's piped in: the installer gets none, so nothing in it can wait on a question
  (cd "$T/x/hoptics-zero" && HOPTICS_INSTALL_TOOLS=1 sh ./install.sh "$@") < /dev/null || die "the installer stopped (see above). Nothing you had was removed"
  say "done: Hoptics Zero $NEW is installed and starting. First time? Set your region in More > Radio > Preset."
  say "later updates: ctrl+U in Hoptics."
}
main "$@"
