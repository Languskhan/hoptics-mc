#!/bin/sh
# Keeps the home screen (the M5Stack launcher or Ground0) paused while Hoptics has the screen (MIT licence). Run as
# root by hoptics-zero.service when Hoptics starts. A home screen that starts after Hoptics, or comes back after a
# crash, would otherwise draw over Hoptics and fight it for the screen: every few seconds anything of it that isn't
# paused is paused again. The loop lives in Hoptics' own service, so it ends when Hoptics stops, before the home
# screen is woken.
PATH=/usr/sbin:/usr/bin:/sbin:/bin
(
  while :; do
    pkill -STOP -f M5CardputerZero
    sleep 3
  done
) </dev/null >/dev/null 2>&1 &
exit 0
