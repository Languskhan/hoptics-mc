#!/usr/bin/env bash
# Builds Hoptics Zero.  zero/build.sh            -> zero/out/hoptics-zero.tar.gz (arm64, for the Cardputer Zero)
#                       ARCH=host zero/build.sh  -> zero/build-host/hoptics-zero (this PC, for tests)
# Needs: g++ (host) or g++-aarch64-linux-gnu (arm64), python3 with Pillow, git. Fetches LVGL 9.6 and PNGdec once.
set -euo pipefail
Z="$(cd "$(dirname "$0")" && pwd)"; R="$(dirname "$Z")"
ARCH=${ARCH:-arm64}
if [ "$ARCH" = asan ]; then EXTRA_FLAGS="${EXTRA_FLAGS:-} -g -fsanitize=address,undefined -fno-omit-frame-pointer"; fi
if [ "$ARCH" = arm64 ]; then CC=aarch64-linux-gnu-gcc; CXX=aarch64-linux-gnu-g++; CPU="-mcpu=cortex-a53"; STRIP=aarch64-linux-gnu-strip
else CC=gcc; CXX=g++; CPU=""; STRIP=strip; fi
[ "$ARCH" = asan ] && OPTL="-fsanitize=address,undefined" || OPTL=""
B="$Z/build-$ARCH"; D="$Z/build-deps"; mkdir -p "$B/obj" "$D"
L="$D/lvgl"; P="$D/PNGdec"
[ -d "$L/src" ] || git clone -q --depth 1 -b v9.6.0 https://github.com/lvgl/lvgl.git "$L"
[ -d "$P/src" ] || git clone -q --depth 1 -b 1.1.7 https://github.com/bitbank2/PNGdec.git "$P"
[ -f "$D/meshcore-linux/lib/ed25519/verify.c" ] || FETCH_ONLY=1 bash "$Z/radio/build.sh" # MeshCore's signature check
OPT="-O2 $CPU ${EXTRA_FLAGS:-}"
DEFS="-DHX_THEME_PACK -DLV_FONT_UNSCII_8=1 -DLV_FONT_UNSCII_16=1 -DLV_CONF_INCLUDE_SIMPLE -D__LINUX__ -DLV_USE_QRCODE=1 -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -DHOPTICS_MAP_CACHE_KB=512000 -DHOPTICS_MAP_FS_RESERVE_KB=262144"
INC="-I$R/hoptics/config -I$R/hoptics/ui -I$R/hoptics/ui/map -I$L -I$L/src -I$P/src -I$Z"
# LVGL (once per lv_conf.h change)
STAMP="$B/lvgl.defs"; [ "$(cat "$STAMP" 2>/dev/null)" = "$DEFS" ] || rm -f "$B/liblvgl.a" # LVGL again when its options change
if [ ! -f "$B/liblvgl.a" ] || [ "$R/hoptics/config/lv_conf.h" -nt "$B/liblvgl.a" ]; then
  rm -f "$B"/obj/lv_*.o "$B/liblvgl.a"
  find "$L/src" -name '*.c' | while read -r f; do $CC -c $OPT -w $DEFS $INC "$f" -o "$B/obj/lv_$(echo "$f" | md5sum | cut -c1-12).o"; done
  ar rcs "$B/liblvgl.a" "$B"/obj/lv_*.o
  echo "$DEFS" > "$STAMP"
