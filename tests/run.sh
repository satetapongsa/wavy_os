#!/bin/sh
# Runs every language test and compares its output with the "// expect:" comments.
cd "$(dirname "$0")" || exit 1
WAVY=${WAVY:-/tmp/wavy}; fail=0
for t in lang/*.wv; do
  grep -o '// expect: .*' "$t" | sed 's,^// expect: ,,' > /tmp/want
  "$WAVY" "$t" > /tmp/got 2>&1
  if diff /tmp/want /tmp/got > /tmp/diff; then echo "ok   $t"; else echo "FAIL $t"; grep "^+" /tmp/diff | tail -3; head -20 /tmp/diff; fail=1; fi
done
# Programs that must be rejected, with the message they must give
check() { printf '%s' "$1" > /tmp/bad.wv; "$WAVY" /tmp/bad.wv > /tmp/got 2>&1; if grep -q -- "$2" /tmp/got; then echo "ok   rejects: $2"; else echo "FAIL expected '$2', got:"; head -3 /tmp/got; fail=1; fi; }
check 'print(abc)' 'undefined name'
check 'let x = ' 'unexpected token'
check 'let s = "abc' 'unterminated string'
check 'fn f( { }' 'expected parameter name'
check 'print("{1 2}")' 'expected } in string'
check 'break' 'outside a loop'
check '1 + "a" - 2' 'needs two numbers'
check 'fn f(a) { }
f()' 'expects 1 arguments, got 0'
check 'let a = 1 let b = 2' 'expected a new line'
check 'let x = {a: 1}
x.b.c' 'cannot read'
check 'if true { ' 'at end of file'
# Output that nobody asked for, from a running or an ended program, must not keep the event loop awake
cat > /tmp/idle.wv <<'END'
screen.open()
let ended = sys.spawn(["echo", "one"]), running = sys.spawn(["sh", "-c", "echo two; sleep 1"]), began = time.now(), turns = 0
while time.now() - began < 600 { screen.poll(100)
  turns += 1 }
print(turns < 30 ? "rested" : "woke {turns} times", ended.read().trim(), ended.done(), running.read().trim(), running.done())
END
sleep 2 | WAVY_HEADLESS=300x200 "$WAVY" /tmp/idle.wv > /tmp/got 2>&1
if grep -q '^rested one true two false' /tmp/got; then echo "ok   event loop rests"; else echo "FAIL event loop rests"; head -3 /tmp/got; fail=1; fi
# Every example in the language guide must run
for g in ../docs/*.md; do
  awk '/^```wavy/{n++; f="/tmp/guide" n ".wv"; printf "" > f; on=1; next} /^```/{on=0} on{print > f}' "$g"
  for f in /tmp/guide[0-9]*.wv; do if "$WAVY" "$f" > /tmp/got 2>&1; then echo "ok   guide $(basename "$f")"; else echo "FAIL guide $(basename "$f")"; tail -3 /tmp/got; fail=1; fi; rm -f "$f"; done
done
exit $fail
