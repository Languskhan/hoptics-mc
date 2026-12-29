#!/bin/bash
# Hoptics Chasqui on a PC, under ASan/UBSan: the message format (the console's own tests, unchanged) and the runner's
# engine and the command post's. Also checks chq_fmt.h is still the console's file, byte for byte, when a hoptics-p4 checkout is given
# (P4=/path/to/hoptics-p4). Run from anywhere.
set -e
cd "$(dirname "$0")"
B=$(mktemp -d)
F="-std=gnu++17 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=all -g -I../../hoptics/ui"
g++ $F chq_test.cpp -o $B/chq_test
g++ $F engine_test.cpp ../../hoptics/ui/hx_chasqui.cpp -o $B/engine_test
g++ $F post_test.cpp ../../hoptics/ui/hx_chasqui.cpp -o $B/post_test
$B/chq_test
$B/engine_test
$B/post_test
# the radios run this on a 16 KB stack: no function may take more than 4 KB of it
g++ -std=gnu++17 -Os -fstack-usage -I../../hoptics/ui -c ../../hoptics/ui/hx_chasqui.cpp -o $B/chq.o
awk -F'\t' '$2 > 4096 { print "FAIL too much stack: " $1 " " $2; bad = 1 } END { exit bad }' $B/chq.su && echo "stack use: ok"
if [ -n "${P4:-}" ]; then
  cmp ../../hoptics/ui/chq_fmt.h "$P4/firmware/main/chq_fmt.h" && echo "chq_fmt.h: same as the console's"
fi
