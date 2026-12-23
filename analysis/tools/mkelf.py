#!/usr/bin/env python3
"""Opakowuje surowy blob w ELF32 LE (EM_CSKY=252, ABIv2) z jedną sekcją .text pod zadanym adresem."""
import struct, sys
src, dst, base = sys.argv[1], sys.argv[2], int(sys.argv[3], 0)
flags = 0x20000000 | int(sys.argv[4], 0) if len(sys.argv) > 4 else 0x20000009
code = open(src, "rb").read()
shstr = b"\0.text\0.shstrtab\0"
ehsz, phsz, shsz = 52, 32, 40
off_code = ehsz + phsz
off_shstr = off_code + len(code)
off_sh = (off_shstr + len(shstr) + 3) & ~3
eh = b"\x7fELF\x01\x01\x01" + b"\0" * 9 + struct.pack("<HHIIIIIHHHHHH",
     2, 252, 1, base, ehsz, off_sh, flags, ehsz, phsz, 1, shsz, 3, 2)
ph = struct.pack("<8I", 1, off_code, base, base, len(code), len(code), 7, 4)
sh = b"\0" * shsz
sh += struct.pack("<10I", 1, 1, 6, base, off_code, len(code), 0, 0, 2, 0)
sh += struct.pack("<10I", 7, 3, 0, 0, off_shstr, len(shstr), 0, 0, 1, 0)
out = eh + ph + code + shstr
out += b"\0" * (off_sh - len(out)) + sh
open(dst, "wb").write(out)
