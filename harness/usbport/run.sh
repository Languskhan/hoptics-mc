#!/bin/bash
# The USB companion's port (hoptics/roles/companion/hx_usbport.cpp) on a PC, against a stand-in for the ESP32-S3's USB
# driver (Arduino.h here, after arduino-esp32 2.0.17's HWCDC): a computer only charging the board, an app reading, an
# app closed with the cable in, a pulled cable, half frames. Under ASan/UBSan. Run from anywhere.
set -e
cd "$(dirname "$0")"
B=$(mktemp -d)
g++ -std=gnu++17 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g -DESP32 -DHOPTICS_USB_COMPANION \
  -I. -I../../hoptics/net -I../../hoptics/roles/companion usbport_test.cpp ../../hoptics/roles/companion/hx_usbport.cpp -o $B/usbport_test
$B/usbport_test
