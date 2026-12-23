#!/bin/bash
# Test bez okna: każdy gotowy program ma wysłać >200 klatek i dźwięk, bez dumpu konsoli.
cd "$(dirname "$0")/.." && make -s -C emu || exit 1
T="$(mktemp -d)"; rc=0
for p in xmas neonraid sparksome; do
    mkdir "$T/$p"
    U7_NOSDL=1 U7_OUT="$T/$p" U7_FRAME_EVERY=0 emu/u7emu "demo/prebuilt/$p.img" 800000000 > /dev/null 2> "$T/$p/emu.log" &
done; wait
for p in xmas neonraid sparksome; do
    n=$(sed -n 's/^klatek LCD: //p' "$T/$p/emu.log"); a=$(sed -n 's/.*niezerowych=\([0-9]*\).*/\1/p' "$T/$p/emu.log")
    if [ "${n:-0}" -gt 200 ] && [ "${a:-0}" -gt 1000 ]; then echo "OK $p: klatek $n"; else echo "BŁĄD $p: klatek ${n:-0}, próbek ${a:-0}"; rc=1; fi
done
echo "logi: $T"; exit $rc
