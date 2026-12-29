#!/bin/bash
# The live feed on a PC: its message parser, then its WebSocket client (the ESP32 code, on stand-in headers with
# real sockets) against server.py, a stand-in for CoreScope's /ws. Run from anywhere.
set -e
cd "$(dirname "$0")"
N=../../hoptics/net
H=../../hoptics/hal
B=$(mktemp -d)
g++ -std=gnu++11 -Wall -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -g -I$N -I$H parse_test.cpp $N/hx_feed.cpp -o $B/parse_test
$B/parse_test
g++ -std=gnu++11 -Wall -fsanitize=address,undefined -g -DARDUINO_ARCH_ESP32 -Istubs -I$N -I$H main.cpp stubs_impl.cpp $N/hx_feed.cpp -pthread -o $B/ws
for mode in ok moved refuse overflow huge secure downgrade; do
  url=ws://127.0.0.1:8765/ws
  case $mode in secure|downgrade) url=wss://127.0.0.1:8765/ws ;; esac
  timeout 30 python3 -u server.py $mode > $B/server.log 2>&1 &
  sleep 0.5
  timeout 20 $B/ws $url 3 > $B/client.log 2>&1 || true
  wait
  echo "== $mode"; cat $B/server.log $B/client.log
  if grep -q "ERROR: AddressSanitizer\|runtime error:" $B/client.log; then echo "FAIL $mode: sanitizer report"; exit 1; fi
  case $mode in
    ok|moved|secure) grep -q "PACKETS [1-9]" $B/client.log || { echo "FAIL $mode: no packets"; exit 1; } ;;
    overflow) grep -q "bad frame" $B/client.log || { echo "FAIL overflow: the bad frame wasn't refused"; exit 1; } ;;
    downgrade) ! grep -q FOLLOWED $B/server.log && grep -q "insecure address" $B/client.log ||
      { echo "FAIL downgrade: the move off TLS wasn't refused"; exit 1; } ;;
  esac
done
for mode in region region-chunked region-close region-moved region-none region-cut region-404 region-huge; do # only SMF's observers get through
  timeout 30 python3 -u server.py $mode > $B/server.log 2>&1 &
  sleep 0.5
  timeout 20 $B/ws ws://127.0.0.1:8765/ws 3 smf > $B/client.log 2>&1 || true
  wait
  echo "== $mode"; cat $B/server.log $B/client.log
  if grep -q "ERROR: AddressSanitizer\|runtime error:" $B/client.log; then echo "FAIL $mode: sanitizer report"; exit 1; fi
  if grep -q "Error\|OPENED" $B/server.log; then echo "FAIL $mode: the server saw a wrong request"; exit 1; fi
  if grep "^ITEM" $B/client.log | grep -qv "obs=a1b2"; then echo "FAIL $mode: another region got through"; exit 1; fi
  case $mode in
    region-none) grep -q "No observers in SMF" $B/client.log || { echo "FAIL $mode: no reason given"; exit 1; } ;;
    region-cut|region-huge) grep -q "observer list" $B/client.log || { echo "FAIL $mode: no reason given"; exit 1; } ;;
    region-404) grep -q "Server said: 404" $B/client.log || { echo "FAIL $mode: no reason given"; exit 1; } ;;
    *) grep -q "PACKETS 1$" $B/client.log && grep -q "OBSERVERS 2$" $B/client.log || { echo "FAIL $mode: SMF's packet didn't arrive"; exit 1; } ;;
  esac
done
g++ -std=gnu++11 -Wall -fsanitize=address,undefined -g -DARDUINO_ARCH_ESP32 -Istubs -I$N -I$H look_test.cpp stubs_impl.cpp $N/hx_feed.cpp -pthread -o $B/look
for mode in ok keep chunked keepchunk close cut cutchunk badchunk huge hugechunk 404 busy downgrade; do # Reach's lookups, with the feed on and off
  for feed in feed off; do
    url=ws://127.0.0.1:8765/ws; [ $mode = downgrade ] && url=wss://127.0.0.1:8765/ws
    timeout 30 python3 -u look_server.py $mode $feed > $B/server.log 2>&1 &
    sleep 0.4
    timeout 20 $B/look $url $feed > $B/client.log 2>&1 || true
    wait
    echo "== lookup $mode, feed $feed"; cat $B/server.log $B/client.log
    if grep -q "Sanitizer\|runtime error:" $B/client.log; then echo "FAIL lookup $mode: sanitizer report"; exit 1; fi
    if grep -q "Error" $B/server.log; then echo "FAIL lookup $mode: the server saw a wrong request"; exit 1; fi
    grep -q "ASKED 1 SECOND 0 SCREEN 1" $B/client.log && [ "$(grep -c "^BAD 0" $B/client.log)" = 4 ] && grep -q "SCREEN 1 len=16" $B/client.log ||
      { echo "FAIL lookup $mode: a bad path was taken, or the two didn't take turns"; exit 1; }
    case $mode in
      ok|keep|chunked|keepchunk|close) grep -q "PAGE 1 .*nul=1 .*sum=$(sed -n 's/^SUM \([0-9a-f]*\).*/\1/p' $B/server.log) " $B/client.log ;;
      404) grep -q "PAGE -1 .*'not found'" $B/client.log ;;
      busy) grep -q "PAGE -1 .*busy" $B/client.log ;;
      huge*) grep -q "PAGE -1 .*too large" $B/client.log ;;
      downgrade) grep -q "PAGE -1 .*insecure address" $B/client.log ;;
      *) grep -q "PAGE -1 .*cut off" $B/client.log ;;
    esac || { echo "FAIL lookup $mode, feed $feed"; exit 1; }
  done
done
for what in lock task ring msg; do # each allocation failing: the feed stays off and says why, with no server needed
  FEED_NOMEM=$what timeout 20 $B/ws ws://127.0.0.1:8765/ws 2 > $B/client.log 2>&1 || true
  echo "== no memory for $what"; cat $B/client.log
  if grep -q "ERROR: AddressSanitizer\|runtime error:" $B/client.log; then echo "FAIL no memory for $what: sanitizer report"; exit 1; fi
  if ! grep -q "STATE 4 err='Not enough memory for the feed'" $B/client.log; then echo "FAIL no memory for $what: no error shown"; exit 1; fi
done
echo "PASS"
