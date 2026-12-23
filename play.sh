#!/bin/bash
# Uruchamia własny program w emulatorze. Nie potrzebuje dumpu ani kompilatora C-SKY.
#   ./play.sh [xmas | neonraid | sparksome | ścieżka/do/programu.img]
# Po zbudowaniu dema (make -C demo/<nazwa>) używa świeżej wersji zamiast gotowej.
set -e
cd "$(dirname "$0")"
P="${1:-xmas}"
IMG="$P"
if [ ! -f "$IMG" ]; then IMG="demo/$P/build/$P.img"; fi
if [ ! -f "$IMG" ]; then IMG="demo/prebuilt/$P.img"; fi
[ -f "$IMG" ] || { echo "brak programu: $P" >&2; exit 1; }
OUT="${U7_OUT:-runs/play}"
mkdir -p "$OUT"
make -s -C emu
export U7_SETTINGS="${U7_SETTINGS:-runs/emulator-settings.conf}"
echo "$IMG"
U7_OUT="$OUT" U7_FRAME_EVERY="${U7_FRAME_EVERY:-0}" exec emu/u7emu "$IMG" ${U7_MAX:-} 2> "$OUT/emu.log"
