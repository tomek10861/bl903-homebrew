#!/usr/bin/env python3
"""Generuje własny moduł ProTracker (M.K., 4 kanały) do dema SPARKSOME.

Wszystkie próbki są syntetyczne (fale kwadratowe, piła, szum), a nuty zapisane
poniżej, więc utwór nie korzysta z cudzych nagrań. Odtwarza go micromod.
Użycie: makemod.py <wyjście.mod>
"""
import math
import random
import struct
import sys

random.seed(1987)

# ---------- próbki (8-bit ze znakiem) ----------

def square(n, duty, amp=100):
    return [amp if i < n * duty else -amp for i in range(n)]


def saw(n, amp=110):
    return [int(amp - 2 * amp * i / (n - 1)) for i in range(n)]


def tri(n, amp=120):
    return [int(amp * (1 - 4 * abs(i / n - 0.5))) for i in range(n)]


def kick(n=1800):
    out, ph = [], 0.0
    for i in range(n):
        t = i / 8287
        f = 50 + 150 * math.exp(-t * 35)
        ph += 2 * math.pi * f / 8287
        env = math.exp(-t * 9)
        out.append(int(127 * env * math.sin(ph)))
    return out


def snare(n=2600):
    out, ph = [], 0.0
    for i in range(n):
        t = i / 8287
        ph += 2 * math.pi * 180 / 8287
        body = math.sin(ph) * math.exp(-t * 30)
        noise = random.uniform(-1, 1) * math.exp(-t * 11)
        out.append(int(max(-127, min(127, 70 * body + 95 * noise))))
    return out


def hihat(n=700):
    out, prev = [], 0.0
    for i in range(n):
        x = random.uniform(-1, 1)
        hp = x - prev   # prosty filtr górnoprzepustowy
        prev = x
        out.append(int(max(-127, min(127, 80 * hp * math.exp(-i / 120)))))
    return out


def smooth(wave, passes=2):
    """Łagodzi ostre krawędzie fali zapętlonej (średnia krocząca z zawijaniem)."""
    for _ in range(passes):
        n = len(wave)
        wave = [int((wave[i - 1] + 2 * wave[i] + wave[(i + 1) % n]) / 4) for i in range(n)]
    return wave


# (nazwa, dane, głośność, początek pętli, długość pętli) — pętla w bajtach
SAMPLES = [
    ("lead square soft", smooth(square(32, 0.5, 90)), 40, 0, 32),
    ("arp square soft", smooth(square(32, 0.5, 80), 3), 30, 0, 32),
    ("bass saw soft", smooth(saw(64), 2), 56, 0, 64),
    ("kick", kick(), 60, 0, 0),
    ("snare", snare(), 40, 0, 0),
    ("hihat", hihat(), 22, 0, 0),
    ("pad tri", tri(64), 44, 0, 64),
]
LEAD, ARP, BASS, KICK, SNARE, HAT, PAD = range(1, 8)

# ---------- nuty ----------

NAMES = ["C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"]
PERIODS = [
    856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453,
    428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226,
    214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113,
]


def period(note):
    """'A-2' -> okres ProTracker (oktawy 1..3)."""
    return PERIODS[(int(note[2]) - 1) * 12 + NAMES.index(note[:2])]


def cell(note=None, sample=0, eff=0, par=0):
    p = period(note) if note else 0
    return bytes([(sample & 0xF0) | (p >> 8), p & 0xFF, (sample & 0x0F) << 4 | eff, par])


EMPTY = cell()


class Pattern:
    def __init__(self):
        self.rows = [[EMPTY] * 4 for _ in range(64)]

    def put(self, row, ch, *args, **kw):
        self.rows[row][ch] = cell(*args, **kw)

    def pack(self):
        return b"".join(b"".join(r) for r in self.rows)


# Progresja: Am – F – G – Em (po 16 wierszy, 1 takt = 16 szesnastek)
CHORDS = [("A-1", "A-2", 0x37), ("F-1", "F-2", 0x47), ("G-1", "G-2", 0x47), ("E-1", "E-2", 0x37)]
CHORDS_B = [("D-1", "D-2", 0x37), ("A-1", "A-2", 0x37), ("F-1", "F-2", 0x47), ("E-1", "E-2", 0x47)]


def drums(p, ch=0, fill=False, sparse=False):
    for r in range(64):
        b = r % 16
        if b in (0, 6, 10) and not (sparse and b != 0):
            p.put(r, ch, "C-2", KICK)
        elif b in (4, 12) and not sparse:
            p.put(r, ch, "C-2", SNARE)
        elif r % 2 == 0:
            p.put(r, ch, "C-3", HAT, 0xC, 0x18 if b % 4 else 0x24)
    if fill:
        for r in (56, 58, 60, 61, 62, 63):
            p.put(r, ch, "C-2", SNARE, 0xC, 0x18 + (r - 56) * 6)


def bass(p, chords, ch=1, octave_jump=True):
    for bar, (root, high, _) in enumerate(chords):
        for k in range(8):
            r = bar * 16 + k * 2
            note = high if (octave_jump and k % 2) else root
            p.put(r, ch, note, BASS, 0xC, 0x38 if k % 2 else 0x40)


def arp(p, chords, ch=2, every=1, vol=0x30, sample=ARP):
    for bar, (_, high, intervals) in enumerate(chords):
        for k in range(16):
            r = bar * 16 + k
            if k % (4 * every) == 0:
                p.put(r, ch, high.replace("2", "3") if sample == ARP else high, sample, 0x0, intervals)
            else:
                p.put(r, ch, None, 0, 0x0, intervals)
        p.put(bar * 16, ch, high.replace("2", "3") if sample == ARP else high, sample, 0xC, vol)


