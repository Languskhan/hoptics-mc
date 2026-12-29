#!/bin/bash
# The microSD card's retries on a PC, under ASan/UBSan. Run from anywhere.
set -e
cd "$(dirname "$0")"
B=$(mktemp -d)
g++ -std=gnu++17 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -g card_test.cpp -o $B/card_test
$B/card_test
