#!/bin/sh
# Hoptics Radio, run by systemd as root before the radio starts: releases the cap's three radio pins (BCM GPIO 22
# BUSY, 23 DIO1, 26 RESET) if an earlier program exported them through the old sysfs GPIO interface and left them
# claimed (MeshCoreRPI does this). Touches nothing else: only these three pins, only if exported.
for chip in /sys/class/gpio/gpiochip*; do
  [ -r "$chip/label" ] && [ -r "$chip/base" ] || continue
  case "$(cat "$chip/label")" in *bcm2835*|*bcm2711*|*pinctrl-bcm*) ;; *) continue ;; esac
  base=$(cat "$chip/base")
  case "$base" in ''|*[!0-9]*) continue ;; esac
  for off in 22 23 26; do
    n=$((base + off))
    [ -e "/sys/class/gpio/gpio$n" ] && echo "$n" > /sys/class/gpio/unexport && echo "released GPIO$off (left exported by another program)"
  done
done
exit 0
