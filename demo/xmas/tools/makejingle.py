#!/usr/bin/env python3
"""Moduł ProTracker (M.K., 4 kanały) z „Jingle Bells” do świątecznego dema.

Melodia: James Lord Pierpont, 1857 (domena publiczna). Aranżacja i próbki są własne:
wszystkie próbki to synteza, bez cudzych nagrań. Użycie: makejingle.py <wyjście.mod>
"""
import math
import random
import struct
import sys

random.seed(1857)
RATE = 8287                                     # częstotliwość próbki przy nucie C-2
NAMES = ["C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"]
PERIODS = [856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453,
           428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226,
           214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113]


def clip(v):
    return int(max(-127, min(127, v)))


def bell(n, decay, partials, period=32):
    """Pozytywka: suma harmonicznych, wyższe gasną szybciej; łagodny koniec."""
    out = []
    for i in range(n):
        t = i / RATE
        v = sum(a * math.exp(-t * decay * (1 + 0.8 * k)) * math.sin(2 * math.pi * h * i / period)
                for k, (h, a) in enumerate(partials))
        v *= min(1, i / 24) * min(1, (n - i) / 400)
        out.append(clip(v))
    return out


def sleigh(n=1500):
    """Dzwoneczki przy saniach: kilka wysokich tonów i odrobina szumu."""
    tones = [(2093, .3), (2637, .26), (3136, .22), (3729, .16)]
    out, prev = [], 0.0
    for i in range(n):
        t, x = i / RATE, random.uniform(-1, 1)
        v = sum(a * math.sin(2 * math.pi * f * t) for f, a in tones) + .25 * (x - prev)
        prev = x
        out.append(clip(110 * v * math.exp(-t * 26) * min(1, i / 12)))
    return out


def kick(n=1400):
    out, ph = [], 0.0
    for i in range(n):
        t = i / RATE
        ph += 2 * math.pi * (52 + 110 * math.exp(-t * 32)) / RATE
        out.append(clip(120 * math.exp(-t * 13) * math.sin(ph) * min(1, (n - i) / 200)))
    return out


BASSW = [clip(105 * math.sin(2 * math.pi * i / 64) + 26 * math.sin(4 * math.pi * i / 64)) for i in range(64)]
SAMPLES = [                                     # nazwa, dane, głośność, pętla (początek, długość)
    ("music box", bell(11000, 2.6, [(1, 84), (2, 26), (3, 12), (4, 8)]), 52, 0, 0),
    ("bass", BASSW, 48, 0, 64),
    ("pluck", bell(5200, 6.5, [(1, 80), (2, 30), (3, 10)]), 26, 0, 0),
    ("sleigh bells", sleigh(), 26, 0, 0),
    ("kick", kick(), 40, 0, 0),
]
BOX, BASS, PLUCK, SLEIGH, KICK = range(1, 6)


def cell(note=None, sample=0, eff=0, par=0):
    p = PERIODS[(int(note[2]) - 1) * 12 + NAMES.index(note[:2])] if note else 0
    return bytes([(sample & 0xF0) | p >> 8, p & 0xFF, (sample & 15) << 4 | eff, par])


# akord: (bas na „raz”, bas na „trzy”, nuta arpeggio, interwały 0xy)
CH = {"C": ("C-1", "G-1", "C-2", 0x47), "F": ("F-1", "C-1", "F-2", 0x47), "G": ("G-1", "D-1", "G-2", 0x47),
      "D": ("D-1", "A-1", "D-2", 0x47), "d": ("D-1", "A-1", "D-2", 0x37)}

# takt = 16 wierszy, ćwierćnuta = 4; nuta: (wiersz w takcie, wysokość)
def q(*n):
    return [(i * 4, x) for i, x in enumerate(n) if x]


E1 = [q("E-3", "E-3", "E-3"), q("E-3", "E-3", "E-3"), [(0, "E-3"), (4, "G-3"), (8, "C-3"), (14, "D-3")], q("E-3")]
CHORUS = E1 + [[(0, "F-3"), (4, "F-3"), (8, "F-3"), (14, "F-3")], [(0, "F-3"), (4, "E-3"), (8, "E-3"), (12, "E-3"), (14, "E-3")],
               q("E-3", "D-3", "D-3", "E-3"), q("D-3", None, "G-3")] \
       + E1 + [[(0, "F-3"), (4, "F-3"), (8, "F-3"), (14, "F-3")], [(0, "F-3"), (4, "E-3"), (8, "E-3"), (12, "E-3"), (14, "E-3")],
               q("G-3", "G-3", "F-3", "D-3"), q("C-3")]
