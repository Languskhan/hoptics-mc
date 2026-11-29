#!/bin/bash
# The site check ("do I need a filter?") on a PC, under ASan/UBSan: each verdict from made-up readings, and readings
# no radio should give (out-of-range counts, NaN frequencies, tiny buffers). Run from anywhere.
set -e
cd "$(dirname "$0")"
B=$(mktemp -d)
g++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -g -I../../hoptics/ui sitecheck_test.cpp ../../hoptics/ui/hx_sitecheck.cpp -o $B/sitecheck_test
$B/sitecheck_test
