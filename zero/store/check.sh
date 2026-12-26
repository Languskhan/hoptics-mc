#!/usr/bin/env bash
# Runs the CardputerZero Store's own checks on the Store edition, with the rules as they are today (its packages repo is
# fetched): zero/store/check.sh [FILE.deb]     Needs git, python3, dpkg-deb.
set -euo pipefail
H="$(cd "$(dirname "$0")" && pwd)"; Z="$(dirname "$H")"
DEB="${1:-$(ls -t "$Z"/out/hoptics_*_arm64.deb | head -n 1)}"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
R="${STORE_REPO:-$T/packages}"
[ -d "$R/pool" ] || git clone -q --depth 1 https://github.com/CardputerZero/packages "$R"
fails=0; check() { if [ -s "$2" ]; then echo "FAIL $1"; sed 's/^/     /' "$2"; fails=$((fails + 1)); else echo "ok   $1"; fi; }
export BOT_COMMENT_LANGUAGE=en
PKG=$(dpkg-deb -f "$DEB" Package)
: > "$T/paths"; python3 "$R/.github/scripts/install_path_policy.py" "$PKG" "$DEB" "$T/paths"; check "every file is somewhere the Store allows" "$T/paths"
dpkg-deb -c "$DEB" > "$T/list"
grep -q 'usr/share/APPLaunch/applications/.*\.desktop$' "$T/list" && : > "$T/e" || echo "no .desktop" > "$T/e"; check "a home screen entry" "$T/e"
awk '{print $1}' "$T/list" | grep -E '^[-l].{2}[sS]|^[-l].{5}[sS]|^[bc]' > "$T/e" || true; check "no setuid, setgid or device files" "$T/e"
grep -E '\.(service|path|timer|socket)$' "$T/list" > "$T/e" || true; check "no services at all, so none run as root" "$T/e"
# the maintainer-script patterns, taken from the Store's own script so they can't drift
RE=$(grep -m1 -oP "grep -qE '\Krm\[\[:space:\]\].*(?=' \"/tmp/ctrl)" "$R/.github/scripts/validate-package-pr.sh") || { echo "FAIL the Store's script check has changed: look at validate-package-pr.sh"; exit 1; }
dpkg-deb -e "$DEB" "$T/ctrl"; : > "$T/e"
for s in preinst postinst prerm postrm; do [ -f "$T/ctrl/$s" ] && grep -nHE "$RE" "$T/ctrl/$s" >> "$T/e" || true; done; check "install scripts have none of the patterns it refuses" "$T/e"
[ "$(basename "$DEB")" = "${PKG}_$(dpkg-deb -f "$DEB" Version)_$(dpkg-deb -f "$DEB" Architecture).deb" ] && : > "$T/e" || basename "$DEB" > "$T/e"; check "file name" "$T/e"
# the listing, as czdev turns it into meta.json
mkdir -p "$T/m/screenshots"
python3 - "$H" "$T/m" <<'P'
import json, os, shutil, sys
h, m = sys.argv[1:]
b = json.load(open(h + "/app-builder.json")); s = b["store"]
d = dict(s, title=b["app_name"], icon=os.path.basename(s["icon"]), screenshots=["screenshots/" + os.path.basename(x) for x in s["screenshots"]])
for src, to in [(s["icon"], d["icon"])] + list(zip(s["screenshots"], d["screenshots"])):
    if os.path.exists(f"{h}/{src}"): shutil.copy(f"{h}/{src}", f"{m}/{to}")
json.dump(d, open(m + "/meta.json", "w"))
P
: > "$T/e"; DEB_MAINTAINER=$(dpkg-deb -f "$DEB" Maintainer) python3 "$R/.github/scripts/store_meta_policy.py" "$PKG" "$T/m" "$R/pool/main" "$T/e" "$T/w"; check "the listing, icon and screenshots" "$T/e"
[ ! -s "$T/w" ] || sed 's/^/note /' "$T/w"
[ "$fails" = 0 ] && echo "ready for the Store: $DEB" || exit 1
