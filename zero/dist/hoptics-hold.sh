#!/bin/sh
# Keeps the home screen (the M5Stack launcher or Ground0) paused while Hoptics has the screen (MIT licence). Run as
# root by hoptics-zero.service when Hoptics starts. A home screen that starts after Hoptics, or comes back after a
# crash, would otherwise draw over Hoptics and fight it for the screen: every few seconds anything of it that isn't
# paused is paused again. The loop lives in Hoptics' own service, so it ends when Hoptics stops, before the home
# screen is woken.
PATH=/usr/sbin:/usr/bin:/sbin:/bin
(
  n=0
  while :; do
    pkill -STOP -f M5CardputerZero
    # every second while the boot settles (Hoptics redraws its screen over that time), every 3 after
    if [ "$n" -lt 30 ]; then n=$((n + 1)); sleep 1; else sleep 3; fi
  done
) </dev/null >/dev/null 2>&1 &
exit 0
