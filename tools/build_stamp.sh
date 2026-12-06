#!/usr/bin/env bash
# Prints the build stamp for "Check for updates" (MIT licence): the time (Unix seconds) of the newest commit on this
# branch's main line that changed the firmware's own sources. A rebuild of the same sources (a push that only touched
# the Cardputer Zero, the docs or the tests) gets the same stamp, so a node running it is told it is up to date
# instead of being offered the same firmware again. Needs the history (actions/checkout with fetch-depth: 0).
set -euo pipefail
cd "$(dirname "$0")/.."
s=$(git log -1 --first-parent --format=%ct -- hoptics patches m7 assets MESHCORE_PIN platformio.local.ini \
    tools/make_web.py tools/png_to_lvgl.py tools/make_roots.py tools/tx_cap.py 2>/dev/null || true)
[[ "$s" =~ ^[0-9]{9,11}$ ]] || { echo "build_stamp: no history (check out with fetch-depth: 0)" >&2; exit 1; }
echo "$s"
