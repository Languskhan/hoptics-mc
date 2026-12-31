#!/usr/bin/env bash
# Hostile-input tests for the link parsers, with AddressSanitizer and UBSan.
set -euo pipefail
Z="$(cd "$(dirname "$0")/.." && pwd)"
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I"$Z" -I"$Z/../hoptics/ui" \
  "$Z/test/parse_test.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" -o /tmp/hz_parse_test
# the Manage screen's remote admin through the companion: good, wrong and hostile answers
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I"$Z" -I"$Z/../hoptics/ui" \
  "$Z/test/remote_test.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" -o /tmp/hz_remote_test
/tmp/hz_remote_test
/tmp/hz_parse_test
# who the phone-app relay lets in, and what it takes from them
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I"$Z" -I"$Z/../hoptics/ui" \
  "$Z/test/appgate_test.cpp" "$Z/hx_link.cpp" -o /tmp/hz_appgate_test
/tmp/hz_appgate_test
# the links when a radio is pulled out, or isn't there; Reach's packet ids, routes, traces and a server's answers
F="-std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I$Z -I$Z/../hoptics/ui"
M="$Z/hx_link.cpp $Z/hx_gps.cpp $Z/hx_mt.cpp $Z/zero_model.cpp $Z/zero_text.cpp"
g++ $F "$Z/test/link_test.cpp" $M -o /tmp/hz_link_test
/tmp/hz_link_test
for f in keypair sign; do gcc -c -w "$Z/build-deps/meshcore-linux/lib/ed25519/$f.c" -o "/tmp/hz_ed_$f.o"; done
g++ $F "$Z/test/reach_test.cpp" "$Z/zero_reach.cpp" "$Z/zero_child.cpp" $M "$Z/build-host/libed25519.a" /tmp/hz_ed_keypair.o /tmp/hz_ed_sign.o -o /tmp/hz_reach_test
/tmp/hz_reach_test
python3 "$Z/test/reach_py_test.py"
# your own wallpaper: PNG files of any kind
g++ $F "$Z/test/picture_test.cpp" "$Z/zero_picture.cpp" -o /tmp/hz_picture_test
python3 "$Z/test/picture_test.py" /tmp/hz_picture_test
# the themes' TV pictures, colours and help text
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -DLV_CONF_INCLUDE_SIMPLE -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -I"$Z" -I"$Z/../hoptics/ui" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" \
  "$Z/test/theme_test.cpp" "$Z/zero_theme.cpp" "$Z/zero_picture.cpp" "$Z"/build-host/obj/zero_tvart.o "$Z"/build-host/obj/font_*.o "$Z/build-host/liblvgl.a" -lm -pthread -o /tmp/hz_theme_test
/tmp/hz_theme_test
# favourites, and joining and leaving channels, against a stand-in radio that obeys, refuses or stays silent
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I"$Z" -I"$Z/../hoptics/ui" \
  "$Z/test/channel_test.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" -o /tmp/hz_channel_test
