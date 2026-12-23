#!/usr/bin/env python3
"""Minimalny parser FAT12/16 (tylko odczyt) dla obrazu z offsetem. Wypakowuje drzewo plików."""
import struct, sys, os
img, off, outdir = sys.argv[1], int(sys.argv[2], 0), sys.argv[3]
d = open(img, "rb").read()
b = d[off:off + 512]
if off < 0 or len(b) != 512:
    raise SystemExit("Brak sektora rozruchowego FAT")
bps, spc, rsv, nfat, nroot, tot16, media, spf = struct.unpack_from("<HBHBHHBH", b, 11)
tot = tot16 or struct.unpack_from("<I", b, 32)[0]
if (bps not in (512, 1024, 2048, 4096) or spc not in (1, 2, 4, 8, 16, 32, 64, 128)
        or not all((rsv, nfat, nroot, spf, tot)) or off + tot * bps > len(d)):
    raise SystemExit("Niepoprawne parametry FAT12/16")
fat_off = off + rsv * bps
root_off = fat_off + nfat * spf * bps
data_off = root_off + ((nroot * 32 + bps - 1) // bps) * bps
clusters = (tot - (data_off - off) // bps) // spc
if not 1 <= clusters <= 65524:
    raise SystemExit("Niepoprawna liczba klastrów FAT12/16")
fat12 = clusters < 4085
print(f"bps={bps} spc={spc} rsv={rsv} nfat={nfat} root={nroot} tot={tot} spf={spf} clusters={clusters} {'FAT12' if fat12 else 'FAT16'}")
print(f"FAT@{fat_off:#x} root@{root_off:#x} data@{data_off:#x}")
fat = d[fat_off:fat_off + spf * bps]
required = ((clusters + 2) * 3 + 1) // 2 if fat12 else (clusters + 2) * 2
if len(fat) < required:
    raise SystemExit("Tablica FAT jest zbyt krótka")
def nxt(c):
    if fat12:
        v = struct.unpack_from("<H", fat, c + c // 2)[0]
        v = v >> 4 if c & 1 else v & 0xFFF
        return v if v < 0xFF8 else None
    v = struct.unpack_from("<H", fat, c * 2)[0]
    return v if v < 0xFFF8 else None
def chain(c):
    out, seen = [], set()
    while c and c >= 2:
        if c > clusters + 1 or c in seen:
            raise SystemExit("Niepoprawny łańcuch klastrów FAT")
        seen.add(c); out.append(c); c = nxt(c)
    return out
csz = bps * spc
def caddr(c): return data_off + (c - 2) * csz
def entries(raw):
    lfn = []
    for i in range(0, len(raw), 32):
        e = raw[i:i + 32]
        if e[0] == 0: break
        if e[0] == 0xE5: lfn = []; continue
        if e[11] == 0x0F:
            part = (e[1:11] + e[14:26] + e[28:32]).decode("utf-16le", "ignore")
            lfn.insert(0, part.split("\0")[0].replace("\uffff", "")); continue
        name = "".join(lfn) if lfn else (e[0:8].decode("latin1").rstrip() + ("." + e[8:11].decode("latin1").rstrip() if e[8:11].strip() else ""))
        lfn = []
        attr = e[11]; clus = struct.unpack_from("<H", e, 26)[0]; size = struct.unpack_from("<I", e, 28)[0]
        if attr & 0x08: continue
        yield name, attr, clus, size
rows = []
seen_clusters = set()
def walk(raw, path, depth=0):
    if depth > 64:
        raise SystemExit("Zbyt głębokie drzewo katalogów FAT")
    names = set()
    for name, attr, clus, size in entries(raw):
        if name in (".", ".."): continue
        if (not name or any(ch in name for ch in "/\\\0:") or name.casefold() in names):
            raise SystemExit(f"Niepoprawna nazwa pliku FAT: {name!r}")
        names.add(name.casefold())
        p = os.path.join(path, name)
        ch = chain(clus)
        if seen_clusters.intersection(ch):
            raise SystemExit(f"Współdzielony klaster FAT: {p}")
        seen_clusters.update(ch)
        if attr & 0x10:
            sub = b"".join(d[caddr(c):caddr(c) + csz] for c in ch)
            os.makedirs(os.path.join(outdir, p), exist_ok=True)
            walk(sub, p, depth + 1)
        else:
            if size > len(ch) * csz:
                raise SystemExit(f"Niepełny łańcuch FAT pliku: {p}")
            data = b"".join(d[caddr(c):caddr(c) + csz] for c in ch)[:size]
            os.makedirs(os.path.join(outdir, path), exist_ok=True)
            open(os.path.join(outdir, p), "wb").write(data)
            contig = all(ch[i + 1] == ch[i] + 1 for i in range(len(ch) - 1))
            rows.append((p, size, caddr(ch[0]) if ch else 0, contig))
walk(d[root_off:data_off], "")
for p, s, a, c in rows: print(f"{a:#09x} {s:>10} {'' if c else 'FRAG '}{p}")
print("plików:", len(rows), "razem:", sum(r[1] for r in rows))
