#!/bin/sh
# Host tests for the M7 parsers (forward filters, mesh link), with ASan/UBSan
set -e
cd "$(dirname "$0")"
${CXX:-g++} -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover -I../src pure_test.cpp -o /tmp/hx_m7_pure_test
/tmp/hx_m7_pure_test
# the dashboard page's Chasqui lines against hoptics/ui/chq_fmt.h
node chq_page_test.js
