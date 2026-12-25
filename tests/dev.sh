#!/bin/sh
# Runs the runtime against the source tree instead of an installed system.
export WAVY_LIB=/w/system/lib WAVY_SYS=/w/system HOME=${HOME_DIR:-/tmp/home}
mkdir -p "$HOME"
exec /tmp/wavy "$@"
