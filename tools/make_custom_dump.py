#!/usr/bin/env python3
"""Składa NOWY obraz flash, w którym jedna gra jest zastąpiona własnym programem.

Oryginalny dump nie jest modyfikowany: skrypt czyta kopię roboczą (domyślnie
u7_work.bin), sprawdza jej SHA-256 z manifestem w dump/ i zapisuje wynik pod
nową ścieżką razem z plikiem .sha256.

W systemie plików FAT16 (0x65000) podmienia:
  * YogaGameData/GAMECODE/code_<GRA>.bin.dfxz — program (CRC-16/KERMIT + XZ),
  * YogaGameData/GAMEn/RESOURCE/<GRA>.xmp — miniaturę w menu (BMP RGB565 + XZ):
    logo z --thumb-svg albo pomniejszony zrzut ekranu z --thumb-bmp,
  * wiersz gry we wszystkich GameList*.txt danego katalogu GAMEn,
  * nazwy długie (LFN) trzech plików gry, jeśli podano --name.

Użycie:
  tools/make_custom_dump.py --image demo/sparksome/build/sparksome.bin \\
      --game "ADVENTURE BUNNY" --name "SPARKSOME DEMO" \\
      --thumb-svg demo/sparksome/assets/sparksome_logo.svg \\
      --out runs/sparksome/u7_sparksome.bin
Kolejną grę można dołożyć do już złożonego obrazu: --base <obraz> --manifest <obraz>.sha256.
"""
import argparse
import hashlib
import importlib.util
import lzma
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FAT_OFFSET = 0x65000
XZ_FILTERS = [{"id": lzma.FILTER_LZMA2, "dict_size": 32 * 1024}]   # jak w oryginałach (prop 0x06)


def kermit(data):
    """CRC-16/KERMIT (poly 0x1021 odwrócony, init 0) — nagłówek plików .dfxz i .xmp."""
    crc = 0
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0x8408 if crc & 1 else crc >> 1
    return crc


def pack_dfxz(payload):
    xz = lzma.compress(payload, format=lzma.FORMAT_XZ, check=lzma.CHECK_CRC64, filters=XZ_FILTERS)
    return struct.pack("<H", kermit(payload)) + xz


def unpack_dfxz(raw):
    data = lzma.decompress(raw[2:], format=lzma.FORMAT_XZ)
    if struct.unpack_from("<H", raw)[0] != kermit(data):
        raise ValueError("niezgodne CRC-16 pliku")
    return data


