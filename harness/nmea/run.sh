#!/bin/bash
# The check in front of the GPS reader (hoptics/hal/hx_nmea.h) on a PC, under ASan/UBSan. Run from anywhere.
set -e
cd "$(dirname "$0")"
diff -q --strip-trailing-cr ../../hoptics/hal/hx_nmea.h ../../m7/src/hx_nmea.h || { echo "FAIL: m7/src/hx_nmea.h must be a copy of hoptics/hal/hx_nmea.h"; exit 1; }
B=$(mktemp -d)
g++ -std=gnu++11 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -g -I../../hoptics/hal nmea_test.cpp -o $B/nmea_test
$B/nmea_test
