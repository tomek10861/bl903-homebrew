#!/bin/bash
# Buduje obraz pamięci dla konsoli z Twojego dumpu: demo w miejscu ADVENTURE BUNNY (001)
# i NEON RAID w miejscu BIG EATER (003). Wynik zawiera oryginalny firmware: nie publikuj go.
#   tools/build_dump.sh [xmas | sparksome]
set -e
cd "$(dirname "$0")/.."
case "${1:-xmas}" in
    xmas) D=xmas; NAME="SPARKSOME XMAS"; TH=(--thumb-bmp demo/xmas/assets/screenshot.bmp) ;;
    sparksome) D=sparksome; NAME="SPARKSOME DEMO"; TH=(--thumb-svg demo/sparksome/assets/sparksome_logo.svg) ;;
    *) echo "użycie: $0 [xmas | sparksome]" >&2; exit 1 ;;
esac
[ -d analysis/code ] || tools/rebuild_from_dump.sh
OUT="runs/$D"; mkdir -p "$OUT"
make -s -C "demo/$D" console
make -s -C demo/neonraid console
python3 -I tools/make_custom_dump.py --image "demo/$D/build/$D.bin" --game "ADVENTURE BUNNY" --name "$NAME" \
    --resource-from "BIG EATER" "${TH[@]}" --out "$OUT/step1.bin"
python3 -I tools/make_custom_dump.py --base "$OUT/step1.bin" --manifest "$OUT/step1.bin.sha256" \
    --image demo/neonraid/build/neonraid.bin --game "BIG EATER" --name "NEON RAID" \
    --thumb-bmp demo/neonraid/assets/screenshot.bmp --out "$OUT/u7_$D.bin"
rm -f "$OUT/step1.bin" "$OUT/step1.bin.sha256"
