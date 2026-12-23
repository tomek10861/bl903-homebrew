#!/usr/bin/env python3
"""Muzyka do gry NEON RAID: własny moduł ProTracker (M.K., 4 kanały).

Próbki i pomocnicze funkcje bierze z demo/sparksome/tools/makemod.py (wszystko
syntetyczne). Kolejność wzorców:
  0 łagodne intro (sam pad), 1 rozgrzewka, 2..5 główna pętla (skok na pozycję 2),
  6..7 sekcja bossa (zapętlona). Gra przełącza je przez micromod_set_position().
Użycie: mkmusic.py <wyjście.mod>
"""
import importlib.util
import struct
import sys
from pathlib import Path

spec = importlib.util.spec_from_file_location(
    "makemod", Path(__file__).resolve().parents[2] / "sparksome/tools/makemod.py")
mm = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mm)
Pattern, LEAD, ARP, BASS, KICK, SNARE, HAT, PAD = mm.Pattern, mm.LEAD, mm.ARP, mm.BASS, mm.KICK, mm.SNARE, mm.HAT, mm.PAD

MAIN_POS, BOSS_POS = 2, 6

# E-moll: Em – C – D – H (i–VI–VII–V)
CH_MAIN = [("E-1", "E-2", 0x37), ("C-1", "C-2", 0x47), ("D-1", "D-2", 0x47), ("B-1", "B-2", 0x47)]
CH_ALT = [("A-1", "A-2", 0x37), ("C-1", "C-2", 0x47), ("D-1", "D-2", 0x47), ("E-1", "E-2", 0x37)]
CH_BOSS = [("E-1", "E-2", 0x37), ("F-1", "F-2", 0x47), ("E-1", "E-2", 0x37), ("D-1", "D-2", 0x47)]

LEAD_A = [(0, "E-3"), (4, "G-3"), (6, "B-3"), (8, "A-3"), (12, "G-3"), (14, "F#3"),
          (16, "G-3"), (20, "E-3"), (24, "C-3", 0x4, 0x34), (30, "E-3"),
          (32, "F#3"), (36, "A-3"), (38, "F#3"), (40, "D-3"), (44, "F#3"), (46, "A-3"),
          (48, "B-3", 0x4, 0x46), (56, "A-3"), (58, "G-3"), (60, "F#3"), (62, "D#3")]
LEAD_B = [(0, "B-2"), (2, "E-3"), (4, "G-3"), (6, "B-3"), (8, "A-3"), (10, "G-3"), (12, "E-3"), (14, "G-3"),
          (16, "C-3"), (18, "E-3"), (20, "G-3"), (22, "E-3"), (24, "C-3", 0x4, 0x24),
          (32, "D-3"), (34, "F#3"), (36, "A-3"), (38, "F#3"), (40, "D-3"), (44, "E-3"), (46, "F#3"),
          (48, "D#3", 0x4, 0x46), (56, "F#3"), (60, "B-2")]
LEAD_C = [(0, "A-2", 0x4, 0x34), (8, "C-3"), (12, "E-3"), (16, "G-3", 0x4, 0x24), (24, "E-3"), (28, "C-3"),
          (32, "D-3"), (36, "F#3"), (40, "A-3"), (44, "F#3"), (48, "E-3", 0x4, 0x46), (56, "G-3"), (60, "B-2")]
LEAD_BOSS = [(0, "E-3", 0x4, 0x34), (6, "F-3"), (8, "E-3"), (12, "B-2"), (16, "C-3", 0x4, 0x34), (22, "B-2"),
             (24, "A-2"), (28, "B-2"), (32, "E-3", 0x4, 0x34), (38, "F-3"), (40, "G-3"), (44, "F-3"),
             (48, "E-3", 0x4, 0x46), (56, "D-3"), (60, "F-3")]