/tmp/hz_channel_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -I"$Z" -I"$Z/../hoptics/ui" "$Z/test/mt_model_test.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" -o /tmp/hz_mt_test
/tmp/hz_mt_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_INCLUDE_SIMPLE -DLV_USE_QRCODE=1 -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -I"$Z" -I"$Z/../hoptics/ui" -I"$Z/../hoptics/ui/map" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/dash_test.cpp" "$Z/zero_dash.cpp" "$Z/zero_dash_pages.cpp" "$Z/zero_dash_insights.cpp" "$Z/zero_dash_packets.cpp" "$Z/zero_dash_team.cpp" "$Z/zero_dash_reach.cpp" "$Z/zero_dash_nodemap.cpp" "$Z/zero_nodemap.cpp" "$Z/zero_child.cpp" "$Z/zero_reach.cpp" "$Z/zero_reachmap.cpp" "$Z/zero_text.cpp" "$Z/zero_mappane.cpp" "$Z/zero_teammap.cpp" "$Z/zero_insights.cpp" "$Z/zero_ins_flow.cpp" "$Z/zero_ins_heat.cpp" "$Z/zero_ins_quality.cpp" "$Z/zero_ins_radar.cpp" "$Z/zero_ins_traffic.cpp" "$Z/zero_ins_mix.cpp" "$Z/zero_wf.cpp" "$Z/zero_theme.cpp" "$Z/zero_picture.cpp" "$Z"/build-host/obj/zero_tvart.o "$Z"/build-host/obj/hx_themeart.o "$Z/hx_sdr.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" "$Z"/build-host/obj/hx_ui.o "$Z"/build-host/obj/hx_tiles.o "$Z"/build-host/obj/hx_sitecheck.o "$Z"/build-host/obj/hx_themeart.o "$Z"/build-host/obj/hx_chasqui.o "$Z"/build-host/obj/hx_boot.o "$Z"/build-host/obj/font_*.o "$Z/build-host/liblvgl.a" "$Z/build-host/libpngdec.a" "$Z/build-host/libed25519.a" /tmp/hz_ed_keypair.o /tmp/hz_ed_sign.o -lm -pthread -o /tmp/hz_dash_test
/tmp/hz_dash_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_INCLUDE_SIMPLE -DLV_USE_QRCODE=1 -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -I"$Z" -I"$Z/../hoptics/ui" -I"$Z/../hoptics/ui/map" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/team_test.cpp" "$Z/zero_team.cpp" "$Z/zero_page.cpp" "$Z/../hoptics/ui/hx_chasqui.cpp" "$Z/zero_dash.cpp" "$Z/zero_dash_pages.cpp" "$Z/zero_dash_insights.cpp" "$Z/zero_dash_packets.cpp" "$Z/zero_dash_team.cpp" "$Z/zero_dash_reach.cpp" "$Z/zero_dash_nodemap.cpp" "$Z/zero_nodemap.cpp" "$Z/zero_child.cpp" "$Z/zero_reach.cpp" "$Z/zero_reachmap.cpp" "$Z/zero_reachpage.cpp" "$Z/zero_text.cpp" "$Z/zero_mappane.cpp" "$Z/zero_teammap.cpp" "$Z/zero_insights.cpp" "$Z/zero_ins_flow.cpp" "$Z/zero_ins_heat.cpp" "$Z/zero_ins_quality.cpp" "$Z/zero_ins_radar.cpp" "$Z/zero_ins_traffic.cpp" "$Z/zero_ins_mix.cpp" "$Z/zero_wf.cpp" "$Z/zero_theme.cpp" "$Z/zero_picture.cpp" "$Z"/build-host/obj/zero_tvart.o "$Z"/build-host/obj/hx_themeart.o "$Z/hx_sdr.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" "$Z"/build-host/obj/hx_ui.o "$Z"/build-host/obj/hx_tiles.o "$Z"/build-host/obj/hx_sitecheck.o "$Z"/build-host/obj/hx_themeart.o "$Z"/build-host/obj/hx_boot.o "$Z"/build-host/obj/font_*.o "$Z/build-host/liblvgl.a" "$Z/build-host/libpngdec.a" "$Z/build-host/libed25519.a" -lm -pthread -o /tmp/hz_team_test
/tmp/hz_team_test
# the TV with a keyboard and a mouse: menus, markers taken away, messages typed and sent, at each layout size
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_INCLUDE_SIMPLE -DLV_USE_QRCODE=1 -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -I"$Z" -I"$Z/../hoptics/ui" -I"$Z/../hoptics/ui/map" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/tv_input_test.cpp" "$Z/zero_team.cpp" "$Z/zero_page.cpp" "$Z/../hoptics/ui/hx_chasqui.cpp" "$Z/zero_dash.cpp" "$Z/zero_dash_pages.cpp" "$Z/zero_dash_insights.cpp" "$Z/zero_dash_packets.cpp" "$Z/zero_dash_team.cpp" "$Z/zero_dash_reach.cpp" "$Z/zero_dash_nodemap.cpp" "$Z/zero_nodemap.cpp" "$Z/zero_child.cpp" "$Z/zero_reach.cpp" "$Z/zero_reachmap.cpp" "$Z/zero_reachpage.cpp" "$Z/zero_text.cpp" "$Z/zero_mappane.cpp" "$Z/zero_teammap.cpp" "$Z/zero_insights.cpp" "$Z/zero_ins_flow.cpp" "$Z/zero_ins_heat.cpp" "$Z/zero_ins_quality.cpp" "$Z/zero_ins_radar.cpp" "$Z/zero_ins_traffic.cpp" "$Z/zero_ins_mix.cpp" "$Z/zero_wf.cpp" "$Z/zero_theme.cpp" "$Z/zero_picture.cpp" "$Z"/build-host/obj/zero_tvart.o "$Z"/build-host/obj/hx_themeart.o "$Z/hx_sdr.cpp" "$Z/hx_link.cpp" "$Z/hx_gps.cpp" "$Z/hx_mt.cpp" "$Z/zero_model.cpp" "$Z"/build-host/obj/hx_ui.o "$Z"/build-host/obj/hx_tiles.o "$Z"/build-host/obj/hx_sitecheck.o "$Z"/build-host/obj/hx_themeart.o "$Z"/build-host/obj/hx_boot.o "$Z"/build-host/obj/font_*.o "$Z/build-host/liblvgl.a" "$Z/build-host/libpngdec.a" "$Z/build-host/libed25519.a" -lm -pthread -o /tmp/hz_tv_input_test
for s in "1920 1080" "1280 720" "960 540"; do /tmp/hz_tv_input_test $s; done
# the Insights charts: hostile data (empty, huge, out of range, broken names) drawn without a fault
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_INCLUDE_SIMPLE -DLV_USE_QRCODE=1 -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -I"$Z" -I"$Z/../hoptics/ui" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/ins_flow_test.cpp" "$Z/zero_ins_flow.cpp" "$Z/zero_insights.cpp" "$Z"/build-host/obj/font_*.o "$Z/build-host/liblvgl.a" -lm -pthread -o /tmp/hz_ins_flow_test
/tmp/hz_ins_flow_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_INCLUDE_SIMPLE -DLV_USE_QRCODE=1 -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -I"$Z" -I"$Z/../hoptics/ui" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/ins_heat_test.cpp" "$Z/zero_ins_heat.cpp" "$Z/zero_insights.cpp" "$Z"/build-host/obj/font_*.o "$Z/build-host/liblvgl.a" -lm -pthread -o /tmp/hz_ins_heat_test
/tmp/hz_ins_heat_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_INCLUDE_SIMPLE -DLV_USE_QRCODE=1 -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -I"$Z" -I"$Z/../hoptics/ui" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/ins_quality_test.cpp" "$Z/zero_ins_quality.cpp" "$Z/zero_insights.cpp" "$Z"/build-host/obj/font_*.o "$Z/build-host/liblvgl.a" -lm -pthread -o /tmp/hz_ins_quality_test
/tmp/hz_ins_quality_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_INCLUDE_SIMPLE -DLV_USE_QRCODE=1 -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -I"$Z" -I"$Z/../hoptics/ui" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/ins_radar_test.cpp" "$Z/zero_ins_radar.cpp" "$Z/zero_insights.cpp" "$Z"/build-host/obj/font_*.o "$Z/build-host/liblvgl.a" -lm -pthread -o /tmp/hz_ins_radar_test
/tmp/hz_ins_radar_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_INCLUDE_SIMPLE -DLV_USE_QRCODE=1 -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -I"$Z" -I"$Z/../hoptics/ui" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/ins_traffic_test.cpp" "$Z/zero_ins_traffic.cpp" "$Z/zero_insights.cpp" "$Z"/build-host/obj/font_*.o "$Z/build-host/liblvgl.a" -lm -pthread -o /tmp/hz_ins_traffic_test
/tmp/hz_ins_traffic_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_INCLUDE_SIMPLE -DLV_USE_QRCODE=1 -DLV_FONT_MONTSERRAT_18=1 -DLV_FONT_MONTSERRAT_24=1 -DLV_FONT_MONTSERRAT_32=1 -DLV_FONT_MONTSERRAT_40=1 -I"$Z" -I"$Z/../hoptics/ui" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/ins_mix_test.cpp" "$Z/zero_ins_mix.cpp" "$Z/zero_insights.cpp" "$Z"/build-host/obj/font_*.o "$Z/build-host/liblvgl.a" -lm -pthread -o /tmp/hz_ins_mix_test
/tmp/hz_ins_mix_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_INCLUDE_SIMPLE -I"$Z" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/ins_name_test.cpp" "$Z/zero_insights.cpp" "$Z/build-host/liblvgl.a" -lm -pthread -o /tmp/hz_ins_name_test
/tmp/hz_ins_name_test

