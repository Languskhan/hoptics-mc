#!/usr/bin/env bash
# Hoptics Radio's unit tests, with AddressSanitizer and UBSan.
set -euo pipefail
RD="$(cd "$(dirname "$0")/.." && pwd)"; D="$(dirname "$RD")/build-deps"
FETCH_ONLY=1 bash "$RD/build.sh" > /dev/null
g++ -std=gnu++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -DHR_SIM=1 -DHOPTICS_LINUX=1 \
  -I"$RD/shim" -I"$RD" -isystem "$D/meshcore-linux/src" -isystem "$D/CayenneLPP/src" -include "$RD/hr_fs.h" \
  "$RD/test/unit_test.cpp" "$RD/hr_fs.cpp" "$RD/hr_tcp.cpp" "$RD/hr_sim.cpp" "$RD/hr_board.cpp" -o /tmp/hr_unit_test
/tmp/hr_unit_test
