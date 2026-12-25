#!/bin/sh
# Renders the pictures that ship with the system. Usage: wallpapers.sh PROGRAM OUT_DIR
set -e
mkdir -p "$2"; for q in sea:1 mountains:1 aurora:1 dunes:1 planet:3 silk:3 marbles:1 meadow:3; do
	s=${q%:*}; "$1" $s 2560 1440 "$2/$s.jpg" ${q#*:} 4; "$1" $s 480 270 "$2/$s-small.jpg" ${q#*:} 6; done
