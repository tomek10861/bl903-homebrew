#!/usr/bin/env python3
"""Tabela sinusa (1024 kroki, amplituda 256) dla NEON RAID. Użycie: mksin.py <wyjście.h>"""
import math
import sys
vals = [int(round(256 * math.sin(2 * math.pi * i / 1024))) for i in range(1024)]
out = ['/* Wygenerowane przez mksin.py — nie edytować ręcznie. */', '#define SIN_N 1024',
       'static const short sintab[SIN_N] = {']
out += [','.join(map(str, vals[k:k + 32])) + ',' for k in range(0, 1024, 32)]
out.append('};')
open(sys.argv[1], 'w').write('\n'.join(out) + '\n')
