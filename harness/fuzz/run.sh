#!/bin/bash
# Fuzzes the parsers that read what strangers send (the web server's JSON and paths, the live feed's messages, the site check's radio readings, the GPS receiver's sentences, the city locator's card file, Chasqui's team messages,
# the Cardputer Zero's radio links, GPS, QR codes, alert lines, the RTL-SDR's samples and Hoptics Radio's companion
# link, simulation packets and file paths) with
# libFuzzer under ASan/UBSan, for N seconds each (default 60). Exits non-zero on the first crash, leak or undefined
# behaviour, with the input that caused it in the log. Needs clang. Run from anywhere.
set -e
cd "$(dirname "$0")"
T=${1:-60}
N=../../hoptics/net
B=$(mktemp -d)
F="-g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all -I$N -I../../hoptics/hal"
clang++ -std=gnu++14 $F -I../../hoptics/ui fuzz_parse.cpp $N/hx_parse.cpp -o $B/fuzz_parse
clang++ -std=gnu++14 $F fuzz_nmea.cpp -o $B/fuzz_nmea
clang++ -std=gnu++14 $F fuzz_feed.cpp $N/hx_feed.cpp -o $B/fuzz_feed
clang++ -std=gnu++14 $F -I../../hoptics/ui fuzz_sitecheck.cpp ../../hoptics/ui/hx_sitecheck.cpp -o $B/fuzz_sitecheck
clang++ -std=gnu++14 $F -I../../hoptics/ui fuzz_city.cpp ../../hoptics/ui/hx_city.cpp -o $B/fuzz_city
clang++ -std=gnu++17 $F -I../../hoptics/ui fuzz_chasqui.cpp ../../hoptics/ui/hx_chasqui.cpp -o $B/fuzz_chasqui
# the Cardputer Zero: its MeshCore and Meshtastic radio links, and its GPS, QR and alert text (C++17)
Z=../../zero
ZF="$F -std=c++17 -I$Z -I../../hoptics/ui"
ZS="$Z/hx_link.cpp $Z/hx_gps.cpp $Z/hx_mt.cpp $Z/zero_model.cpp"
clang++ $ZF fuzz_zero_link.cpp $ZS -o $B/fuzz_zero_link
clang++ $ZF fuzz_zero_mt.cpp $ZS -o $B/fuzz_zero_mt
clang++ $ZF fuzz_zero_text.cpp $Z/zero_text.cpp $Z/hx_link.cpp $Z/hx_gps.cpp -o $B/fuzz_zero_text
clang++ $ZF fuzz_zero_sdr.cpp $Z/hx_sdr.cpp -o $B/fuzz_zero_sdr
# Hoptics Radio (MeshCore on the Zero's cap): its companion link, simulation packets and file paths
FETCH_ONLY=1 bash $Z/radio/build.sh > /dev/null
RDEP=$Z/build-deps
clang++ $F -std=gnu++17 -DHR_SIM=1 -DHOPTICS_LINUX=1 -I$Z/radio/shim -I$Z/radio -isystem $RDEP/meshcore-linux/src \
  -isystem $RDEP/CayenneLPP/src -include $Z/radio/hr_fs.h fuzz_zero_radio.cpp $Z/radio/hr_fs.cpp $Z/radio/hr_tcp.cpp \
  $Z/radio/hr_sim.cpp $Z/radio/hr_board.cpp -o $B/fuzz_zero_radio
export HZ_FUZZ_DIR=$B/zero-data
mkdir -p $HZ_FUZZ_DIR
for t in fuzz_parse fuzz_nmea fuzz_feed fuzz_sitecheck fuzz_city fuzz_chasqui fuzz_zero_link fuzz_zero_mt fuzz_zero_text fuzz_zero_sdr fuzz_zero_radio; do
  mkdir -p $B/corpus_$t
  echo "== $t ($T s)"
  (cd $B && ./$t -max_total_time=$T -max_len=4096 -print_final_stats=1 corpus_$t 2>&1 | tail -6) || { echo "FAIL $t"; exit 1; }
done
echo PASS
