#!/bin/bash
# Draws the bare Heltec boards' Site check page (see oled_shots.cpp) into harness/shots/oled/. Needs the Adafruit GFX
# font table (BSD licence), fetched once into a temporary folder. Run from anywhere.
set -e
cd "$(dirname "$0")"
B=$(mktemp -d)
git clone -q --depth 1 https://github.com/adafruit/Adafruit-GFX-Library.git "$B/gfx"
g++ -std=gnu++11 -O1 -Wall -I../../hoptics/ui -I"$B/gfx/src" oled_shots.cpp ../../hoptics/ui/hx_sitecheck.cpp -o "$B/oled"
mkdir -p ../shots/oled
(cd ../shots/oled && "$B/oled")
ls ../shots/oled
