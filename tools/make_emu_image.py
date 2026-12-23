#!/usr/bin/env python3
"""Skleja obraz dla emulatora: sdk/boot.S pod 0x38000000 + program. Bez kodu konsoli."""
import argparse
from pathlib import Path

BASE = 0x38000000
ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument("--boot", type=Path, required=True)
ap.add_argument("--guest", type=Path, required=True)
ap.add_argument("--guest-base", type=lambda v: int(v, 0), required=True)
ap.add_argument("--out", type=Path, required=True)
o = ap.parse_args()
boot, guest = o.boot.read_bytes(), o.guest.read_bytes()
gap = o.guest_base - BASE - len(boot)
if gap < 0:
    raise SystemExit("boot nachodzi na program")
o.out.write_bytes(boot + bytes(gap) + guest)
print(f"{o.out}: {o.out.stat().st_size} B, bez kodu konsoli")
