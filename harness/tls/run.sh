#!/bin/bash
# The kits' HTTPS server on a PC (ASan/UBSan): hx_tls.cpp with ESP-IDF's web server and mbedTLS, both fetched at the
# versions the boards use, and test.py playing browsers that stall. Run from anywhere. TLS_SRC: where to keep the sources
set -e
cd "$(dirname "$0")"
IDF=v4.4.7 MBED=v2.28.7
D=${TLS_SRC:-${TMPDIR:-/tmp}/hoptics-tls-src}
mkdir -p "$D/idf"
for f in nghttp/port/http_parser.c nghttp/port/include/http_parser.h esp_http_server/include/esp_http_server.h \
         esp_http_server/src/{httpd_uri.c,httpd_ws.c,httpd_main.c,httpd_sess.c,httpd_parse.c,httpd_txrx.c,esp_httpd_priv.h} \
         esp_http_server/src/util/ctrl_sock.{c,h} esp_http_server/src/port/esp32/osal.h; do
  [ -s "$D/idf/$(basename $f)" ] || curl -fsSL --retry 5 --retry-all-errors -o "$D/idf/$(basename $f)" "https://raw.githubusercontent.com/espressif/esp-idf/$IDF/components/$f"
done
if [ ! -s "$D/mbedtls/library/libmbedtls.a" ]; then
  rm -rf "$D/mbedtls"; git -c advice.detachedHead=false clone -q --depth 1 -b $MBED https://github.com/Mbed-TLS/mbedtls.git "$D/mbedtls"
  make -s -C "$D/mbedtls" -j"$(nproc)" lib CFLAGS="-O2" > "$D/mbedtls.log" 2>&1 || { tail -20 "$D/mbedtls.log"; exit 1; }
fi
B=$(mktemp -d); N=../../hoptics
S="-fsanitize=address,undefined -fno-sanitize-recover=all -g -O1"
I="-Istubs -I$D/idf -I$D/mbedtls/include -I$N/net -I$N/hal"
for f in "$D"/idf/*.c; do gcc -std=gnu11 -w -D_GNU_SOURCE $S $I -c "$f" -o "$B/$(basename $f .c).o"; done
g++ -std=gnu++17 -Wall -Wno-missing-field-initializers -Wno-stringop-overflow $S -DARDUINO_ARCH_ESP32 $I ${TLS_CPP:-$N/net/hx_tls.cpp} main.cpp "$B"/*.o \
  "$D"/mbedtls/library/libmbed{tls,x509,crypto}.a -pthread -o "$B/server"
P=$((20000 + RANDOM % 20000))
"$B/server" $P > "$B/server.log" 2>&1 & S1=$!
trap 'kill $S1 2>/dev/null || true' EXIT
for i in $(seq 50); do grep -q READY "$B/server.log" && break; sleep 0.1; done
R=0; timeout 200 python3 test.py $P || R=$?
if grep -q "Sanitizer\|runtime error:" "$B/server.log" || ! kill -0 $S1 2>/dev/null; then cat "$B/server.log"; echo "FAIL the server broke"; exit 1; fi
[ $R = 0 ] && echo PASS || { tail -5 "$B/server.log"; exit 1; }
