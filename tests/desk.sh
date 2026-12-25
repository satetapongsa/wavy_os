#!/bin/sh
# Drives the desktop without a screen. Usage: desk.sh NAME < commands   (see platform.c, "scripted input")
export WAVY_LIB=/w/system/lib WAVY_SYS=/w/system WAVY_HEADLESS=${SIZE:-1440x900} HOME=/tmp/home-$1 WAVY_BIN=/tmp/wavy
mkdir -p "$HOME" /tmp/shots; cd /tmp/shots || exit 1
timeout 50 /tmp/wavy /w/system/desktop.wv