g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I"$Z" -I"$Z/../hoptics/ui" "$Z/test/tools_test.cpp" "$Z/zero_text.cpp" "$Z/hx_link.cpp" -o /tmp/hz_tools_test
/tmp/hz_tools_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I"$Z" "$Z/test/sdr_test.cpp" "$Z/hx_sdr.cpp" -o /tmp/hz_sdr_test
/tmp/hz_sdr_test
# the framebuffer copy: the fast path matches the per-pixel one
g++ -std=c++17 -O2 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -DLV_CONF_INCLUDE_SIMPLE -I"$Z" -I"$Z/../hoptics/config" -I"$Z/build-deps/lvgl" "$Z/test/fb_test.cpp" -o /tmp/hz_fb_test
/tmp/hz_fb_test
# the start-up splash's pictures, and the firmware's splash file
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -I"$Z" "$Z/test/splash_test.cpp" "$Z/zero_splash.cpp" -o /tmp/hz_splash_test
/tmp/hz_splash_test
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra -I"$Z" "$Z/test/splash_pick_test.cpp" "$Z/zero_splash_pick.cpp" -o /tmp/hz_splash_pick_test
/tmp/hz_splash_pick_test
# ESC held closes Hoptics
g++ $F "$Z/test/hold_test.cpp" -o /tmp/hz_hold_test
/tmp/hz_hold_test
# the TV switch's root helper, against a stand-in systemctl (no root needed)
bash "$Z/test/tv_test.sh"
sh "$Z/test/tick_lint.sh"
