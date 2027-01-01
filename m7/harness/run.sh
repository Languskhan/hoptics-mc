#!/bin/sh
# Host tests for the M7 parsers (forward filters, mesh link), with ASan/UBSan
set -e
cd "$(dirname "$0")"
${CXX:-g++} -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover -I../src pure_test.cpp -o /tmp/hx_m7_pure_test
/tmp/hx_m7_pure_test
# the dashboard page's Chasqui lines against hoptics/ui/chq_fmt.h
node chq_page_test.js
# the team on the Live map
node team_map_test.js
# the message menu
node msg_page_test.js
# the mesh link with the page and the mesh loop pulling at it at once (the real HopticsLink.cpp, stand-in libraries)
${CXX:-g++} -std=c++17 -O1 -g -DHOPTICS_M7 -fsanitize=address,undefined -fno-sanitize-recover -Ilink/stub -I../src \
  link/link_test.cpp ../src/HopticsLink.cpp -pthread -o /tmp/hx_m7_link_test
/tmp/hx_m7_link_test