class Fat16:
    def __init__(self, img, off):
        self.img, self.off = img, off
        bps, spc, rsv, nfat, nroot, tot16, _media, spf = struct.unpack_from("<HBHBHHBH", img, off + 11)
        self.tot = tot16 or struct.unpack_from("<I", img, off + 32)[0]
        self.bps, self.spc, self.nfat, self.spf = bps, spc, nfat, spf
        self.fat_off = off + rsv * bps
        self.root_off = self.fat_off + nfat * spf * bps
        self.data_off = self.root_off + ((nroot * 32 + bps - 1) // bps) * bps
        self.csz = bps * spc
        self.clusters = (self.tot - (self.data_off - off) // bps) // spc
        if not 4085 <= self.clusters <= 65524:
            raise ValueError("oczekiwano FAT16")

    def fat(self, c):
        return struct.unpack_from("<H", self.img, self.fat_off + 2 * c)[0]

    def set_fat(self, c, v):
        for k in range(self.nfat):
            struct.pack_into("<H", self.img, self.fat_off + k * self.spf * self.bps + 2 * c, v)

    def chain(self, c):
        out = []
        while 2 <= c < 0xFFF8:
            if c > self.clusters + 1 or c in out:
                raise ValueError("uszkodzony łańcuch FAT")
            out.append(c)
            c = self.fat(c)
        return out

    def caddr(self, c):
        return self.data_off + (c - 2) * self.csz

    def slots(self, clus):
        """Adresy 32-bajtowych wpisów katalogu (0 = katalog główny)."""
        if clus == 0:
            return list(range(self.root_off, self.data_off, 32))
        return [self.caddr(c) + i for c in self.chain(clus) for i in range(0, self.csz, 32)]

    def entries(self, clus):
        lfn, lfn_slots = [], []
        for a in self.slots(clus):
            e = self.img[a:a + 32]
            if e[0] == 0:
                break
            if e[0] == 0xE5:
                lfn, lfn_slots = [], []
                continue
            if e[11] == 0x0F:
                part = bytes(e[1:11] + e[14:26] + e[28:32]).decode("utf-16le", "ignore")
                lfn.insert(0, part.split("\0")[0].replace("\uffff", ""))
                lfn_slots.insert(0, a)
                continue
            short = e[0:8].decode("latin1").rstrip()
            ext = e[8:11].decode("latin1").rstrip()
            name = "".join(lfn) if lfn else short + ("." + ext if ext else "")
            yield {"name": name, "attr": e[11], "clus": struct.unpack_from("<H", e, 26)[0],
                   "size": struct.unpack_from("<I", e, 28)[0], "addr": a, "lfn": lfn_slots}
            lfn, lfn_slots = [], []

    def find(self, path):
        clus, entry = 0, None
        for part in path.split("/"):
            entry = next((e for e in self.entries(clus) if e["name"].casefold() == part.casefold()), None)
            if entry is None:
                raise FileNotFoundError(path)
            clus = entry["clus"]
        return entry

    def listdir(self, path):
        return [e for e in self.entries(self.find(path)["clus"]) if e["name"] not in (".", "..")]

    def read(self, entry):
        data = b"".join(self.img[self.caddr(c):self.caddr(c) + self.csz] for c in self.chain(entry["clus"]))
        return bytes(data[:entry["size"]])

    def write(self, entry, data):
        """Zastępuje zawartość pliku; dokłada lub zwalnia klastry w razie potrzeby."""
        old = self.chain(entry["clus"]) if entry["clus"] else []
        need = max(1, (len(data) + self.csz - 1) // self.csz)
        chain = old[:need]
        for c in old[need:]:
            self.set_fat(c, 0)
        c = 2
        while len(chain) < need:
            while self.fat(c) != 0:
                c += 1
                if c > self.clusters + 1:
                    raise ValueError("brak wolnego miejsca w FAT")
            chain.append(c)
            self.set_fat(c, 0xFFFF)   # rezerwacja
            c += 1
        for a, b in zip(chain, chain[1:]):
            self.set_fat(a, b)
        self.set_fat(chain[-1], 0xFFFF)
        padded = data + b"\0" * (need * self.csz - len(data))
        for i, cl in enumerate(chain):
            self.img[self.caddr(cl):self.caddr(cl) + self.csz] = padded[i * self.csz:(i + 1) * self.csz]
        struct.pack_into("<H", self.img, entry["addr"] + 26, chain[0])
        struct.pack_into("<I", self.img, entry["addr"] + 28, len(data))
        entry.update(clus=chain[0], size=len(data))

    def rename_lfn(self, entry, new_name):
        """Nowa nazwa długa w tych samych wpisach LFN (alias 8.3 i suma kontrolna zostają)."""
        slots = sorted(entry["lfn"])           # kolejność fizyczna: pierwszy wpis = ostatni fragment
        if not slots:
            raise ValueError(f"plik {entry['name']} nie ma nazwy długiej")
        units = list(new_name.encode("utf-16le"))
        chars = [units[i] | units[i + 1] << 8 for i in range(0, len(units), 2)]
        if not (len(slots) - 1) * 13 < len(chars) <= len(slots) * 13:
            raise ValueError(f"nazwa {new_name!r} wymaga innej liczby wpisów LFN niż {entry['name']!r}")
        if len(chars) < len(slots) * 13:
            chars += [0x0000] + [0xFFFF] * (len(slots) * 13 - len(chars) - 1)
        checksum = self.img[slots[0] + 13]
        for i, a in enumerate(slots):
            seq = len(slots) - i
            part = chars[(seq - 1) * 13:seq * 13]
            e = bytearray(32)
            e[0] = seq | (0x40 if i == 0 else 0)
            e[11], e[13] = 0x0F, checksum
            for k, ch in enumerate(part):
                pos = 1 + 2 * k if k < 5 else 14 + 2 * (k - 5) if k < 11 else 28 + 2 * (k - 11)
                struct.pack_into("<H", e, pos, ch)
            self.img[a:a + 32] = e
        entry["name"] = new_name


def load_svg2logo():
    path = ROOT / "demo/sparksome/tools/svg2logo.py"
    spec = importlib.util.spec_from_file_location("svg2logo", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def make_thumbnail(original_bmp, svg_path):
    """BMP o wymiarach i nagłówku oryginału: granatowe tło, paski „coppera” i logo."""
    off = struct.unpack_from("<I", original_bmp, 10)[0]
    w, h, _planes, depth, comp = struct.unpack_from("<iiHHI", original_bmp, 18)
    if depth != 16 or comp != 3:
        raise ValueError("nieobsługiwany format miniatury")
    ah = abs(h)
    stride = (w * 2 + 3) & ~3
    img = [[(4 + y // 6, 8 + y // 4, 30 + y) for _x in range(w)] for y in range(ah)]
    for k, yb in enumerate((ah - 22, ah - 12)):
        for d in range(-4, 5):
            yy = yb + d
            if 0 <= yy < ah:
                lum = 1 - abs(d) / 5
                c = (int(6 * lum + 20), int((182 - k * 60) * lum), int(212 * lum + 30))
                img[yy] = [c] * w
    s2l = load_svg2logo()
    lw, lh, pix = s2l.render(Path(svg_path).read_text(encoding="utf-8"), w - 8)
    x0, y0 = (w - lw) // 2, max(2, (ah - lh) // 2 - 12)
    for y in range(lh):
        for x in range(lw):
            r, g, b, a = pix[y][x]
            if a > 0:
                br, bg, bb = img[y0 + y][x0 + x]
                img[y0 + y][x0 + x] = (r * a + br * (1 - a), g * a + bg * (1 - a), b * a + bb * (1 - a))
    return encode_thumbnail(original_bmp, img)


def read_bmp(path):
    """Wczytuje BMP 24 bpp albo 16 bpp (RGB565) do listy wierszy (r, g, b), od góry."""
    d = Path(path).read_bytes()
    off = struct.unpack_from("<I", d, 10)[0]
    w, h, _planes, depth = struct.unpack_from("<iiHH", d, 18)
    if depth not in (16, 24):
        raise ValueError(f"{path}: nieobsługiwana głębia {depth} bpp")
    stride = (w * depth // 8 + 3) & ~3
    rows = []
    for y in range(abs(h)):
        sy = abs(h) - 1 - y if h > 0 else y
        r = d[off + sy * stride:off + sy * stride + w * depth // 8]
        if depth == 24:
            rows.append([(r[3 * x + 2], r[3 * x + 1], r[3 * x]) for x in range(w)])
        else:
            rows.append([((v >> 11) << 3, (v >> 5 & 63) << 2, (v & 31) << 3)
                         for v in struct.unpack_from(f"<{w}H", r)])
    return w, abs(h), rows


def make_thumbnail_from_bmp(original_bmp, src_path):
    """Miniatura ze zrzutu ekranu: przycięcie do proporcji oryginału i uśrednianie pól."""
    w, h = struct.unpack_from("<ii", original_bmp, 18)
    ah = abs(h)
    sw, sh, src = read_bmp(src_path)
    cw = min(sw, sh * w // ah)                      # szerokość wycinka o proporcjach miniatury
    x0 = (sw - cw) // 2
    img = []
    for y in range(ah):
        ya, yb = y * sh // ah, max(y * sh // ah + 1, (y + 1) * sh // ah)
        row = []
        for x in range(w):
            xa, xb = x0 + x * cw // w, max(x0 + x * cw // w + 1, x0 + (x + 1) * cw // w)
            n, acc = 0, [0, 0, 0]
            for yy in range(ya, yb):
                for xx in range(xa, xb):
                    p = src[yy][xx]
                    acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2]; n += 1
            row.append((acc[0] / n, acc[1] / n, acc[2] / n))
        img.append(row)
    return encode_thumbnail(original_bmp, img)


def encode_thumbnail(original_bmp, img):
    """Zapisuje obraz (wiersze (r, g, b) od góry) w nagłówku i formacie oryginalnej miniatury."""
    off = struct.unpack_from("<I", original_bmp, 10)[0]
    w, h, _planes, depth, comp = struct.unpack_from("<iiHHI", original_bmp, 18)
    if depth != 16 or comp != 3:
        raise ValueError("nieobsługiwany format miniatury")
    ah = abs(h)
    stride = (w * 2 + 3) & ~3
    out = bytearray(original_bmp[:off])
    for row in range(ah):
        y = ah - 1 - row if h > 0 else row
        line = bytearray()
        for r, g, b in img[y]:
            line += struct.pack("<H", (int(r) >> 3) << 11 | (int(g) >> 2) << 5 | int(b) >> 3)
        out += line + b"\0" * (stride - len(line))
    struct.pack_into("<I", out, 2, len(out))
    return bytes(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--base", type=Path, default=ROOT / "u7_work.bin")
    ap.add_argument("--manifest", type=Path, default=ROOT / "dump/u7_1MHz.bin.sha256")
    ap.add_argument("--image", type=Path, required=True, help="obraz programu linkowany pod 0x38000000")
    ap.add_argument("--game", required=True, help="nazwa zastępowanej gry (jak w GameList.txt, bez .bin)")
    ap.add_argument("--name", help="nowa nazwa w menu i w plikach (ta sama liczba wpisów LFN)")
    ap.add_argument("--thumb-svg", type=Path, help="logo SVG do miniatury w menu")
    ap.add_argument("--thumb-bmp", type=Path, help="zrzut ekranu (BMP) do miniatury w menu")
    ap.add_argument("--resource-from", metavar="GRA",
                    help="skopiuj plik zasobów <GRA>.bin do zasobów zastępowanej gry (program-gość "
                         "uruchamia kod tej gry, który ładuje jej zasoby, patrz sdk)")
    ap.add_argument("--out", type=Path, required=True)
    o = ap.parse_args()

    if o.out.resolve().parent == (ROOT / "dump").resolve():
        raise SystemExit("Nie zapisuję do katalogu dump/")
    base = o.base.read_bytes()
    want = o.manifest.read_text().split()[0].lower()
    if hashlib.sha256(base).hexdigest() != want:
        raise SystemExit(f"SHA-256 {o.base} różni się od {o.manifest}")
    img = bytearray(base)
    fs = Fat16(img, FAT_OFFSET)

    program = o.image.read_bytes()
    reset = struct.unpack_from("<I", program)[0]
    if not 0x38000000 <= reset < 0x38000000 + len(program):
        raise SystemExit("Obraz nie zaczyna się wektorem resetu w 0x38000000+")

    # katalog GAMEn z daną grą
    game_dir, index = None, None
    for d in fs.listdir("YogaGameData"):
        if not d["name"].upper().startswith("GAME") or d["name"].upper() == "GAMECODE":
            continue
        lst = fs.read(fs.find(f"YogaGameData/{d['name']}/RESOURCE/GameList.txt")).decode("latin1").split("\r\n")
        names = [x[:-4] for x in lst if x]
        hit = [i for i, n in enumerate(names) if n.casefold() == o.game.casefold()]
        if hit:
            game_dir, index = d["name"], hit[0]
            break
    if game_dir is None:
        raise SystemExit(f"Nie znaleziono gry {o.game!r} w GameList.txt")
    res = f"YogaGameData/{game_dir}/RESOURCE"
    print(f"gra {o.game!r}: {game_dir}, pozycja {index + 1}")

    code = fs.find(f"YogaGameData/GAMECODE/code_{o.game}.bin.dfxz")
    old_size = code["size"]
    fs.write(code, pack_dfxz(program))
    assert unpack_dfxz(fs.read(code)) == program
    print(f"program: {len(program)} B -> {code['size']} B .dfxz (było {old_size} B)")

    if o.resource_from:
        src = None
        for d in fs.listdir("YogaGameData"):
            if d["name"].upper().startswith("GAME") and d["name"].upper() != "GAMECODE":
                for e in fs.listdir(f"YogaGameData/{d['name']}/RESOURCE"):
                    if e["name"].casefold() == f"{o.resource_from}.bin".casefold():
                        src = e
        dst = [e for e in fs.listdir(res) if e["name"].casefold() == f"{o.game}.bin".casefold()]
        if src is None or not dst:
            raise SystemExit(f"Brak pliku zasobów {o.resource_from}.bin albo {o.game}.bin")
        data = fs.read(src)
        fs.write(dst[0], data)
        print(f"zasoby: {dst[0]['name']} <- {src['name']} ({len(data)} B)")

    thumbs = [e for e in fs.listdir(res) if e["name"].casefold() == f"{o.game}.xmp".casefold()]
    if (o.thumb_svg or o.thumb_bmp) and thumbs:
        orig = unpack_dfxz(fs.read(thumbs[0]))
        bmp = make_thumbnail_from_bmp(orig, o.thumb_bmp) if o.thumb_bmp else make_thumbnail(orig, o.thumb_svg)
        fs.write(thumbs[0], pack_dfxz(bmp))
        print(f"miniatura: {thumbs[0]['name']} ({len(bmp)} B BMP)")

    if o.name:
        for e in fs.listdir(res):
            if e["name"].lower().startswith("gamelist") and e["name"].lower().endswith(".txt"):
                text = fs.read(e)
                lines = text.split(b"\r\n")
                n = 0
                for i, line in enumerate(lines):
                    if line:
                        if n == index:
                            lines[i] = o.name.encode("ascii") + b".bin"
                            break
                        n += 1
                fs.write(e, b"\r\n".join(lines))
        renames = [(code, f"code_{o.name}.bin.dfxz")]
        for e in fs.listdir(res):
            stem, dot, ext = e["name"].rpartition(".")
            if dot and stem.casefold() == o.game.casefold():
                renames.append((e, f"{o.name}.{ext}"))
        for e, new in renames:
            old = e["name"]
            fs.rename_lfn(e, new)
            print(f"nazwa: {old} -> {new}")

    o.out.parent.mkdir(parents=True, exist_ok=True)
    o.out.write_bytes(img)
    digest = hashlib.sha256(img).hexdigest()
    Path(str(o.out) + ".sha256").write_text(f"{digest}  {o.out.name}\n")
    print(f"zapisano {o.out} ({len(img)} B), SHA-256 {digest}")


if __name__ == "__main__":
    main()
