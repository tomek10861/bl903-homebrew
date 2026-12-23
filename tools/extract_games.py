#!/usr/bin/env python3
"""GAMECODE/*.bin.dfxz (2-bajtowy nagłówek + XZ) -> analysis/code/*.bin. Użycie: extract_games.py <fs_dir> <out_dir>"""
import lzma
from pathlib import Path
import sys

src, out = map(Path, sys.argv[1:3])
out.mkdir(parents=True, exist_ok=True)
seen = set()
for file in sorted(src.rglob("*")):
    if file.suffix.casefold() != ".dfxz":
        continue
    raw = file.read_bytes()
    offset = raw.find(b"\xfd7zXZ\x00")
    if offset < 0:
        raise SystemExit(f"Brak strumienia XZ w {file.name}")
    decoder = lzma.LZMADecompressor(format=lzma.FORMAT_XZ, memlimit=64 * 1024 * 1024)
    data = decoder.decompress(raw[offset:], max_length=16 * 1024 * 1024 + 1)
    if not decoder.eof or not (4 <= len(data) <= 16 * 1024 * 1024):
        raise SystemExit(f"Niepoprawny rozmiar obrazu w {file.name}")
    target = out / file.stem
    if target.name.casefold() in seen:
        raise SystemExit(f"Powtórzona nazwa obrazu: {target.name}")
    seen.add(target.name.casefold())
    target.write_bytes(data)
    print(file.name, len(data))
