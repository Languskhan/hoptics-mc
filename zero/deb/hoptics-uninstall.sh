#!/bin/sh
# This Hoptics Zero came as a package: apt takes it off. The radio's identity and Hoptics' data are kept. MIT licence.
[ "$(id -u)" = 0 ] || { echo "run it with sudo: sudo hoptics-zero-uninstall"; exit 1; }
exec apt-get remove hoptics-zero
