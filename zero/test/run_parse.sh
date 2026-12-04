#!/usr/bin/env bash
# Hostile-input tests for the link parsers, with AddressSanitizer and UBSan.
set -euo pipefail
Z="$(cd "$(dirname "$0")/.." && pwd)"
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I"$Z" -I"$Z/../hoptics/ui" \
  "$Z/test/parse_test.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" -o /tmp/hz_parse_test
/tmp/hz_parse_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -I"$Z" -I"$Z/../hoptics/ui" "$Z/test/mt_model_test.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" -o /tmp/hz_mt_test && /tmp/hz_mt_test
