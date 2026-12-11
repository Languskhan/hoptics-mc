#!/usr/bin/env bash
# Hostile-input tests for the link parsers, with AddressSanitizer and UBSan.
set -euo pipefail
Z="$(cd "$(dirname "$0")/.." && pwd)"
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I"$Z" -I"$Z/../hoptics/ui" \
  "$Z/test/parse_test.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" -o /tmp/hz_parse_test
/tmp/hz_parse_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -I"$Z" -I"$Z/../hoptics/ui" "$Z/test/mt_model_test.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" -o /tmp/hz_mt_test
/tmp/hz_mt_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_INCLUDE_SIMPLE -DLV_USE_QRCODE=1 -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -I"$Z" -I"$Z/../hoptics/ui" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/dash_test.cpp" "$Z/zero_dash.cpp" "$Z/zero_dash_pages.cpp" "$Z/zero_wf.cpp" "$Z/hx_sdr.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" "$Z"/build-host/obj/font_*.o "$Z/build-host/liblvgl.a" -lm -pthread -o /tmp/hz_dash_test
/tmp/hz_dash_test

g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I"$Z" -I"$Z/../hoptics/ui" "$Z/test/tools_test.cpp" "$Z/zero_text.cpp" "$Z/hx_link.cpp" -o /tmp/hz_tools_test
/tmp/hz_tools_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I"$Z" "$Z/test/sdr_test.cpp" "$Z/hx_sdr.cpp" -o /tmp/hz_sdr_test
/tmp/hz_sdr_test
# the framebuffer copy: the fast path matches the per-pixel one
g++ -std=c++17 -O2 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -DLV_CONF_INCLUDE_SIMPLE -I"$Z" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/fb_test.cpp" -o /tmp/hz_fb_test
/tmp/hz_fb_test
# the TV switch's root helper, against a stand-in systemctl (no root needed)
bash "$Z/test/tv_test.sh"
