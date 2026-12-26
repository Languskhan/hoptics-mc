#!/usr/bin/env bash
# Packs the CardputerZero Store edition from what zero/build.sh made:  zero/store/build.sh
#   -> zero/out/hoptics_VERSION_arm64.deb      (needs dpkg-deb; no root)
# The same programs as the full package (zero/deb), run as an ordinary app: no services, no root helpers, no sudo rule.
# zero/store/check.sh runs the Store's own checks on it.
set -euo pipefail
export LC_ALL=C TZ=UTC
umask 022
H="$(cd "$(dirname "$0")" && pwd)"; Z="$(dirname "$H")"
S="${1:-$Z/out/hoptics-zero}"; O="${2:-$Z/out}"; ARCH="${DEB_ARCH:-arm64}"
[ -f "$S/hoptics-zero" ] && [ -f "$S/hoptics-radio" ] || { echo "run zero/build.sh first ($S has no build)"; exit 1; }
HZ=$(cat "$S/version")
printf '%s' "$HZ" | grep -Eq '^[0-9][0-9A-Za-z.+]{0,23}(-[0-9A-Za-z.+]{1,12})?$' || { echo "can't make a package version from '$HZ'"; exit 1; }
VERSION=${HZ/-/\~} # 0.15.8-beta -> 0.15.8~beta, which apt sorts before 0.15.8
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
P="$T/pkg"; LIB="$P/usr/lib/hoptics"; DOC="$P/usr/share/doc/hoptics"; AL="$P/usr/share/APPLaunch"
mkdir -p "$P/DEBIAN" "$LIB" "$P/usr/bin" "$DOC" "$P/usr/lib/tmpfiles.d" "$P/usr/lib/udev/rules.d" "$AL/applications" "$AL/share/images"
install -m 0755 "$H/hoptics.sh" "$P/usr/bin/hoptics"
install -m 0755 "$S/hoptics-zero" "$S/hoptics-radio" "$S/rtl_sdr" "$S/rtl_test" "$LIB/"
install -m 0644 "$S/alerts.py" "$S/reach.py" "$S/version" "$H/hoptics.env" "$LIB/"
install -m 0644 "$H/hoptics.tmpfiles" "$P/usr/lib/tmpfiles.d/hoptics.conf"
install -m 0644 "$S/90-hoptics-rtlsdr.rules" "$P/usr/lib/udev/rules.d/"
install -m 0644 "$H/hoptics.desktop" "$AL/applications/hoptics.desktop"
install -m 0644 "$S/hoptics_100.png" "$AL/share/images/hoptics_100.png"
install -m 0644 "$H/README.txt" "$DOC/"
cp -r "$S/licenses" "$DOC/licenses"; find "$DOC/licenses" -type f -exec chmod 0644 {} +
{ echo "Hoptics: https://github.com/Languskhan/hoptics-mc"; echo; cat "$Z/../LICENSE"; echo
  echo "What it's built from, with each part's licence, is in /usr/share/doc/hoptics/licenses. rtl_sdr and rtl_test"
  echo "are GPL-2.0 (with libusb, LGPL-2.1); their source is in licenses/source."; } > "$DOC/copyright"
install -m 0755 "$H/postinst" "$P/DEBIAN/postinst"
sed -e "s/^Architecture: .*/Architecture: $ARCH/" -e "s/@VERSION@/$VERSION/" -e "s/@SIZE@/$(du -sk --apparent-size "$P/usr" | cut -f1)/" "$H/control.in" > "$P/DEBIAN/control"
(cd "$P" && find usr -type f -print0 | sort -z | xargs -0 md5sum) > "$P/DEBIAN/md5sums"
chmod 0644 "$P/DEBIAN/control" "$P/DEBIAN/md5sums"
export SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-$(git -C "$Z" log -1 --format=%ct 2>/dev/null || echo 0)}
find "$P" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
mkdir -p "$O"
F="$O/hoptics_${VERSION}_$ARCH.deb"
dpkg-deb --root-owner-group -Zxz -b "$P" "$F" > /dev/null
echo "-> $F"
