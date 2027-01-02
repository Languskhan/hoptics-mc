#!/usr/bin/env bash
# Packs Hoptics Zero as a .deb from what zero/build.sh made:  zero/deb/build.sh
#   -> zero/out/hoptics-zero.deb and zero/out/SHA256SUMS-deb.txt      (needs dpkg-deb; no root)
# (zero/deb/build.sh FROM TO, with DEB_ARCH: a test package from stand-in programs, for zero/test/deb_live.sh)
# The programs, scripts and units are the ones install.sh installs. Only their folders change: a package's files go in
# /usr/lib and /usr/bin, never /usr/local (that's for what people install by hand).
set -euo pipefail
export LC_ALL=C TZ=UTC
umask 022
H="$(cd "$(dirname "$0")" && pwd)"; Z="$(dirname "$H")"
S="${1:-$Z/out/hoptics-zero}"; O="${2:-$Z/out}"
[ -f "$S/hoptics-zero" ] && [ -f "$S/hoptics-radio" ] || { echo "run zero/build.sh first ($S has no build)"; exit 1; }
HZ=$(cat "$S/version")
printf '%s' "$HZ" | grep -Eq '^[0-9][0-9A-Za-z.+]{0,23}(-[0-9A-Za-z.+]{1,12})?$' || { echo "can't make a package version from '$HZ'"; exit 1; }
VERSION=${HZ/-/\~} # 0.15.8-beta -> 0.15.8~beta, which apt sorts before 0.15.8
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
P="$T/pkg"; LIB="$P/usr/lib/hoptics-zero"; DOC="$P/usr/share/doc/hoptics-zero"
mkdir -p "$P/DEBIAN" "$LIB" "$P/usr/bin" "$DOC" "$P/usr/lib/systemd/system/lightdm.service.d" "$P/usr/lib/systemd/system/fb_load.service.d" "$P/usr/lib/udev/rules.d" \
  "$P/usr/lib/modprobe.d" "$P/usr/share/APPLaunch/applications" "$P/usr/share/APPLaunch/share/images"
put() { # mode, from, to: text with the package's folders in it
  sed -e 's#/usr/local/lib/hoptics-zero#/usr/lib/hoptics-zero#g' -e 's#/usr/local/bin/hoptics#/usr/bin/hoptics#g' "$2" > "$3"
  chmod "$1" "$3"
}
install -m 0755 "$S/hoptics-zero" "$S/hoptics-radio" "$P/usr/bin/"
install -m 0755 "$S/rtl_sdr" "$S/rtl_test" "$S/hoptics-splash" "$LIB/"
for f in hoptics-cap-pins hoptics-hold hoptics-logo hoptics-open hoptics-tv hoptics-tv-mode hoptics-update; do put 0755 "$S/$f.sh" "$LIB/$f.sh"; done
for f in hoptics-boot hoptics-import hoptics-uninstall; do put 0755 "$H/$f.sh" "$LIB/$f.sh"; done
put 0644 "$S/alerts.py" "$LIB/alerts.py"
put 0644 "$S/reach.py" "$LIB/reach.py"
put 0644 "$S/hoptics-zero.env" "$LIB/hoptics-zero.env"
install -m 0644 "$S/version" "$LIB/version"
for f in boot import logo open tv tv-mode; do ln -s "../lib/hoptics-zero/hoptics-$f.sh" "$P/usr/bin/hoptics-$f"; done
ln -s ../lib/hoptics-zero/hoptics-uninstall.sh "$P/usr/bin/hoptics-zero-uninstall"
ln -s ../lib/hoptics-zero/rtl_test "$P/usr/bin/hoptics-rtl-test"
for f in hoptics-radio.service hoptics-splash.service hoptics-zero.service hoptics-update.service hoptics-update.path hoptics-tv.service hoptics-tv.path hoptics-logo.service hoptics-logo.path; do
  put 0644 "$S/$f" "$P/usr/lib/systemd/system/$f"; done
put 0644 "$S/hoptics-tv-lightdm.conf" "$P/usr/lib/systemd/system/lightdm.service.d/hoptics-tv.conf"
put 0644 "$S/hoptics-fb-load.conf" "$P/usr/lib/systemd/system/fb_load.service.d/hoptics.conf"
for f in "$S"/90-hoptics-*.rules; do put 0644 "$f" "$P/usr/lib/udev/rules.d/$(basename "$f")"; done
put 0644 "$S/hoptics-rtlsdr-blacklist.conf" "$P/usr/lib/modprobe.d/hoptics-rtlsdr-blacklist.conf"
put 0644 "$S/hoptics-zero.desktop" "$P/usr/share/APPLaunch/applications/hoptics-zero.desktop"
install -m 0644 "$S/hoptics_100.png" "$P/usr/share/APPLaunch/share/images/hoptics_100.png"
put 0644 "$S/README.txt" "$DOC/README.txt"
cp -r "$S/licenses" "$DOC/licenses"; find "$DOC/licenses" -type f -exec chmod 0644 {} +
{ echo "Hoptics Zero: https://github.com/Languskhan/hoptics-mc"; echo; cat "$Z/../LICENSE"; echo
  echo "What it's built from, with each part's licence, is in /usr/share/doc/hoptics-zero/licenses. rtl_sdr and rtl_test"
  echo "are GPL-2.0 (with libusb, LGPL-2.1); their source is in licenses/source."; } > "$DOC/copyright"
# nothing may still point at a script install's folders
if grep -rIl '/usr/local/\(lib/hoptics\|bin/hoptics\)' "$P"; then echo "these still name /usr/local"; exit 1; fi
for f in postinst prerm postrm; do install -m 0755 "$H/$f" "$P/DEBIAN/$f"; done
sed -e "s/^Architecture: .*/Architecture: ${DEB_ARCH:-arm64}/" -e "s/@VERSION@/$VERSION/" -e "s/@SIZE@/$(du -sk --apparent-size "$P/usr" | cut -f1)/" "$H/control.in" > "$P/DEBIAN/control"
(cd "$P" && find usr -type f -print0 | sort -z | xargs -0 md5sum) > "$P/DEBIAN/md5sums"
chmod 0644 "$P/DEBIAN/control" "$P/DEBIAN/md5sums"
export SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-$(git -C "$Z" log -1 --format=%ct 2>/dev/null || echo 0)}
find "$P" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
mkdir -p "$O"
dpkg-deb --root-owner-group -Zxz -b "$P" "$O/hoptics-zero.deb" > /dev/null
(cd "$O" && sha256sum hoptics-zero.deb > SHA256SUMS-deb.txt)
echo "-> $O/hoptics-zero.deb ($VERSION)"
