#!/bin/sh
# trace.sh SEED...: repeats random sessions of monkey.sh in the debugger and prints where they crash
T=$(cd "$(dirname "$0")" && pwd); WAVY=${WAVY:-/tmp/wavy}
for i in "$@"; do (
  cd /tmp/monkey/$i || exit; mkdir -p h2/.config; echo 1 > h2/.config/welcomed
  export HOME=$PWD/h2 WAVY_HEADLESS=1100x720 WAVY_LIB=$T/../system/lib WAVY_SYS=$T/../system WAVY_BIN=$WAVY SHELL=/bin/sh
  timeout ${LIMIT:-70} gdb -q -batch -ex "run $T/../system/desktop.wv < cmds > log2 2>&1" -ex "bt 9" "$WAVY" > trace 2>&1
  { echo "== seed $i"; grep -E '^#|SIG' trace | cut -c1-210; } > trace.txt
) & done; wait
for i in "$@"; do cat /tmp/monkey/$i/trace.txt; done
