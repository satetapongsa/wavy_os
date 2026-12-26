#!/bin/sh
# monkey.sh FIRST_SEED LAST_SEED COUNT: runs random sessions in parallel and reports crashes, errors and stuck runs.
T=$(dirname "$0"); WAVY=${WAVY:-/tmp/wavy}
one() {
  d=/tmp/monkey/$1; mkdir -p $d/home/.config; echo 1 > $d/home/.config/welcomed; cd $d || exit
  set -- $1 $2 $(($1 % 5)); case $3 in 0) s=0;; 1) s=100;; 2) s=125;; 3) s=200;; 4) s=67;; esac; echo "{\"scale\":$s}" > home/.config/wavy.json   # every size of the interface gets its share
  python3 "$T/monkey.py" $1 $2 > cmds
  HOME=$d/home WAVY_HEADLESS=1100x720 WAVY_LIB=$T/../system/lib WAVY_SYS=$T/../system WAVY_BIN=$WAVY SHELL=/bin/sh timeout ${LIMIT:-110} "$WAVY" "$T/../system/desktop.wv" < cmds > log 2>&1; rc=$?
  if [ $rc = 0 ] && ! grep -qE 'app error|desktop error|ERROR|runtime error|ผิดพลาด' log; then echo "seed $1: ok"; else echo "seed $1: rc=$rc $(grep -m1 -E 'app error|desktop error|ERROR|runtime error|ผิดพลาด' log)"; fi
}
case "$T" in /*) ;; *) T=$PWD/$T ;; esac
i=$1; while [ $i -le $2 ]; do one $i $3 & i=$((i + 1)); done; wait