fi
if [ ! -f "$B/libpngdec.a" ]; then
  for f in "$P"/src/*.c "$P"/src/*.cpp; do
    $CXX -x "$( [ "${f##*.}" = c ] && echo c || echo c++ )" -c $OPT -w -D__LINUX__ -I"$P/src" "$f" -o "$B/obj/png_$(basename "$f").o"; done
  ar rcs "$B/libpngdec.a" "$B"/obj/png_*.o
fi
if [ ! -f "$B/libed25519.a" ]; then # checks an advert's signature (Reach)
  EDX=""; [ "$ARCH" = asan ] && EDX="-fno-sanitize=shift" # it shifts negative numbers on purpose
  for f in verify ge fe sc sha512; do $CC -c $OPT $EDX -w "$D/meshcore-linux/lib/ed25519/$f.c" -o "$B/obj/ed_$f.o"; done
  ar rcs "$B/libed25519.a" "$B"/obj/ed_*.o
fi
for f in "$R"/hoptics/ui/fonts/*.c "$Z"/fonts/*.c; do o="$B/obj/font_$(basename "$f" .c).o"; [ "$o" -nt "$f" ] || $CC -c $OPT $DEFS $INC "$f" -o "$o"; done
# boot pictures (landscape set; the Zero starts straight into the screens)
mkdir -p "$B/boot"
[ -f "$B/boot/hx_boot_bg.h" ] || python3 "$R/tools/png_to_lvgl.py" "$B/boot/hx_boot_bg.h" "$R"/assets/boot_bg_ridgelines_320x240.png \
  "$R"/assets/boot_bg_constellation_320x240.png "$R"/assets/boot_bg_aurora_320x240.png > /dev/null
# the themes' own pictures (zero/themes, drawn by tools/make_theme_art.py)
if [ ! -f "$B/boot/hx_themes.h" ] || [ -n "$(find "$Z/themes" -newer "$B/boot/hx_themes.h" -name '*.png')" ]; then
  T="$Z/themes"; python3 "$R/tools/png_to_lvgl.py" "$B/boot/hx_themes.h" "$T/8bit.png" "$T/containment.png" "$T/terminal.png" "$T/rainbow.png" "$T/waifu.png" "$T/fieldops.png" "$T/bunker.png" "$T/bluffman.png" > /dev/null
  sed -i 's/HOPTICS_BOOT_BG/HX_THEME/g; s/hoptics_boot_bg/hx_theme_art/g' "$B/boot/hx_themes.h"
fi
# and their TV pictures, kept as the PNGs they are
if [ ! -f "$B/boot/hx_tvthemes.h" ] || [ -n "$(find "$Z/themes/tv" -newer "$B/boot/hx_tvthemes.h" -name '*.png')" ]; then
  python3 - "$Z/themes/tv" > "$B/boot/hx_tvthemes.h.new" <<'PY'
import sys
N = "8bit containment terminal rainbow waifu fieldops bunker bluffman".split()
D = [open(f"{sys.argv[1]}/{n}.png", "rb").read() for n in N]
print("#pragma once\n#include <cstddef>\n#include <cstdint>")
for i, d in enumerate(D):
    print(f"static const uint8_t kTvArt{i}[] = {{")
    for k in range(0, len(d), 32):
        print(",".join(map(str, d[k:k + 32])) + ",")
    print("};")
print("static const uint8_t *const kTvArt[] = {" + ", ".join(f"kTvArt{i}" for i in range(len(D))) + "};")
print("static const size_t kTvArtLen[] = {" + ", ".join(str(len(d)) for d in D) + "};")
PY
  mv "$B/boot/hx_tvthemes.h.new" "$B/boot/hx_tvthemes.h"
fi
CXXF="-std=c++17 $OPT -Wall -Wno-unused-function -Wno-deprecated-declarations -fstack-protector-strong -D_FORTIFY_SOURCE=2 $DEFS $INC"
$CXX $CXXF -c "$R/hoptics/ui/hx_ui.cpp" -o "$B/obj/hx_ui.o"
$CXX $CXXF -c "$R/hoptics/ui/map/hx_tiles.cpp" -o "$B/obj/hx_tiles.o"
$CXX $CXXF -c "$R/hoptics/ui/hx_sitecheck.cpp" -o "$B/obj/hx_sitecheck.o"
$CXX $CXXF -c "$R/hoptics/ui/hx_chasqui.cpp" -o "$B/obj/hx_chasqui.o"
$CXX $CXXF -I"$B/boot" -c "$R/hoptics/ui/hx_bootscreen.cpp" -o "$B/obj/hx_boot.o"
for f in hx_link hx_gps hx_mt hx_sdr zero_model zero_dash zero_dash_pages zero_dash_insights zero_dash_packets zero_dash_team zero_dash_reach zero_dash_nodemap zero_nodemap zero_picture zero_splash_pick zero_themeart zero_theme zero_tvart zero_mappane zero_teammap zero_page zero_team zero_child zero_reach zero_reachmap zero_reachpage zero_insights zero_ins_flow zero_ins_heat zero_ins_quality zero_ins_radar zero_ins_traffic zero_ins_mix zero_wf zero_tools zero_text zero_main; do $CXX $CXXF -I"$B/boot" -c "$Z/$f.cpp" -o "$B/obj/$f.o"; done
LINK="-pie -static-libstdc++ -static-libgcc"; [ "$ARCH" = arm64 ] && LINK="-static-pie"; [ "$ARCH" = asan ] && LINK="-pie"
$CXX $OPT $OPTL $LINK -Wl,-z,relro,-z,now -o "$B/hoptics-zero" \
  "$B"/obj/hx_*.o "$B"/obj/zero_*.o "$B"/obj/font_*.o "$B/liblvgl.a" "$B/libpngdec.a" "$B/libed25519.a" -lm -pthread
# the start-up splash: a small program of its own, so it's up long before Hoptics is
$CXX $CXXF $OPTL $LINK -Wl,-z,relro,-z,now -o "$B/hoptics-splash" "$Z/zero_splash_main.cpp" "$Z/zero_splash.cpp" "$Z/zero_splash_pick.cpp" -lm
echo "-> $B/hoptics-zero"
if [ "$ARCH" = arm64 ]; then
  O="$Z/out/hoptics-zero"; rm -rf "$Z/out"; mkdir -p "$O"
  $STRIP -o "$O/hoptics-zero" "$B/hoptics-zero"; $STRIP -o "$O/hoptics-splash" "$B/hoptics-splash"
  # Hoptics Radio: MeshCore driving the cap, so a stock Zero needs no other companion
  ARCH=arm64 bash "$Z/radio/build.sh"
  install -m 0755 "$Z/radio/build-arm64/hoptics-radio" "$O/hoptics-radio"
  # the licences of what hoptics-radio is built from (all MIT, ed25519 zlib), shipped with it
  BD="$Z/build-deps"; L="$O/licenses"; mkdir -p "$L"
  cp "$BD/meshcore-linux/license.txt" "$L/MeshCore.txt"; cp "$BD/meshcore-linux/lib/ed25519/license.txt" "$L/ed25519.txt"
  cp "$BD/RadioLib/license.txt" "$L/RadioLib.txt"; cp "$BD/CayenneLPP/LICENSE.md" "$L/CayenneLPP.txt"
  cp "$BD/base64_arduino/LICENSE" "$L/base64_arduino.txt"; sed -n '1,22p' "$BD/arduinolibs/libraries/Crypto/Crypto.h" > "$L/Crypto.txt"
  # and of hoptics-zero itself
  cp "$BD/lvgl/LICENCE.txt" "$L/LVGL.txt"; cp "$BD/PNGdec/LICENSE" "$L/PNGdec.txt"; cp "$R"/hoptics/ui/fonts/*.txt "$Z"/fonts/*.txt "$L/"
  # the waterfall's rtl_sdr and rtl_test (RTL-SDR Blog drivers, GPL-2.0, with libusb, LGPL-2.1), with their source
  ARCH=arm64 bash "$Z/sdr/build.sh"
  install -m 0755 "$Z/sdr/build-arm64/rtl_sdr" "$O/rtl_sdr"; install -m 0755 "$Z/sdr/build-arm64/rtl_test" "$O/rtl_test"
  cp "$BD/rtl-sdr-blog/COPYING" "$L/rtl-sdr-blog.txt"; cp "$BD/libusb/COPYING" "$L/libusb.txt"
  mkdir -p "$L/source"
  git -C "$BD/rtl-sdr-blog" archive --format=tar.gz --prefix=rtl-sdr-blog/ -o "$L/source/rtl-sdr-blog.tar.gz" HEAD
  git -C "$BD/libusb" archive --format=tar.gz --prefix=libusb/ -o "$L/source/libusb.tar.gz" HEAD
  cp "$Z/sdr/build.sh" "$L/source/build-rtl-sdr.sh"; cp "$Z/sdr/libusb_config.h" "$L/source/libusb_config.h"
  cp -r "$Z/dist/." "$O/"; rm -rf "$O/__pycache__"; chmod 0755 "$O/install.sh" "$O/hoptics-update.sh" "$O/hoptics-tv.sh" "$O/hoptics-open.sh" "$O/hoptics-uninstall.sh" "$O/hoptics-hold.sh" "$O/hoptics-tv-mode.sh" "$O/hoptics-logo.sh"
  # the version, for the updater to compare with what it finds published (ctrl+U)
  sed -n 's/^#define HZ_VERSION "\([^"]*\)".*/\1/p' "$Z/zero_model.h" | head -1 > "$O/version"
  (cd "$Z/out" && tar czf hoptics-zero.tar.gz hoptics-zero && sha256sum hoptics-zero.tar.gz > SHA256SUMS.txt)
  # the version the Download page shows, from the one the program reports
  sed -n 's/^#define HZ_VERSION "\([^"]*\)".*/\1/p' "$Z/zero_model.h" | head -1 > "$Z/out/version.txt"
  grep -Eq '^[0-9][0-9A-Za-z.+-]{0,31}$' "$Z/out/version.txt" || { echo "no version in zero_model.h"; exit 1; }
  echo "-> $Z/out/hoptics-zero.tar.gz"
fi
