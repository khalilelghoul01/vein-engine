#!/bin/sh
# Builds the engine into a temporary folder and runs all tests side by side. One line per test.
# With ENGINE set, tests that program instead of building one.
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
export PATH="$HOME/.blood/bin:$PATH" BLOOD_CC="${BLOOD_CC:-/usr/bin/clang}" PYTHONDONTWRITEBYTECODE=1
if [ -z "$ENGINE" ]; then
    (cd "$here/.." && blood build engine -o "$tmp/engine") >"$tmp/build" 2>&1 || { cat "$tmp/build"; echo "FAIL  build"; exit 1; }
    ENGINE="$tmp/engine"
fi
export ENGINE
for t in crash_test two_at_once_test abuse_test; do
    (python3 "$here/$t.py" >"$tmp/$t.out" 2>"$tmp/$t.err"; echo $? >"$tmp/$t.exit") &
done
wait
failed=0
for t in crash_test two_at_once_test abuse_test; do
    cat "$tmp/$t.out"
    [ "$(cat "$tmp/$t.exit")" = 0 ] || { failed=1; cat "$tmp/$t.err"; }
done
exit $failed
