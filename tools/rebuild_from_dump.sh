#!/bin/bash
# Odtwarza analysis/fs i analysis/code z dumpu (tylko odczyt dumpu).
set -e; cd "$(dirname "$0")/.."
SHA=(shasum -a 256); command -v shasum >/dev/null || SHA=(sha256sum)   # macOS / Linux
(cd dump && "${SHA[@]}" -c u7_1MHz.bin.sha256)
[ -f u7_work.bin ] || cp dump/u7_1MHz.bin u7_work.bin
python3 -I analysis/tools/fatdump.py u7_work.bin 0x65000 analysis/fs
python3 -I tools/extract_games.py analysis/fs analysis/code
