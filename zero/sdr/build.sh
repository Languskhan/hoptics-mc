#!/usr/bin/env bash
# Hoptics Zero's own rtl_sdr and rtl_test, for the waterfall (ctrl+W), built from the RTL-SDR Blog drivers: they run the
# RTL-SDR Blog V3, V4 and V4 Lite (the V4's R828D tuner needs these; the rtl-sdr 0.6 in Debian bookworm can't tune it)
# and every other RTL2832U stick the Osmocom drivers know (Nooelec, generic DVB-T sticks...). Static, with libusb built
# in without udev, and the TV-tuner kernel driver let go of by the program itself, so nothing needs installing and the
# stick needs no unplugging. Both sources are pinned to a commit and checked.
#   zero/sdr/build.sh            -> zero/sdr/build-arm64/{rtl_sdr,rtl_test}
#   ARCH=host zero/sdr/build.sh  -> zero/sdr/build-host/  (this PC)
set -euo pipefail
S="$(cd "$(dirname "$0")" && pwd)"; Z="$(dirname "$S")"
ARCH=${ARCH:-arm64}
if [ "$ARCH" = arm64 ]; then CC=aarch64-linux-gnu-gcc; CPU="-mcpu=cortex-a53"; STRIP=aarch64-linux-gnu-strip; LINK="-static-pie"
else CC=gcc; CPU=""; STRIP=strip; LINK="-pie"; fi
D="$Z/build-deps"; B="$S/build-$ARCH"; mkdir -p "$D" "$B/obj"
# name, URL, tag, the commit that tag must be
fetch() {
  [ -d "$D/$1/.git" ] || git -c advice.detachedHead=false clone -q --depth 1 -b "$3" "$2" "$D/$1"
  [ "$(git -C "$D/$1" rev-parse HEAD)" = "$4" ] || { echo "$1 isn't commit $4 (tag $3 moved?): remove $D/$1 and check"; exit 1; }
}
fetch libusb https://github.com/libusb/libusb.git v1.0.29 15a7ebb4d426c5ce196684347d2b7cafad862626
fetch rtl-sdr-blog https://github.com/rtlsdrblog/rtl-sdr-blog.git V1.4.1 67d4a4ed54e964be128a69c05bf95625a16c52d2
U="$D/libusb"; R="$D/rtl-sdr-blog"
OPT="-O2 $CPU -fPIE -fstack-protector-strong -D_FORTIFY_SOURCE=2 -w"
rm -f "$B"/obj/*.o
mkdir -p "$B/inc"; cp "$S/libusb_config.h" "$B/inc/config.h" # libusb includes <config.h>
for f in core descriptor hotplug io strerror sync os/events_posix os/threads_posix os/linux_usbfs os/linux_netlink; do
  $CC $OPT -std=gnu11 -I"$B/inc" -I"$U/libusb" -I"$U/libusb/os" -c "$U/libusb/$f.c" -o "$B/obj/usb_$(basename "$f").o"
done
for f in librtlsdr tuner_e4k tuner_fc0012 tuner_fc0013 tuner_fc2580 tuner_r82xx convenience/convenience; do
  $CC $OPT -std=gnu11 -DDETACH_KERNEL_DRIVER=1 -I"$R/include" -I"$U/libusb" -c "$R/src/$f.c" -o "$B/obj/rtl_$(basename "$f").o"
done
for p in rtl_sdr rtl_test; do
  $CC $OPT -std=gnu11 -DDETACH_KERNEL_DRIVER=1 -I"$R/include" -I"$R/src" -I"$U/libusb" -c "$R/src/$p.c" -o "$B/obj/main_$p.o"
  $CC $OPT $LINK -Wl,-z,relro,-z,now -o "$B/$p" "$B/obj/main_$p.o" "$B"/obj/rtl_*.o "$B"/obj/usb_*.o -lm -pthread
  $STRIP "$B/$p"
done
echo "-> $B/rtl_sdr $B/rtl_test"
