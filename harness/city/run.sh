#!/bin/bash
# The city locator on a PC, under ASan/UBSan: made-up places and hostile files. With CITY_FILES=<folder of
# cities-*.bin> it also loads every real state file and checks a few known places. Run from anywhere.
set -e
cd "$(dirname "$0")"
B=$(mktemp -d)
g++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -g -I../../hoptics/ui city_test.cpp ../../hoptics/ui/hx_city.cpp -o $B/city_test
$B/city_test
