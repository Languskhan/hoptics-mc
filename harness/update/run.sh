#!/bin/bash
# Check for updates' update-list reader and address check on a PC, under ASan/UBSan. Run from anywhere.
set -e
cd "$(dirname "$0")"
B=$(mktemp -d)
g++ -std=gnu++11 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -g -I../../hoptics/net update_test.cpp ../../hoptics/net/hx_update.cpp -o $B/update_test
$B/update_test