def boss_drums(p):
    for r in range(64):
        b = r % 16
        if b in (0, 8, 10):
            p.put(r, 0, "C-2", KICK, 0xC, 0x34)
        elif b in (4, 12):
            p.put(r, 0, "C-2", SNARE)
        elif r % 2 == 0:
            p.put(r, 0, "C-3", HAT, 0xC, 0x14)


def build():
    pats = []
    # 0: intro — pad narastający od ciszy; tempo 5 (100 ms na wiersz)
    p = Pattern()
    for bar, (root, high, iv) in enumerate(CH_MAIN):
        for k in range(16):
            r = bar * 16 + k
            vol = min(0x28, r // 2 + 2)
            if k == 0:
                p.put(r, 2, high, PAD, 0xC, vol)
                p.put(r, 3, root, PAD, 0xC, vol)
            else:
                p.put(r, 2, None, 0, 0x0, iv)
                if k % 4 == 0:
                    p.put(r, 3, None, 0, 0xC, vol)
    p.put(0, 1, None, 0, 0xF, 5)
    pats.append(p)
    # 1: rozgrzewka — bas bez skoków oktawy, cichy hi-hat, stopa na „raz”
    p = Pattern()
    mm.arp(p, CH_MAIN, sample=PAD, vol=0x28)
    mm.bass(p, CH_MAIN, octave_jump=False)
    for r in range(64):
        if r % 16 == 0:
            p.put(r, 0, "C-2", KICK, 0xC, 0x28)
        elif r % 4 == 2:
            p.put(r, 0, "C-3", HAT, 0xC, 0x10)
    pats.append(p)
    # 2..5: główna pętla
    p = Pattern(); mm.drums(p); mm.bass(p, CH_MAIN); mm.arp(p, CH_MAIN, vol=0x26); mm.melody(p, LEAD_A); pats.append(p)
    p = Pattern(); mm.drums(p, fill=True); mm.bass(p, CH_MAIN); mm.arp(p, CH_MAIN, vol=0x26); mm.melody(p, LEAD_B); pats.append(p)
    p = Pattern(); mm.drums(p); mm.bass(p, CH_ALT); mm.arp(p, CH_ALT, vol=0x26); mm.melody(p, LEAD_C); pats.append(p)
    p = Pattern(); mm.drums(p, fill=True); mm.bass(p, CH_MAIN); mm.arp(p, CH_MAIN, sample=PAD, vol=0x2C)
    mm.melody(p, LEAD_A)
    p.put(63, 1, None, 0, 0xB, MAIN_POS)
    pats.append(p)
    # 6..7: boss
    p = Pattern(); boss_drums(p); mm.bass(p, CH_BOSS); mm.arp(p, CH_BOSS, vol=0x20); pats.append(p)
    p = Pattern(); boss_drums(p); mm.bass(p, CH_BOSS); mm.arp(p, CH_BOSS, vol=0x20); mm.melody(p, LEAD_BOSS)
    p.put(63, 1, None, 0, 0xB, BOSS_POS)
    pats.append(p)
    return pats, list(range(8))


def write_mod(path):
    pats, order = build()
    out = bytearray(b"NEON RAID".ljust(20, b"\0"))
    for i in range(31):
        if i < len(mm.SAMPLES):
            name, data, vol, ls, ll = mm.SAMPLES[i]
            n = len(data) + (len(data) & 1)
            out += name.encode().ljust(22, b"\0")
            out += struct.pack(">HBBHH", n // 2, 0, vol, ls // 2, max(1, ll // 2) if ll else 1)
        else:
            out += b"\0" * 22 + struct.pack(">HBBHH", 0, 0, 0, 0, 1)
    out += bytes([len(order), 127]) + bytes(order).ljust(128, b"\0") + b"M.K."
    for p in pats:
        out += p.pack()
    for name, data, *_ in mm.SAMPLES:
        raw = bytes(v & 0xFF for v in data)
        out += raw + (b"\0" if len(raw) & 1 else b"")
    open(path, "wb").write(out)
    print(f"{path}: {len(out)} B, {len(pats)} wzorców")


if __name__ == "__main__":
    write_mod(sys.argv[1])