CHORUS_CH = "CCCC FCDG CCCC FCGC".replace(" ", "")
VERSE = [q("G-2", "E-3", "D-3", "C-3"), [(0, "G-2"), (12, "G-2"), (14, "G-2")], q("G-2", "E-3", "D-3", "C-3"), q("A-2"),
         q("A-2", "F-3", "E-3", "D-3"), q("B-2"), q("G-3", "G-3", "F-3", "D-3"), q("E-3"),
         q("G-2", "E-3", "D-3", "C-3"), q("G-2"), q("G-2", "E-3", "D-3", "C-3"), [(0, "A-2"), (12, "A-2")],
         q("A-2", "F-3", "E-3", "D-3"), q("G-3", "G-3", "G-3", "G-3"), q("A-3", "G-3", "F-3", "D-3"), q("C-3", None, "G-3")]
VERSE_CH = "CCCF dGGC CCCF dCGC".replace(" ", "")


def pattern(tune, chords, soft=False, drums=True):
    rows = [[cell()] * 4 for _ in range(64)]
    for bar in range(4):
        r0, (lo, hi, arp, iv) = bar * 16, CH[chords[bar]]
        for k in range(4):                      # dzwoneczki na każdą ćwierćnutę, ciche ósemki
            rows[r0 + k * 4][0] = cell("C-2", SLEIGH, 0xC, 0x1A if k % 2 == 0 else 0x14)
            if not soft:
                rows[r0 + k * 4 + 2][0] = cell("C-2", SLEIGH, 0xC, 0x0A)
        if drums:
            rows[r0][0] = cell("C-2", KICK)
        for r, n in ((0, lo), (8, hi)):         # „oom”
            rows[r0 + r][1] = cell(n, BASS, 0xC, 0x20 if soft else 0x2C)
            for i in range(4, 8):               # wybrzmienie basu
                rows[r0 + r + i][1] = cell(None, 0, 0xA, 0x04)
        for r in (4, 12):                       # „pah”
            rows[r0 + r][2] = cell(arp, PLUCK, 0x0, iv)
            for i in range(1, 4):
                rows[r0 + r + i][2] = cell(None, 0, 0x0, iv)
        for r, n in (tune[bar] if tune else []):
            rows[r0 + r][3] = cell(n, BOX)
    return rows


def build():
    pats = [pattern(None, "CFGC", soft=True, drums=False)]
    pats[0][0][3] = cell(None, 0, 0xF, 5)       # 5 tików na wiersz: 150 ćwierćnut na minutę
    for i in range(4):
        pats.append(pattern(VERSE[i * 4:i * 4 + 4], VERSE_CH[i * 4:i * 4 + 4], soft=True, drums=i > 1))
    for i in range(4):
        pats.append(pattern(CHORUS[i * 4:i * 4 + 4], CHORUS_CH[i * 4:i * 4 + 4]))
    order = [0, 5, 6, 7, 8, 1, 2, 3, 4, 5, 6, 7, 8]
    return pats, order


def main(path):
    pats, order = build()
    out = bytearray(b"JINGLE BELLS 1857".ljust(20, b"\0"))
    for i in range(31):
        if i < len(SAMPLES):
            name, data, vol, ls, ll = SAMPLES[i]
            out += name.encode().ljust(22, b"\0") + struct.pack(">HBBHH", len(data) // 2, 0, vol, ls // 2, ll // 2 or 1)
        else:
            out += b"\0" * 22 + struct.pack(">HBBHH", 0, 0, 0, 0, 1)
    out += bytes([len(order), 127]) + bytes(order).ljust(128, b"\0") + b"M.K."
    for p in pats:
        out += b"".join(b"".join(r) for r in p)
    for _, data, *_ in SAMPLES:
        out += bytes(v & 255 for v in data)
    open(path, "wb").write(out)
    print(f"{path}: {len(out)} B, {len(pats)} wzorców, kolejność {order}")


if __name__ == "__main__":
    main(sys.argv[1])
