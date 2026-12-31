#!/usr/bin/env bash
# Builds the Hoptics-MC browser demo: the real screens in WebAssembly, one module per panel shape
#   out/hx-mc-land.wasm (320x240: T-Deck Plus, ThinkNode M9)   out/hx-mc-port.wasm (240x320: Heltec V4 kits)
# Needs Zig (pip install ziglang) for its clang + WASI libc, and LVGL 9.6 (fetched like the harness does).
# OUT=<dir> copies the modules there (the website's demo folder).
set -euo pipefail
cd "$(dirname "$0")"
ZIG=${ZIG:-python3 -m ziglang}
B=build; mkdir -p $B
L=${LVGL:-../harness/build/lvgl}
[ -d "$L/src" ] || git clone -q --depth 1 -b v9.6.0 https://github.com/lvgl/lvgl.git "$L"
T="-target wasm32-wasi"
DEFS="-DLV_CONF_INCLUDE_SIMPLE -DHX_DEMO"
INC="-I../hoptics/config -I../hoptics/ui -I../hoptics/ui/map -I$L -I$L/src"
CC="$ZIG cc $T -Os -Wno-#warnings $DEFS $INC"
CXX="$ZIG c++ $T -Os -std=c++17 -fno-exceptions -include wasi_compat.h -Wno-deprecated-declarations -Wno-#warnings $DEFS $INC"
# LVGL: built once, again when lv_conf.h changes
if [ ! -f $B/liblvgl.a ] || [ ../hoptics/config/lv_conf.h -nt $B/liblvgl.a ]; then
  rm -rf $B/lv; mkdir -p $B/lv
  find "$L/src" -name '*.c' | while read -r f; do $CC -c "$f" -o $B/lv/$(echo "$f" | md5sum | cut -c1-12).o; done
  $ZIG ar rcs $B/liblvgl.a $B/lv/*.o
fi
for f in ../hoptics/ui/fonts/*.c; do o=$B/$(basename "$f" .c).o; [ "$o" -nt "$f" ] || $CC -c "$f" -o "$o"; done
# the boot pictures, one set per orientation (made by the harness's build the same way)
for O in land port; do
  A=$([ $O = land ] && echo _320x240 || echo "")
  mkdir -p $B/boot_$O
  [ -f $B/boot_$O/hx_boot_bg.h ] || python3 ../tools/png_to_lvgl.py $B/boot_$O/hx_boot_bg.h ../assets/boot_bg_ridgelines$A.png \
    ../assets/boot_bg_constellation$A.png ../assets/boot_bg_aurora$A.png > /dev/null
done
$CXX -c ../hoptics/ui/hx_ui.cpp -o $B/hx_ui.o
$CXX -c ../hoptics/ui/hx_sitecheck.cpp -o $B/hx_sitecheck.o
# the themes' pictures and their decoder (PNGdec, Apache-2.0)
P=$B/PNGdec
[ -d "$P/src" ] || git clone -q --depth 1 -b 1.1.7 https://github.com/bitbank2/PNGdec.git "$P"
for f in "$P"/src/*.c; do o=$B/png_$(basename "$f" .c).o; [ -f "$o" ] || $CC -w -D__LINUX__ -I"$P/src" -c "$f" -o "$o"; done
[ -f $B/png_PNGdec.o ] || $CXX -w -D__LINUX__ -I"$P/src" -c "$P/src/PNGdec.cpp" -o $B/png_PNGdec.o
$CXX -D__LINUX__ -I"$P/src" -c ../hoptics/ui/hx_themeart.cpp -o $B/hx_themeart.o
$CXX -c ../hoptics/ui/hx_chasqui.cpp -o $B/hx_chasqui.o
$CXX -c tiles_demo.cpp -o $B/tiles_demo.o
$CXX -I../hoptics/ui/map -c demo.cpp -o $B/demo.o
mkdir -p out
for O in land port; do
  $CXX -I$B/boot_$O -c ../hoptics/ui/hx_bootscreen.cpp -o $B/boot_$O.o
  $ZIG c++ $T -Os -mexec-model=reactor -Wl,--strip-all \
    $B/demo.o $B/hx_ui.o $B/hx_sitecheck.o $B/hx_themeart.o $B/png_*.o $B/hx_chasqui.o $B/tiles_demo.o $B/boot_$O.o $B/hx_emoji_*.o $B/hx_mono_*.o $B/hx_text_*.o $B/hx_sym_*.o $B/liblvgl.a \
    -o out/hx-mc-$O.wasm
done
ls -l out
if [ -n "${OUT:-}" ]; then mkdir -p "$OUT" && cp out/*.wasm "$OUT"/; fi
