#!/bin/sh
# leak.sh CYCLES [APP...]: opens and closes apps again and again and prints the memory in use after every STEP cycles
T=$(cd "$(dirname "$0")" && pwd); WAVY=${WAVY:-/tmp/wavy}; D=$(mktemp -d); mkdir -p $D/.config; echo 1 > $D/.config/welcomed; cd $D || exit
n=${1:-60}; [ $# -gt 1 ] && shift && apps="$*"; mkfifo in; HOME=$D WAVY_HEADLESS=1280x800 WAVY_LIB=$T/../system/lib WAVY_SYS=$T/../system WAVY_BIN=$WAVY SHELL=/bin/sh "$WAVY" "$T/../system/desktop.wv" < in > log 2>&1 & p=$!
exec 3> in; echo "wait 500" >&3; i=0
while [ $i -lt $n ] && kill -0 $p 2>/dev/null; do
  for a in ${apps:-Files Notes Studio Terminal Calendar Photos Paint Calculator Clock 2048 Monitor Settings}; do
    printf 'key alt+space\ntype %s\nwait 40\nkey enter\nwait 220\nclick 600 400\nwait 30\nkey %s\nwait 160\n' "$a" "$([ $a = Terminal ] && echo ctrl+shift+w || echo ctrl+w)" >&3
  done
  i=$((i + 1)); [ $((i % ${STEP:-10})) = 0 ] && { echo "mark" >/dev/null; sleep 0.1; echo "$i $(awk '/VmRSS/{print $2}' /proc/$p/status) KB, $(ls /proc/$p/fd | wc -l) files, $(pgrep -P $p | wc -l) children"; }
done
echo quit >&3; exec 3>&-; wait $p; echo "ended with $?"; grep -m3 error log
