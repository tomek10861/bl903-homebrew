#!/usr/bin/env python3
"""Tabele dla efektów dema: sinus, bryła 3D, planeta, księżyc i galaktyka.
Użycie: mktables.py <wyjście.h>"""
import math
import sys

out = ['/* Wygenerowane przez mktables.py — nie edytować ręcznie. */',
       '#define SIN_N 1024',
       'static const short sintab[SIN_N] = {']
vals = [int(round(256 * math.sin(2 * math.pi * i / 1024))) for i in range(1024)]
out += [','.join(map(str, vals[k:k + 32])) + ',' for k in range(0, 1024, 32)]
out.append('};')
open(sys.argv[1], 'w').write('\n'.join(out) + '\n')

# ---------- bryła 3D: dwudziestościan z kolcami na ścianach („iskra”) ----------
phi = (1 + 5 ** 0.5) / 2
ico = []
for a in (-1, 1):
    for b in (-phi, phi):
        ico += [(0, a, b), (a, b, 0), (b, 0, a)]
ico = [tuple(c / math.sqrt(1 + phi * phi) for c in v) for v in ico]
n = len(ico)
edge = min(math.dist(ico[0], ico[q]) for q in range(1, n))
faces = [(i, j, k) for i in range(n) for j in range(i + 1, n) for k in range(j + 1, n)
         if all(abs(math.dist(ico[p], ico[q]) - edge) < 1e-6 for p, q in ((i, j), (j, k), (i, k)))]
assert len(faces) == 20
verts = list(ico)
tris = []
SPIKE = 1.75
for i, j, k in faces:
    c = [sum(ico[v][a] for v in (i, j, k)) / 3 for a in range(3)]
    l = math.sqrt(sum(x * x for x in c))
    verts.append(tuple(x / l * SPIKE for x in c))
    apex = len(verts) - 1
    for a, b in ((i, j), (j, k), (k, i)):
        p, q, r = verts[a], verts[b], verts[apex]
        u = [q[m] - p[m] for m in range(3)]
        w = [r[m] - p[m] for m in range(3)]
        nrm = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]]
        if sum(nrm[m] * (p[m] + q[m] + r[m]) for m in range(3)) < 0:   # normalna na zewnątrz
            a, b = b, a
            nrm = [-x for x in nrm]
        ln = math.sqrt(sum(x * x for x in nrm))
        tris.append((a, b, apex, *[int(round(x / ln * 256)) for x in nrm]))
S = 64
lines = [f'#define OBJ_NV {len(verts)}', f'#define OBJ_NT {len(tris)}',
         'static const short obj_v[OBJ_NV][3] = {']
lines += ['{%d,%d,%d},' % tuple(int(round(c * S)) for c in v) for v in verts]
lines += ['};', 'static const short obj_t[OBJ_NT][6] = {  /* a, b, c, normalna × 256 */']
lines += ['{%d,%d,%d,%d,%d,%d},' % t for t in tris]
lines.append('};')
with open(sys.argv[1], 'a') as f:
    f.write('\n'.join(lines) + '\n')


# ---------- planeta: tekstura (szum fraktalny zawijany w poziomie) ----------
import random
random.seed(2026)
TEXW, TEXH = 256, 128


def value_noise(cells_x, cells_y):
    g = [[random.random() for _ in range(cells_x)] for _ in range(cells_y + 1)]
    def f(x, y):                       # x, y w komórkach; x zawija się
        xi, yi = int(x), int(y)
        fx, fy = x - xi, y - yi
        fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
        a = g[yi][xi % cells_x]; b = g[yi][(xi + 1) % cells_x]
        c = g[min(yi + 1, cells_y)][xi % cells_x]; d = g[min(yi + 1, cells_y)][(xi + 1) % cells_x]
        return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy
    return f


octaves = [(value_noise(4 << k, 2 << k), 0.5 ** k, 4 << k, 2 << k) for k in range(5)]
tex = []
for y in range(TEXH):
    for x in range(TEXW):
        h = sum(w * fn(x * cx / TEXW, y * cy / TEXH) for fn, w, cx, cy in octaves) / 1.9375
        lat = abs(y - TEXH / 2) / (TEXH / 2)
        if lat > 0.82 - 0.1 * h:                       # czapy polarne
            idx = 56 + min(7, int((lat - 0.7) * 30))
        elif h < 0.56:                                  # ocean: 0..23
            idx = int(h / 0.56 * 23)
        else:                                           # ląd: 24..55
            idx = 24 + min(31, int((h - 0.56) / 0.25 * 31))
        tex.append(max(0, min(63, idx)))
lines = [f'#define PTEX_W {TEXW}', f'#define PTEX_H {TEXH}',
         'static const unsigned char planet_tex[PTEX_W * PTEX_H] = {']
lines += [','.join(map(str, tex[k:k + 64])) + ',' for k in range(0, len(tex), 64)]
lines.append('};')