def melody(p, notes, ch=3, sample=LEAD):
    """notes: lista (wiersz, nuta|'off', efekt, parametr)."""
    for item in notes:
        r, n = item[0], item[1]
        eff, par = (item[2], item[3]) if len(item) > 2 else (0, 0)
        if n == "off":
            p.put(r, ch, None, 0, 0xC, 0)
        else:
            p.put(r, ch, n, sample, eff, par)


# motyw główny (A-moll), 4 takty
THEME_A = [
    (0, "A-2"), (4, "C-3"), (6, "E-3"), (8, "D-3"), (12, "C-3"), (14, "B-2"),
    (16, "A-2"), (20, "C-3"), (24, "F-3", 0x4, 0x34), (30, "E-3"),
    (32, "D-3"), (36, "B-2"), (40, "G-2"), (44, "B-2"), (46, "D-3"),
    (48, "E-3", 0x4, 0x46), (56, "G#2"), (60, "B-2"),
]
THEME_B = [
    (0, "A-3", 0x4, 0x24), (8, "G-3"), (12, "E-3"), (14, "G-3"),
    (16, "F-3", 0x4, 0x24), (24, "E-3"), (28, "C-3"),
    (32, "D-3"), (34, "E-3"), (36, "F-3"), (40, "G-3"), (44, "F-3"), (46, "E-3"),
    (48, "E-3", 0x4, 0x46), (56, "D-3"), (58, "C-3"), (60, "B-2"), (62, "G#2"),
]
THEME_C = [  # wersja na drugą progresję (D-moll)
    (0, "D-3", 0x4, 0x34), (8, "F-3"), (12, "A-3"),
    (16, "E-3"), (20, "C-3"), (24, "A-2"), (28, "C-3"),
    (32, "F-3", 0x4, 0x24), (40, "E-3"), (44, "D-3"), (46, "C-3"),
    (48, "B-2", 0x4, 0x46), (52, "G#2"), (56, "B-2"), (60, "E-3"),
]


def build():
    pats = []
    # 0: intro — sam miękki pad (trójkąt) narastający od ciszy, bez perkusji
    p = Pattern()
    for bar, (root, high, iv) in enumerate(CHORDS):
        for k in range(16):
            r = bar * 16 + k
            vol = min(0x28, r // 2 + 2)
            if k == 0:
                p.put(r, 2, high, PAD, 0xC, vol)
                p.put(r, 3, root, PAD, 0xC, vol)
            else:
                p.put(r, 2, None, 0, 0x0, iv)                     # spokojne arpeggio akordu
                if k % 4 == 0: p.put(r, 3, None, 0, 0xC, vol)
    pats.append(p)
    # 6 (gra jako drugi): pad, cichy bas i delikatne hi-haty, stopa tylko na „raz”
    p2 = Pattern()
    arp(p2, CHORDS, sample=PAD, vol=0x28)
    bass(p2, CHORDS, octave_jump=False)
    for r in range(64):
        if r % 16 == 0 and r: p2.put(r, 0, "C-2", KICK, 0xC, 0x28)
        elif r % 4 == 2: p2.put(r, 0, "C-3", HAT, 0xC, 0x10)
    intro2 = p2
    # 1: wejście bębnów i basu
    p = Pattern(); drums(p, fill=True); bass(p, CHORDS); arp(p, CHORDS); pats.append(p)
    # 2: motyw A
    p = Pattern(); drums(p); bass(p, CHORDS); arp(p, CHORDS, vol=0x28); melody(p, THEME_A); pats.append(p)
    # 3: motyw B
    p = Pattern(); drums(p, fill=True); bass(p, CHORDS); arp(p, CHORDS, vol=0x28); melody(p, THEME_B); pats.append(p)
    # 4: druga progresja, motyw C
    p = Pattern(); drums(p); bass(p, CHORDS_B); arp(p, CHORDS_B, vol=0x28); melody(p, THEME_C); pats.append(p)
    # 5: breakdown — sam bas i pad, pół-bębny
    p = Pattern(); drums(p, sparse=True); bass(p, CHORDS_B, octave_jump=False)
    arp(p, CHORDS_B, sample=PAD, vol=0x30)
    melody(p, [(0, "A-2", 0x4, 0x23), (32, "F-2", 0x4, 0x23), (48, "E-2", 0x4, 0x46)], sample=LEAD)
    p.put(63, 0, "C-2", SNARE, 0xF, 0x06)
    pats.append(p)
    pats.append(intro2)                       # wzorzec 6
    order = [0, 6, 1, 2, 3, 2, 3, 4, 5, 1, 4, 2, 3]
    return pats, order, 2


def write_mod(path):
    pats, order, restart = build()
    out = bytearray(b"SPARKSOME DEMO".ljust(20, b"\0"))
    for i in range(31):
        if i < len(SAMPLES):
            name, data, vol, ls, ll = SAMPLES[i]
            n = len(data) + (len(data) & 1)
            out += name.encode().ljust(22, b"\0")
            out += struct.pack(">HBBHH", n // 2, 0, vol, ls // 2, max(1, ll // 2) if ll else 1)
        else:
            out += b"\0" * 22 + struct.pack(">HBBHH", 0, 0, 0, 0, 1)
    out += bytes([len(order), 127]) + bytes(order).ljust(128, b"\0") + b"M.K."
    for p in pats:
        out += p.pack()
    for name, data, *_ in SAMPLES:
        raw = bytes(v & 0xFF for v in data)
        out += raw + (b"\0" if len(raw) & 1 else b"")
    open(path, "wb").write(out)
    print(f"{path}: {len(out)} B, {len(pats)} wzorców, kolejność {order}")


if __name__ == "__main__":
    write_mod(sys.argv[1])
