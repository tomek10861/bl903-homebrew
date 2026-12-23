#!/usr/bin/env python3
"""Plik binarny -> tablica C. Użycie: bin2c.py <wejście> <nazwa> <wyjście.h>"""
import sys
data = open(sys.argv[1], 'rb').read()
name = sys.argv[2]
with open(sys.argv[3], 'w') as f:
    f.write(f'/* Wygenerowane przez bin2c.py z {sys.argv[1].split("/")[-1]}. */\n')
    f.write(f'#define {name.upper()}_LEN {len(data)}\n')
    f.write(f'static signed char {name}[{len(data)}] __attribute__((aligned(4))) = {{\n')
    for k in range(0, len(data), 24):
        f.write(','.join(str(b - 256 if b > 127 else b) for b in data[k:k + 24]) + ',\n')
    f.write('};\n')
