#!/usr/bin/env python3
"""Skleja obraz „gospodarz + gość” dla programów SPARKSOME.

Gospodarz to oryginalny program gry (domyślnie code_BIG EATER.bin). Jego SDK
inicjalizuje sprzęt płytki, a jedno wywołanie funkcji wysyłania klatki
(bsr pod --call) zostaje przekierowane do hook_entry gościa (sdk/start.S).

Kontrole:
  * SHA-256 gospodarza (ten sam program, który przeanalizowano w śladzie MMIO),
  * pod --call jest 32-bitowe bsr do --send,
  * gość zaczyna się za końcem gospodarza i kończy przed --limit (obszar,
    którego gospodarz nie zapisuje przed przejęciem; zmierzone w emulatorze).

Użycie:
  make_host_image.py --host analysis/code/"code_BIG EATER.bin" --guest build/neonraid.raw \\
      --guest-base 0x3802d800 --hook 0x3802dc00 --out build/neonraid.bin
"""
import argparse
import hashlib
import struct
from pathlib import Path

BASE = 0x38000000


def bsr32(pc, target):
    off = target - pc
    if off % 2 or not -(1 << 26) <= off < (1 << 26):
        raise SystemExit(f"bsr poza zasięgiem: {pc:#x} -> {target:#x}")
    word = 0xE0000000 | ((off >> 1) & 0x03FFFFFF)
    return struct.pack("<HH", word >> 16, word & 0xFFFF)      # C-SKY: najpierw starsze półsłowo


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", type=Path, required=True)
    ap.add_argument("--host-sha", help="oczekiwany SHA-256 gospodarza")
    ap.add_argument("--guest", type=Path, required=True, help="gość (objcopy -O binary) od --guest-base")
    ap.add_argument("--guest-base", type=lambda v: int(v, 0), required=True)
    ap.add_argument("--hook", type=lambda v: int(v, 0), required=True, help="adres hook_entry gościa")
    ap.add_argument("--call", type=lambda v: int(v, 0), default=0x380095A8, help="bsr w pętli gry gospodarza")
    ap.add_argument("--send", type=lambda v: int(v, 0), default=0x38017048, help="funkcja wysyłania klatki")
    ap.add_argument("--limit", type=lambda v: int(v, 0), default=0x38063D10)
    ap.add_argument("--out", type=Path, required=True)
    o = ap.parse_args()

    host = bytearray(o.host.read_bytes())
    sha = hashlib.sha256(host).hexdigest()
    if o.host_sha and sha != o.host_sha.lower():
        raise SystemExit(f"SHA-256 gospodarza {sha} różni się od oczekiwanego {o.host_sha}")
    guest = o.guest.read_bytes()
    end = BASE + len(host)
    if o.guest_base < end:
        raise SystemExit(f"gość ({o.guest_base:#x}) nachodzi na gospodarza (koniec {end:#x})")
    if o.guest_base + len(guest) > o.limit:
        raise SystemExit(f"gość kończy się w {o.guest_base + len(guest):#x}, za granicą {o.limit:#x}")
    if not o.guest_base <= o.hook < o.guest_base + len(guest):
        raise SystemExit("hook_entry poza obrazem gościa")
    at = o.call - BASE
    if bytes(host[at:at + 4]) != bsr32(o.call, o.send):
        raise SystemExit(f"pod {o.call:#x} nie ma bsr {o.send:#x} — inny gospodarz?")
    host[at:at + 4] = bsr32(o.call, o.hook)
    image = bytes(host) + bytes(o.guest_base - end) + guest
    o.out.write_bytes(image)
    print(f"gospodarz {o.host.name} (SHA {sha[:16]}…, {len(host)} B), bsr {o.call:#x} -> {o.hook:#x}; "
          f"gość {o.guest_base:#x}..{o.guest_base + len(guest):#x} (zapas {o.limit - o.guest_base - len(guest)} B); "
          f"obraz {len(image)} B")


if __name__ == "__main__":
    main()
