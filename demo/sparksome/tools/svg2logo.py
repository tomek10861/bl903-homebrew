#!/usr/bin/env python3
"""Rasteryzuje proste logo SVG (ścieżki M/L/H/V/C/Z, absolutne) do nagłówka C.

Wynik: tablice RGB565 i alfa (0..255) dla każdego piksela. Kolor ciemnego tekstu
można podmienić (na ciemnym tle demo tekst jest jasny).
Użycie: svg2logo.py <plik.svg> <szerokość_px> <wyjście.h> [kolor_tekstu_hex]
"""
import re
import sys


def parse_paths(svg):
    out = []
    for m in re.finditer(r'<path\b([^>]*)>', svg):
        attrs = m.group(1)
        d = re.search(r'\bd="([^"]*)"', attrs)
        fill = re.search(r'\bfill="([^"]*)"', attrs)
        if d and fill and fill.group(1).startswith('#'):
            out.append((d.group(1), fill.group(1)))
    return out


def flatten(d, steps=12):
    toks = re.findall(r'[MLHVCZmlhvcz]|-?\d*\.?\d+(?:e-?\d+)?', d)
    polys, cur, i = [], [], 0
    x = y = sx = sy = 0.0
    cmd = None

    def num():
        nonlocal i
        v = float(toks[i]); i += 1
        return v
    while i < len(toks):
        t = toks[i]
        if t.isalpha():
            cmd = t; i += 1
            if cmd in 'Zz':
                if cur: polys.append(cur)
                cur = []; x, y = sx, sy
                continue
        if cmd.islower():
            raise SystemExit('obsługiwane są tylko polecenia absolutne')
        if cmd == 'M':
            if cur: polys.append(cur)
            x, y = num(), num(); sx, sy = x, y; cur = [(x, y)]; cmd = 'L'
        elif cmd == 'L':
            x, y = num(), num(); cur.append((x, y))
        elif cmd == 'H':
            x = num(); cur.append((x, y))
        elif cmd == 'V':
            y = num(); cur.append((x, y))
        elif cmd == 'C':
            x1, y1, x2, y2, x3, y3 = (num() for _ in range(6))
            for k in range(1, steps + 1):
                t_ = k / steps; u = 1 - t_
                cur.append((u**3*x + 3*u*u*t_*x1 + 3*u*t_*t_*x2 + t_**3*x3,
                            u**3*y + 3*u*u*t_*y1 + 3*u*t_*t_*y2 + t_**3*y3))
            x, y = x3, y3
    if cur: polys.append(cur)
    return polys


def coverage(polys, scale, w, h, ss=4):
    """Pokrycie piksela 0..1 (reguła even-odd, nadpróbkowanie ss×ss)."""
    edges = []
    for p in polys:
        for a, b in zip(p, p[1:] + p[:1]):
            if a[1] != b[1]:
                edges.append((a[0]*scale, a[1]*scale, b[0]*scale, b[1]*scale))
    acc = [[0]*w for _ in range(h)]
    for sy in range(h*ss):
        yy = (sy + 0.5) / ss
        xs = []
        for x0, y0, x1, y1 in edges:
            if (y0 <= yy < y1) or (y1 <= yy < y0):
                xs.append(x0 + (yy - y0) * (x1 - x0) / (y1 - y0))
        xs.sort()
        row = acc[sy // ss]
        for a, b in zip(xs[0::2], xs[1::2]):
            for sx in range(max(0, int(a*ss - 0.5)), min(w*ss, int(b*ss + 0.5) + 1)):
                cx = (sx + 0.5) / ss
                if a <= cx < b:
                    row[sx // ss] += 1
    return [[v / (ss*ss) for v in r] for r in acc]


def render(svg, width, text_color='F1F5F9'):
    """Zwraca (w, h, piksele) — piksel to (r, g, b, alfa 0..1)."""
    vb = [float(v) for v in re.search(r'viewBox="([^"]*)"', svg).group(1).split()]
    scale = width / vb[2]
    w, h = width, int(round(vb[3] * scale))
    pix = [[(0, 0, 0, 0.0)] * w for _ in range(h)]
    for d, fill in parse_paths(svg):
        col = fill.lstrip('#')
        if col.upper() == '111827':
            col = text_color
        r, g, b = (int(col[k:k+2], 16) for k in (0, 2, 4))
        cov = coverage(flatten(d), scale, w, h)
        for yy in range(h):
            for xx in range(w):
                c = cov[yy][xx]
                if c <= 0: continue
                pr, pg, pb, pa = pix[yy][xx]
                na = c + pa * (1 - c)
                pix[yy][xx] = ((r*c + pr*pa*(1-c)) / na, (g*c + pg*pa*(1-c)) / na,
                               (b*c + pb*pa*(1-c)) / na, na)
    return w, h, pix


def main():
    src, width, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    text_color = sys.argv[4] if len(sys.argv) > 4 else 'F1F5F9'
    w, h, pix = render(open(src, encoding='utf-8').read(), width, text_color)
    rgb, alpha = [], []
    for row in pix:
        for r, g, b, a in row:
            rgb.append((int(r) >> 3) << 11 | (int(g) >> 2) << 5 | int(b) >> 3)
            alpha.append(min(255, int(a * 255 + 0.5)))
    with open(out, 'w') as f:
        f.write('/* Wygenerowane przez svg2logo.py — nie edytować ręcznie. */\n')
        f.write(f'#define LOGO_W {w}\n#define LOGO_H {h}\n')
        f.write('static const unsigned short logo_rgb[LOGO_W * LOGO_H] = {\n')
        for k in range(0, len(rgb), 16):
            f.write(','.join(f'0x{v:04x}' for v in rgb[k:k+16]) + ',\n')
        f.write('};\nstatic const unsigned char logo_a[LOGO_W * LOGO_H] = {\n')
        for k in range(0, len(alpha), 24):
            f.write(','.join(str(v) for v in alpha[k:k+24]) + ',\n')
        f.write('};\n')
    # podgląd ASCII
    for yy in range(0, h, 2):
        print(''.join(' .:-=+*#%@'[min(9, int(pix[yy][xx][3]*9.99))] for xx in range(0, w, 2)))


if __name__ == '__main__':
    main()
