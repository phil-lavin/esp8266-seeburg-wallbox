#!/bin/sh
# Host-side tests of the pulse decoder in src/main.cpp: sh tools/decode_check/run.sh
# Runs every scenario twice: as shipped (debug off), and with the debug reports on, which adds a
# comparison of the decoder's trace against the one the real board sent for each captured selection.
set -e
D=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d)
cp "$D/../../src/main.cpp" "$T/main.cpp"
c++ -std=c++17 -Wall -Wextra -I"$D/stub" "$T/main.cpp" "$D/sim.cpp" -o "$T/sim"
c++ -std=c++17 -Wall -Wextra -DDEBUG_PULSES=1 -I"$D/stub" "$T/main.cpp" "$D/sim.cpp" -o "$T/sim-debug"
fail=0
for build in sim sim-debug; do
    echo "== $build"
    for s in $("$T/$build" list); do
        "$T/$build" "$s" || fail=1
    done
done
[ $fail -eq 0 ] && echo "all scenarios pass in both builds" || { echo "SOME SCENARIOS FAILED"; exit 1; }