# ---------- planeta: odwzorowanie sfery (u, v, cień) i atmosfera ----------
def sphere(R, rim, light):
    D = 2 * (R + rim) + 1
    us, vs, ss = [], [], []
    lx, ly, lz = light
    for y in range(D):
        for x in range(D):
            dx, dy = x - D // 2 + 0.5, y - D // 2 + 0.5
            r = math.hypot(dx, dy)
            if r < R:
                nz = math.sqrt(R * R - r * r)
                nx, ny, nz = dx / R, dy / R, nz / R
                lon = math.atan2(nx, nz)
                lat = math.asin(max(-1, min(1, ny)))
                us.append(int((lon / (2 * math.pi) + 0.5) * 256) & 255)
                vs.append(min(TEXH - 1, int((lat / math.pi + 0.5) * TEXH)))
                d = nx * lx + ny * ly + nz * lz
                ss.append(max(1, min(15, int(1 + 14 * max(0.0, d) ** 0.8))))
            elif r < R + rim:
                k = 1 - (r - R) / rim
                a = k * k * (0.35 + 0.65 * max(0.0, (dx * lx + dy * ly) / r))
                us.append(0); vs.append(0)
                ss.append(16 + max(0, min(15, int(a * 15))) if a > 0.03 else 255)
            else:
                us.append(0); vs.append(0); ss.append(255)
    return D, us, vs, ss


L = (-0.62, -0.42, 0.66)
n = math.sqrt(sum(c * c for c in L)); L = tuple(c / n for c in L)
D, us, vs, ss = sphere(62, 7, L)
lines += [f'#define PL_D {D}']
for name, data in (('pl_u', us), ('pl_v', vs), ('pl_s', ss)):
    lines.append(f'static const unsigned char {name}[PL_D * PL_D] = {{')
    lines += [','.join(map(str, data[k:k + 64])) + ',' for k in range(0, len(data), 64)]
    lines.append('};')

# ---------- księżyc: gotowe piksele RGB565 (0 = przezroczysty) ----------
MR = 11
MD = 2 * MR + 1
moon = []
crater = value_noise(6, 6)
for y in range(MD):
    for x in range(MD):
        dx, dy = x - MR, y - MR
        r = math.hypot(dx, dy)
        if r < MR:
            nz = math.sqrt(MR * MR - r * r)
            d = max(0.0, (dx * L[0] + dy * L[1] + nz * L[2]) / MR)
            g = (0.25 + 0.75 * d) * (150 + 80 * crater(x * 5 / MD, y * 5 / MD))
            g = int(min(255, g))
            c = (g >> 3) << 11 | (int(g * 0.97) >> 2) << 5 | (int(g * 0.92) >> 3)
            moon.append(c or 0x0821)
        else:
            moon.append(0)
lines += [f'#define MOON_D {MD}', 'static const unsigned short moon_px[MOON_D * MOON_D] = {']
lines += [','.join(f'0x{v:04x}' for v in moon[k:k + 23]) + ',' for k in range(0, len(moon), 23)]
lines.append('};')

# ---------- galaktyka: punkty spiralnych ramion ----------
gal = []
NG = 1200
for i in range(NG):
    if i < 220:                                         # zgrubienie centralne
        r = abs(random.gauss(0, 16))
        a = random.random() * 2 * math.pi
        z = random.gauss(0, 7)
        col = (255, 225, 170)
    else:
        arm = i % 2
        t = random.random() ** 0.8
        r = 14 + 106 * t
        a = arm * math.pi + r * 0.052 + random.gauss(0, 0.32 * (1.15 - t))
        z = random.gauss(0, 3 * (1.2 - t))
        col = (255, 140, 200) if random.random() < 0.06 else (120 + int(80 * (1 - t)), 170 + int(50 * (1 - t)), 255)
    x, y = r * math.cos(a), r * math.sin(a)
    b = 0.35 + 0.4 * random.random()
    c = tuple(int(v * b) for v in col)
    gal.append((max(-127, min(127, int(x))), max(-127, min(127, int(y))), max(-127, min(127, int(z))),
                (c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3))
lines += [f'#define GAL_N {NG}', 'static const signed char gal_p[GAL_N][3] = {']
lines += ['{%d,%d,%d},' % g[:3] for g in gal]
lines += ['};', 'static const unsigned short gal_c[GAL_N] = {']
lines += [','.join(f'0x{g[3]:04x}' for g in gal[k:k + 16]) + ',' for k in range(0, NG, 16)]
lines.append('};')

# poświata jądra (alfa 0..31, 40×40)
GD = 40
glow = []
for y in range(GD):
    for x in range(GD):
        r = math.hypot(x - GD / 2 + 0.5, y - GD / 2 + 0.5) / (GD / 2)
        glow.append(max(0, int(31 * (1 - r) ** 2.2)) if r < 1 else 0)
lines += [f'#define GLOW_D {GD}', 'static const unsigned char glow_a[GLOW_D * GLOW_D] = {']
lines += [','.join(map(str, glow[k:k + 40])) + ',' for k in range(0, len(glow), 40)]
lines.append('};')

with open(sys.argv[1], 'a') as f:
    f.write('\n'.join(lines) + '\n')
