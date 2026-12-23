/*
 * SPARKSOME — spokojne demo „kosmiczne” dla konsoli BL-903 (TXW818, CK803).
 *
 * Program działa jako gość oryginalnej gry BIG EATER (sdk): jej SDK
 * inicjalizuje sprzęt płytki, potem demo przejmuje procesor. Rysuje do bufora
 * RGB565 320×240, który sdk/platform.c wysyła na panel tak jak SDK,
 * gra moduł MOD przez DAC z DMA (micromod) i czyta pad NES z rejestrów GPIOA. Działa samo; pad tylko dodaje efekty:
 *   lewo/prawo  poprzednia/następna scena     A       kometa (w NEON FLIGHT: strzał)
 *   góra/dół    tempo animacji                B       motyw kolorów
 *   SELECT      tryb logo                     START   muzyka wł./wył.
 *   SELECT+START albo przycisk menu (pin 41, w emulatorze F1) — powrót do menu
 *
 * Bezpieczeństwo (fotowrażliwość, WCAG 2.3): brak rozbłysków i migania, brak
 * szybkich zmian jasności dużych obszarów; sceny przechodzą przez płynne
 * ściemnienie (ok. 0,7 s w każdą stronę), a ruch jest powolny.
 *
 * Zegary, piny, panel LCD i DAC konfiguruje SDK gospodarza (patrz sdk).
 */
#include <stdint.h>
#include "platform.h"
#include "micromod.h"
#include "font8x8_basic.h"
#include "logo.h"
#include "tables.h"
#include "music.h"

#define W 320
#define H 240
#define LW 160                      /* tło liczone w połowie rozdzielczości */
#define LH 120
#define NEB_W 320                   /* szerokość zawijanej mgławicy (w pikselach połówkowych) */
#define FRAME_MS 40                 /* 25 klatek/s: ruch jest powolny */
#define SCENE_MS 15360              /* 2 wzorce muzyki: 2 × 64 wiersze × 120 ms */
#define FADE_MS 700
#define MIX_MAX 1024

/* ---------- drobne funkcje biblioteczne (gcc może je wołać) ---------- */
void *memset(void *d, int c, unsigned n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, unsigned n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }

/* ---------- stan ---------- */
static uint16_t fb[2][W * H] __attribute__((aligned(8)));
static uint32_t neb[LH * NEB_W];        /* mgławica: każdy piksel podwojony (dwa RGB565 w słowie) */
static short aud_mix[MIX_MAX * 2];
static volatile int music_on = 1;
static uint32_t rng = 0x5EED1234u;

static int theme, logo_mode, speed = 2, scene;
static uint32_t vt;                             /* czas wirtualny animacji (ms × tempo / 2) */
static int want_shot;                           /* przycisk A w NEON FLIGHT */

static inline uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static inline int isin(int a) { return sintab[a & (SIN_N - 1)]; }      /* ±256 */
static inline int icos(int a) { return sintab[(a + SIN_N / 4) & (SIN_N - 1)]; }
static inline int clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static inline uint16_t rgb(int r, int g, int b)
{
    return (uint16_t)((clamp8(r) >> 3) << 11 | (clamp8(g) >> 2) << 5 | clamp8(b) >> 3);
}
/* mieszanie RGB565, a = 0..32 */
static inline uint16_t blend(uint16_t fg, uint16_t bg, uint32_t a)
{
    uint32_t f = (fg | (uint32_t)fg << 16) & 0x07E0F81Fu, b = (bg | (uint32_t)bg << 16) & 0x07E0F81Fu;
    uint32_t r = ((((f - b) * a) >> 5) + b) & 0x07E0F81Fu;
    return (uint16_t)(r | r >> 16);
}
static inline uint16_t add565(uint16_t a, uint16_t b)
{
    uint32_t r = (a & 0xF800) + (b & 0xF800), g = (a & 0x07E0) + (b & 0x07E0), bl = (a & 0x1F) + (b & 0x1F);
    if (r > 0xF800) r = 0xF800; if (g > 0x07E0) g = 0x07E0; if (bl > 0x1F) bl = 0x1F;
    return (uint16_t)(r | g | bl);
}

/* ---------- motywy kolorów ---------- */
typedef struct { uint8_t r, g, b; } C3;
typedef struct {
    C3 neb[3];          /* mgławica: ciemne odcienie */
    C3 terr[5];         /* planeta: głęboki ocean, płycizna, niziny, wyżyny, lód */
    C3 atmo;            /* atmosfera */
    C3 accent;          /* scroller, kryształ */
} Theme;
static const Theme themes[4] = {
    { {{40, 10, 70}, {10, 40, 90}, {70, 30, 90}},  {{8, 30, 90}, {30, 120, 170}, {50, 120, 50}, {150, 130, 80}, {235, 240, 250}},
      {110, 180, 255}, {6, 182, 212} },                                         /* błękitny (Ziemia) */
    { {{60, 25, 15}, {20, 45, 55}, {70, 40, 20}},  {{60, 30, 25}, {110, 60, 40}, {170, 90, 50}, {210, 150, 100}, {245, 230, 220}},
      {240, 170, 120}, {250, 170, 70} },                                        /* rdzawy (Mars) */
    { {{10, 45, 60}, {15, 25, 70}, {30, 60, 70}},  {{40, 80, 120}, {90, 150, 190}, {170, 200, 220}, {210, 225, 240}, {250, 252, 255}},
      {170, 230, 255}, {150, 220, 255} },                                       /* lodowy */
    { {{55, 15, 60}, {25, 15, 70}, {70, 20, 50}},  {{60, 30, 100}, {120, 70, 160}, {200, 110, 170}, {240, 170, 200}, {255, 235, 245}},
      {255, 160, 230}, {255, 140, 210} },                                       /* fioletowy */
};
static uint16_t pcol[16][64];           /* planeta: [cień][typ terenu] */
static uint16_t cloudc[16];             /* chmury: [cień] */
static uint16_t atmo_c, accent_c, accent_soft;
static uint16_t crystal_pal[64];

static C3 mix3(C3 a, C3 b, int f, int n)
{
    C3 c = { (uint8_t)(a.r + (b.r - a.r) * f / n), (uint8_t)(a.g + (b.g - a.g) * f / n), (uint8_t)(a.b + (b.b - a.b) * f / n) };
    return c;
}

static void make_nebula(const Theme *th)
{
    /* suma okresowych sinusów (okres NEB_W w poziomie): miękkie, ciemne obłoki */
    for (int y = 0; y < LH; y++)
        for (int x = 0; x < NEB_W; x++) {
            int a = x * SIN_N / NEB_W;
            int v1 = isin(a * 2 + isin(y * 9) / 3) + isin(y * 7 + a * 3) / 2 + isin(a * 5 + y * 13) / 4;
            int v2 = isin(a * 3 - y * 5 + 300) + isin(a + y * 11) / 2;
            int d1 = v1 < 0 ? 0 : v1, d2 = v2 < 0 ? 0 : v2;          /* 0..~450 */
            int r = th->neb[0].r * d1 / 400 + th->neb[1].r * d2 / 400 + th->neb[2].r * (d1 * d2 >> 8) / 500;
            int g = th->neb[0].g * d1 / 400 + th->neb[1].g * d2 / 400 + th->neb[2].g * (d1 * d2 >> 8) / 500;
            int b = th->neb[0].b * d1 / 400 + th->neb[1].b * d2 / 400 + th->neb[2].b * (d1 * d2 >> 8) / 500;
            uint32_t c = rgb((r + 2) * 7 / 8, (g + 3) * 7 / 8, (b + 8) * 7 / 8);
            neb[y * NEB_W + x] = c | c << 16;
        }
}

static void make_theme(void)
{
    const Theme *th = &themes[theme];
    for (int s = 0; s < 16; s++)
        for (int i = 0; i < 64; i++) {
            C3 c;
            if (i < 24) c = mix3(th->terr[0], th->terr[1], i, 23);
            else if (i < 56) c = mix3(th->terr[2], th->terr[3], i - 24, 31);
            else c = th->terr[4];
            int k = 18 + s * 238 / 15;                          /* oświetlenie: noc nie jest całkiem czarna */
            pcol[s][i] = rgb(c.r * k >> 8, c.g * k >> 8, (c.b * k >> 8) + 4);
        }
    for (int s = 0; s < 16; s++) { int k = 20 + s * 225 / 15; cloudc[s] = rgb(k, k, k + 6); }
    atmo_c = rgb(th->atmo.r, th->atmo.g, th->atmo.b);
    accent_c = rgb(th->accent.r, th->accent.g, th->accent.b);
    accent_soft = rgb(th->accent.r / 2 + 100, th->accent.g / 2 + 100, th->accent.b / 2 + 110);
    for (int i = 0; i < 64; i++)
        crystal_pal[i] = rgb(20 + th->accent.r * i / 70 + i, 20 + th->accent.g * i / 70 + i, 30 + th->accent.b * i / 70 + i);
    make_nebula(th);
}

/* ---------- audio: wołane z przerwania DAC (sdk/platform.c) ---------- */
static void audio_cb(int16_t *dst, int n)
{
    if (n > MIX_MAX) n = MIX_MAX;
    if (!music_on) { for (int i = 0; i < n; i++) dst[i] = 0; return; }
    for (int i = 0; i < n * 2; i++) aud_mix[i] = 0;
    micromod_get_audio(aud_mix, n);
    for (int i = 0; i < n; i++) dst[i] = (int16_t)((aud_mix[2 * i] + aud_mix[2 * i + 1]) >> 1);
}

/* ---------- prymitywy ---------- */
static inline void pset(uint16_t *f, int x, int y, uint16_t c)
{
    if ((unsigned)x < W && (unsigned)y < H) f[y * W + x] = c;
}
static inline void padd(uint16_t *f, int x, int y, uint16_t c)
{
    if ((unsigned)x < W && (unsigned)y < H) f[y * W + x] = add565(f[y * W + x], c);
}
static void text8(uint16_t *f, int x, int y, const char *s, uint16_t c)
{
    for (; *s; s++, x += 8) {
        const char *g = font8x8_basic[(unsigned char)*s & 127];
        for (int r = 0; r < 8; r++)
            for (int k = 0; k < 8; k++)
                if (g[r] >> k & 1) pset(f, x + k, y + r, c);
    }
}
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }

/* ściemnienie całej klatki do k/16 jasności (k = 0..15), po dwa piksele naraz */
static void dim_frame(uint16_t *f, int k)
{
    uint32_t m8 = k & 8 ? 0x7BEF7BEFu : 0, m4 = k & 4 ? 0x39E739E7u : 0,
             m2 = k & 2 ? 0x18E318E3u : 0, m1 = k & 1 ? 0x08610861u : 0;
    uint32_t *p = (uint32_t *)f;
    for (int i = 0; i < W * H / 2; i++) {
        uint32_t v = p[i];
        p[i] = ((v >> 1) & m8) + ((v >> 2) & m4) + ((v >> 3) & m2) + ((v >> 4) & m1);
    }
}

/* tło: mgławica przewijana powoli w poziomie (dwa odcinki zamiast zawijania w pętli) */
static void backdrop(uint16_t *f, int scroll)
{
    scroll %= NEB_W; if (scroll < 0) scroll += NEB_W;
    int n1 = NEB_W - scroll < LW ? NEB_W - scroll : LW;
    for (int y = 0; y < LH; y++) {
        const uint32_t *src = neb + y * NEB_W + scroll;
        uint32_t *a = (uint32_t *)(f + y * 2 * W), *b = a + W / 2;
        int x = 0;
        for (; x < n1; x++) { uint32_t c = src[x]; a[x] = c; b[x] = c; }
        src -= NEB_W;
        for (; x < LW; x++) { uint32_t c = src[x]; a[x] = c; b[x] = c; }
    }
}

static void clear_frame(uint16_t *f, uint16_t c)
{
    uint32_t cc = c | (uint32_t)c << 16, *p = (uint32_t *)f;
    for (int i = 0; i < W * H / 2; i += 4) { p[i] = cc; p[i + 1] = cc; p[i + 2] = cc; p[i + 3] = cc; }
}

/* ---------- gwiazdy ---------- */
#define NFIX 220                         /* gwiazdy tła w trzech warstwach paralaksy */
static int16_t fx[NFIX], fy[NFIX];
static uint8_t fphase[NFIX];
static void make_stars(void)
{
    for (int i = 0; i < NFIX; i++) { fx[i] = (int16_t)(rnd() % (W * 4)); fy[i] = (int16_t)(rnd() % H); fphase[i] = (uint8_t)rnd(); }
}
static void parallax_stars(uint16_t *f, uint32_t t, int drift)
{
    for (int i = 0; i < NFIX; i++) {
        int layer = i % 3;                                   /* 0 daleko, 2 blisko */
        int x = (fx[i] - (int)(t * (uint32_t)drift * (uint32_t)(layer + 1) / 256)) % W;
        if (x < 0) x += W;
        /* łagodne migotanie: zmiana jasności o ±20 z okresem kilku sekund */
        int tw = isin((int)(t / 6) + fphase[i] * 4) / 13;
        int l = 70 + layer * 60 + tw;
        uint16_t c = rgb(l, l, l + 25);
        pset(f, x, fy[i], c);
        if (layer == 2 && (i & 7) == 0) { padd(f, x + 1, fy[i], rgb(l / 3, l / 3, l / 2)); padd(f, x - 1, fy[i], rgb(l / 3, l / 3, l / 2)); }
    }
}

/* ---------- sceny ---------- */
static void scene_deepspace(uint16_t *f, uint32_t t)
{
    backdrop(f, (int)(t / 60));
    parallax_stars(f, t, 3);
}

static void draw_moon(uint16_t *f, int cx, int cy)
{
    for (int y = 0; y < MOON_D; y++)
        for (int x = 0; x < MOON_D; x++) {
            uint16_t c = moon_px[y * MOON_D + x];
            if (c) pset(f, cx - MOON_D / 2 + x, cy - MOON_D / 2 + y, c);
        }
}

static void draw_planet(uint16_t *f, int cx, int cy, uint32_t t)
{
    int rot = (int)(t / 90);                                  /* pełny obrót ≈ 23 s */
    int crot = (int)(t / 60);                                 /* chmury nieco szybciej */
    int x0 = cx - PL_D / 2, y0 = cy - PL_D / 2;
    for (int y = 0; y < PL_D; y++) {
        int yy = y0 + y;
        if ((unsigned)yy >= H) continue;
        const uint8_t *ps = pl_s + y * PL_D, *pu = pl_u + y * PL_D, *pv = pl_v + y * PL_D;
        uint16_t *dst = f + yy * W + x0;
        for (int x = 0; x < PL_D; x++) {
            int s = ps[x];
            if (s == 255 || (unsigned)(x0 + x) >= W) continue;
            if (s < 16) {
                uint16_t c = pcol[s][planet_tex[pv[x] * PTEX_W + ((pu[x] + rot) & 255)]];
                /* chmury: ta sama tekstura przesunięta i odwrócona, tylko najwyższe wartości */
                int cl = planet_tex[(PTEX_H - 1 - pv[x]) * PTEX_W + ((pu[x] * 2 + crot) & 255)];
                if (cl > 36 && cl < 56) c = blend(cloudc[s], c, (uint32_t)(cl - 36));
                dst[x] = c;
            }
            else dst[x] = blend(atmo_c, dst[x], (uint32_t)(s - 16) * 2);   /* poświata atmosfery */
        }
    }
}

static void scene_planet(uint16_t *f, uint32_t t)
{
    backdrop(f, (int)(t / 80));
    parallax_stars(f, t, 1);
    int cx = W / 2, cy = 138;
    int a = (int)(t / 45);                                    /* orbita księżyca ≈ 46 s */
    int mx = cx + icos(a) * 118 / 256, my = cy - 8 + isin(a) * 26 / 256;
    int behind = isin(a) < 0;
    if (behind) draw_moon(f, mx, my);
    draw_planet(f, cx, cy, t);
    if (!behind) draw_moon(f, mx, my);
}

static void draw_neon_ship(uint16_t *f, int cx, int cy, int fx, int fy, int s, uint32_t t, int cyan);
static int isqrt(int v);
/* statek przelatuje po elipsie nad galaktyką, dziobem w kierunku lotu */
static void galaxy_ship(uint16_t *f, uint32_t t)
{
    int p = (int)(t / 30) + 600;                                  /* okrążenie ≈ 31 s */
    int x = W / 2 + icos(p) * 120 / 256, y = 128 + isin(p) * 52 / 256;
    int vx = -isin(p) * 120 / 16, vy = icos(p) * 52 / 16;         /* pochodna toru */
    int len = isqrt(vx * vx + vy * vy);
    if (!len) len = 1;
    draw_neon_ship(f, x, y, vx * 256 / len, vy * 256 / len, 200 + isin(p) * 50 / 256, t, 0);
}

static void scene_galaxy(uint16_t *f, uint32_t t)
{
    clear_frame(f, rgb(2, 3, 10));
    parallax_stars(f, t, 1);
    int spin = (int)(t / 40), tilt = 150 + isin((int)(t / 30)) * 30 / 256;
    int cs = icos(spin), sn = isin(spin), ct = icos(tilt), st = isin(tilt);
    int cx = W / 2, cy = 128;
    for (int i = 0; i < GAL_N; i++) {
        int x = gal_p[i][0], y = gal_p[i][1], z = gal_p[i][2];
        int x1 = (x * cs - y * sn) >> 8, y1 = (x * sn + y * cs) >> 8;
        int y2 = (y1 * ct - z * st) >> 8, z2 = (y1 * st + z * ct) >> 8;
        int d = 320 + z2;
        padd(f, cx + x1 * 480 / d, cy + y2 * 480 / d, gal_c[i]);
    }
    uint16_t warm = rgb(255, 220, 170);
    for (int y = 0; y < GLOW_D; y++)
        for (int x = 0; x < GLOW_D; x++) {
            int al = glow_a[y * GLOW_D + x];
            if (al) padd(f, cx - GLOW_D / 2 + x, cy - GLOW_D / 2 + y, blend(warm, 0, (uint32_t)al * 3 / 4));
        }
    galaxy_ship(f, t);
}

/* bryła 3D: wypełnione, cieniowane wielokąty */
static void tri_fill(uint16_t *f, int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c)
{
    int t;
    if (y1 < y0) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y2 < y0) { t = y0; y0 = y2; y2 = t; t = x0; x0 = x2; x2 = t; }
    if (y2 < y1) { t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
    if (y2 == y0 || y2 < 0 || y0 >= H) return;
    int dl = ((x2 - x0) << 16) / (y2 - y0);                 /* długa krawędź 0→2 */
    for (int half = 0; half < 2; half++) {
        int ya = half ? y1 : y0, yb = half ? y2 : y1;
        if (yb == ya) continue;
        int xs = half ? x1 : x0, ds = ((half ? x2 - x1 : x1 - x0) << 16) / (yb - ya);
        int y = ya < 0 ? 0 : ya, ye = yb > H ? H : yb;
        int32_t xl = (x0 << 16) + dl * (y - y0) + 0x8000, xr = (xs << 16) + ds * (y - ya) + 0x8000;
        for (; y < ye; y++, xl += dl, xr += ds) {
            int a = xl >> 16, b = xr >> 16;
            if (a > b) { t = a; a = b; b = t; }
            if (a < 0) a = 0; if (b > W) b = W;
            uint16_t *p = f + y * W;
            for (int x = a; x < b; x++) p[x] = c;
        }
    }
}

static void scene_crystal(uint16_t *f, uint32_t t)
{
    static int px[OBJ_NV], py[OBJ_NV], pz[OBJ_NV];
    static int16_t order[OBJ_NT], depth[OBJ_NT], shade[OBJ_NT];
    backdrop(f, (int)(t / 60));
    parallax_stars(f, t, 2);
    int ax = (int)(t / 21), ay = (int)(t / 15), az = (int)(t / 33);
    int cx = icos(ax), sxn = isin(ax), cy = icos(ay), syn = isin(ay), cz = icos(az), szn = isin(az);
    int ox = W / 2 + isin((int)(t / 18)) * 20 / 256, oy = H / 2 + 16 + isin((int)(t / 24)) * 8 / 256;
    /* obrót wierzchołków i normalnych: X, potem Y, potem Z */
#define ROT(X, Y, Z, RX, RY, RZ) do { \
        int y1_ = ((Y) * cx - (Z) * sxn) >> 8, z1_ = ((Y) * sxn + (Z) * cx) >> 8; \
        int x2_ = ((X) * cy + z1_ * syn) >> 8, z2_ = (-(X) * syn + z1_ * cy) >> 8; \
        RX = (x2_ * cz - y1_ * szn) >> 8; RY = (x2_ * szn + y1_ * cz) >> 8; RZ = z2_; } while (0)
    for (int i = 0; i < OBJ_NV; i++) {
        int rx, ry, rz;
        ROT(obj_v[i][0], obj_v[i][1], obj_v[i][2], rx, ry, rz);
        int d = 300 + rz;
        px[i] = ox + rx * 230 / d; py[i] = oy + ry * 230 / d; pz[i] = rz;
    }
    int n = 0;
    for (int k = 0; k < OBJ_NT; k++) {
        const short *tr = obj_t[k];
        int a = tr[0], b = tr[1], c = tr[2];
        int cross = (px[b] - px[a]) * (py[c] - py[a]) - (py[b] - py[a]) * (px[c] - px[a]);
        if (cross >= 0) continue;                            /* tylna ściana */
        int nx, ny, nz;
        ROT(tr[3], tr[4], tr[5], nx, ny, nz);
        int l = (-nx * 90 - ny * 150 - nz * 180) >> 8;       /* światło z lewej-góry-przodu */
        if (l < 0) l = 0;
        shade[k] = (int16_t)l;
        depth[k] = (int16_t)(pz[a] + pz[b] + pz[c]);
        int j = n++;                                         /* sortowanie przez wstawianie: od najdalszych */
        while (j > 0 && depth[order[j - 1]] < depth[k]) { order[j] = order[j - 1]; j--; }
        order[j] = (int16_t)k;
    }
    for (int i = 0; i < n; i++) {
        int k = order[i], li = 8 + shade[k] * 55 / 256;
        if (li > 63) li = 63;
        tri_fill(f, px[obj_t[k][0]], py[obj_t[k][0]], px[obj_t[k][1]], py[obj_t[k][1]],
                 px[obj_t[k][2]], py[obj_t[k][2]], crystal_pal[li]);
    }
#undef ROT
}

/* ---------- neonowy statek (widok z góry, świecący kontur) ---------- */
static void line_add(uint16_t *f, int x0, int y0, int x1, int y1, uint16_t c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sxs = x0 < x1 ? 1 : -1, sys = y0 < y1 ? 1 : -1, err = dx + dy;
    for (int n = 0; n < 1024; n++) {
        padd(f, x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sxs; }
        if (e2 <= dx) { err += dx; y0 += sys; }
    }
}
/* linia neonowa: miękka poświata dookoła i jasny rdzeń */
static void neon_line(uint16_t *f, int x0, int y0, int x1, int y1, uint16_t glow, uint16_t core)
{
    line_add(f, x0 - 1, y0, x1 - 1, y1, glow); line_add(f, x0 + 1, y0, x1 + 1, y1, glow);
    line_add(f, x0, y0 - 1, x1, y1 - 1, glow); line_add(f, x0, y0 + 1, x1, y1 + 1, glow);
    line_add(f, x0, y0, x1, y1, core);
}

/* kontur myśliwca (własny projekt), dziób w górę (-y); prawa połowa, lewa jest lustrzana */
static const int8_t ship_half[][2] = {
    {0, -30}, {3, -21}, {4, -11}, {7, -5}, {8, 3}, {25, 13}, {25, 18}, {9, 16},
    {8, 22}, {13, 28}, {13, 31}, {4, 28}, {0, 30},
};
#define SHIP_HN (int)(sizeof ship_half / sizeof ship_half[0])
static const int8_t ship_detail[][4] = {      /* linie wewnętrzne: kabina, skrzydła, silniki */
    {0, -19, 3, -11}, {3, -11, 0, -6}, {0, -6, -3, -11}, {-3, -11, 0, -19},
    {8, 3, 8, 16}, {-8, 3, -8, 16}, {4, -2, 4, 24}, {-4, -2, -4, 24},
};

/* rysuje statek w (cx, cy); (fx, fy) = kierunek dzioba × 256; s = skala × 256 */
static void draw_neon_ship(uint16_t *f, int cx, int cy, int fx, int fy, int s, uint32_t t, int cyan)
{
    int rx = -fy, ry = fx;                                   /* wektor „w prawo” statku */
#define TX(X, Y) (cx + (((X) * rx - (Y) * fx) >> 8) * s / 256)
#define TY(X, Y) (cy + (((X) * ry - (Y) * fy) >> 8) * s / 256)
    /* płomienie silników: długość zmienia się powoli (bez migotania) */
    int flen = 9 + isin((int)(t / 9)) * 3 / 256;
    for (int side = -1; side <= 1; side += 2) {
        int ex = side * 4;
        for (int k = -2; k <= 2; k++) {
            int len = flen - (k < 0 ? -k : k) * 2;
            uint16_t c = k ? rgb(70, 30, 0) : rgb(110, 70, 10);
            line_add(f, TX(ex + k / 2, 29), TY(ex + k / 2, 29), TX(ex, 29 + len), TY(ex, 29 + len), c);
        }
        line_add(f, TX(ex, 29), TY(ex, 29), TX(ex, 29 + flen / 2), TY(ex, 29 + flen / 2), rgb(120, 110, 60));
    }
    uint16_t glow = cyan ? rgb(0, 40, 60) : rgb(0, 60, 20), core = cyan ? rgb(110, 220, 255) : rgb(120, 255, 150);
    for (int m = -1; m <= 1; m += 2)
        for (int i = 0; i + 1 < SHIP_HN; i++) {
            int x0 = ship_half[i][0] * m, y0 = ship_half[i][1], x1 = ship_half[i + 1][0] * m, y1 = ship_half[i + 1][1];
            neon_line(f, TX(x0, y0), TY(x0, y0), TX(x1, y1), TY(x1, y1), glow, core);
        }
    uint16_t dglow = cyan ? rgb(0, 20, 30) : rgb(0, 30, 12), dcore = cyan ? rgb(40, 110, 150) : rgb(50, 140, 80);
    for (unsigned i = 0; i < sizeof ship_detail / sizeof ship_detail[0]; i++) {
        const int8_t *d = ship_detail[i];
        neon_line(f, TX(d[0], d[1]), TY(d[0], d[1]), TX(d[2], d[3]), TY(d[2], d[3]), dglow, dcore);
    }
#undef TX
#undef TY
}

static int isqrt(int v) { int r = 0, b = 1 << 28; while (b > v) b >>= 2; while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return r; }

/* neonowa gwiazdka (kontur pięcioramienny) */
static void neon_star(uint16_t *f, int cx, int cy, int r, int a)
{
    int px[10], py[10];
    for (int i = 0; i < 10; i++) {
        int rr = i & 1 ? r * 2 / 5 : r, an = a + i * SIN_N / 10 - SIN_N / 4;
        px[i] = cx + icos(an) * rr / 256; py[i] = cy + isin(an) * rr / 256;
    }
    for (int i = 0; i < 10; i++)
        neon_line(f, px[i], py[i], px[(i + 1) % 10], py[(i + 1) % 10], rgb(60, 40, 0), rgb(255, 210, 80));
}

/* NEON FLIGHT: pionowa „strzelanka” — siatka, gwiazdy i statek, który spokojnie strzela */
#define NSHOT 8
#define NPICK 4
static struct { int x, y; } shot[NSHOT];
static struct { int x, y, a, v; } pick[NPICK];
static uint32_t next_shot;
static void scene_neonflight(uint16_t *f, uint32_t t)
{
    clear_frame(f, rgb(2, 4, 8));
    int gy = (int)(t / 40) % 32;
    uint16_t gc = rgb(0, 34, 18);
    for (int x = 8; x < W; x += 32) for (int y = 0; y < H; y++) f[y * W + x] = gc;
    for (int y = gy; y < H; y += 32) { uint16_t *p = f + y * W; for (int x = 0; x < W; x++) p[x] = gc; }
    for (int i = 0; i < NFIX; i++) {                              /* gwiazdy płyną w dół (paralaksa) */
        int layer = i % 3;
        int y = (fy[i] + (int)(t * (uint32_t)(layer + 1) / 48)) % H;
        int l = 60 + layer * 60;
        pset(f, fx[i] % W, y, rgb(l, l, l + 30));
    }
    for (int i = 0; i < NPICK; i++) {                             /* neonowe gwiazdki */
        if (!pick[i].v) { pick[i].x = 30 + (int)(rnd() % (W - 60)); pick[i].y = -20 - (int)(rnd() % 200); pick[i].a = (int)(rnd() % SIN_N); pick[i].v = 1; }
        pick[i].y += 1;
        pick[i].a += 6;
        if (pick[i].y > H + 20) pick[i].v = 0;
        else neon_star(f, pick[i].x, pick[i].y, 8, pick[i].a);
    }
    for (int k = -1; k <= 1; k++)                                 /* szyk cyjanowych statków u góry */
        draw_neon_ship(f, W / 2 + k * 90 + isin((int)(t / 20) + k * 200) * 14 / 256,
                       96 + (k ? 0 : -10) + isin((int)(t / 26) + k * 300) * 5 / 256, 0, 256, 170, t, 1);
    int sxp = W / 2 + isin((int)(t / 14)) * 70 / 256, syp = 160 + isin((int)(t / 23)) * 6 / 256;
    if ((int)(ms - next_shot) >= 0 || want_shot) {                /* strzał co ~1,5 s albo przycisk A */
        for (int i = 0; i < NSHOT; i++) if (!shot[i].y) { shot[i].x = sxp; shot[i].y = syp - 32; break; }
        next_shot = ms + 1500; want_shot = 0;
    }
    for (int i = 0; i < NSHOT; i++) {
        if (!shot[i].y) continue;
        shot[i].y -= 6;
        if (shot[i].y < -12) { shot[i].y = 0; continue; }
        neon_line(f, shot[i].x, shot[i].y, shot[i].x, shot[i].y + 8, rgb(0, 60, 20), rgb(140, 255, 160));
    }
    int tilt = icos((int)(t / 14)) * 40 / 256;                    /* lekki skręt w stronę ruchu */
    int len = isqrt(tilt * tilt + 256 * 256);
    draw_neon_ship(f, sxp, syp, tilt * 256 / len, -256 * 256 / len, 300, t, 0);
}

typedef void (*SceneFn)(uint16_t *, uint32_t);
static const SceneFn scenes[] = { scene_deepspace, scene_planet, scene_galaxy, scene_crystal, scene_neonflight };
static const char *const scene_names[] = { "DEEP SPACE", "PLANET", "GALAXY", "CRYSTAL", "NEON FLIGHT" };
#define NSCENES 5

/* ---------- komety ---------- */
#define NCOMET 4
static struct { int x, y, vx, vy, life; } comet[NCOMET];
static void spawn_comet(void)
{
    for (int i = 0; i < NCOMET; i++) {
        if (comet[i].life > 0) continue;
        int left = rnd() & 1;
        comet[i].x = (int)(left ? rnd() % 120 : 200 + rnd() % 120) << 8;
        comet[i].y = (int)(rnd() % 60) << 8;
        comet[i].vx = (left ? 1 : -1) * (int)(300 + rnd() % 200);
        comet[i].vy = 120 + (int)(rnd() % 120);
        comet[i].life = 90;
        return;
    }
}
static void draw_comets(uint16_t *f)
{
    uint16_t head = rgb(230, 245, 255);
    for (int i = 0; i < NCOMET; i++) {
        if (comet[i].life <= 0) continue;
        comet[i].x += comet[i].vx; comet[i].y += comet[i].vy; comet[i].life--;
        int fade = comet[i].life < 30 ? comet[i].life : 30;   /* łagodne wygaszanie */
        for (int k = 18; k >= 0; k--) {
            int x = (comet[i].x - comet[i].vx * k / 2) >> 8, y = (comet[i].y - comet[i].vy * k / 2) >> 8;
            uint32_t a = (uint32_t)((19 - k) * fade / 30);
            padd(f, x, y, blend(k ? accent_soft : head, 0, a + (k ? 0 : 10)));
        }
    }
}

/* ---------- logo ---------- */
/* odcinki nieprzezroczystych pikseli logo (RLE), budowane raz przy starcie */
#define MAXRUNS 2048
static uint8_t run_x[MAXRUNS], run_n[MAXRUNS];
static uint16_t row_first[LOGO_H + 1];
static void make_logo_runs(void)
{
    int n = 0;
    for (int y = 0; y < LOGO_H; y++) {
        row_first[y] = (uint16_t)n;
        const uint8_t *al = logo_a + y * LOGO_W;
        for (int x = 0; x < LOGO_W && n < MAXRUNS; ) {
            if (!al[x]) { x++; continue; }
            int x0 = x;
            while (x < LOGO_W && al[x] && x - x0 < 255) x++;
            run_x[n] = (uint8_t)x0; run_n[n] = (uint8_t)(x - x0); n++;
        }
    }
    row_first[LOGO_H] = (uint16_t)n;
}
static void draw_logo(uint16_t *f, uint32_t t, int fade)
{
    int x0 = (W - LOGO_W) / 2, y0 = 12;
    if (logo_mode == 0) y0 += isin((int)(t / 4)) * 3 / 256;            /* łagodne unoszenie */
    for (int pass = 0; pass < 2; pass++) {                  /* 0: cień przesunięty o (3, 3), 1: logo */
        int off = pass ? 0 : 3;
        for (int y = 0; y < LOGO_H; y++) {
            int yy = y0 + y + off;
            if ((unsigned)yy >= H) continue;
            int dx = logo_mode == 1 ? isin((int)(t / 4) + y * 20) * 3 / 256 : 0;  /* delikatne falowanie */
            const uint16_t *src = logo_rgb + y * LOGO_W;
            const uint8_t *al = logo_a + y * LOGO_W;
            uint16_t *dst = f + yy * W + x0 + dx + off;     /* x0 + dx + off mieści się w ekranie */
            for (int r = row_first[y]; r < row_first[y + 1]; r++) {
                int x = run_x[r], e = x + run_n[r];
                for (; x < e; x++) {
                    int a = al[x] * fade >> 8;
                    if (!pass) dst[x] = blend(0, dst[x], (uint32_t)a >> 4);
                    else dst[x] = a >= 248 ? src[x] : blend(src[x], dst[x], (uint32_t)a >> 3);
                }
            }
        }
    }
}

/* ---------- scroller ---------- */
static const char scrolltext[] =
    "      SPARKSOME   PRESENTS A QUIET TRIP THROUGH SPACE ON THE BL-903 HANDHELD "
    "(TAIXIN TXW818, C-SKY CK803 @ 240 MHZ) ...   DEEP SPACE NEBULA, A ROTATING PLANET WITH ITS MOON, "
    "A SPIRAL GALAXY WITH A NEON SPACESHIP, A FILLED 3D CRYSTAL AND A NEON FLIGHT ...   GRAB THE PAD:  LEFT/RIGHT = SCENE   "
    "UP/DOWN = SPEED   A = COMET OR FIRE   B = COLORS   SELECT = LOGO   START = MUSIC   SELECT+START = MENU   ...   "
    "MUSIC: SPARKSOME CHIPTUNE PLAYED BY MICROMOD (C) MARTIN CAMERON   FONT: FONT8X8 BY DANIEL HEPPER   ...   "
    "GREETINGS TO ALL SCENERS, TRACKERS AND HARDWARE HACKERS ...   KEEP THE SPARK ALIVE ...      ";

static void draw_scroller(uint16_t *f, uint32_t t, int pos)
{
    int n = slen(scrolltext), base = 214;
    uint16_t rowc[16];
    for (int r = 0; r < 16; r++) rowc[r] = blend(accent_c, rgb(235, 240, 255), (uint32_t)(r * 2));   /* biel → akcent */
    for (int x = 0; x < W; x++) {
        int p = pos + x;
        int ch = (unsigned char)scrolltext[(p / 16) % n];
        int col = (p % 16) / 2;
        const char *g = font8x8_basic[ch & 127];
        int yo = base + isin((int)(t / 5) + x * 4) * 5 / 256;
        for (int r = 0; r < 8; r++) {
            if (!(g[r] >> col & 1)) continue;
            int y = yo + r * 2;
            pset(f, x + 2, y + 2, 0); pset(f, x + 2, y + 3, 0);           /* cień */
            pset(f, x, y, rowc[r * 2]); pset(f, x, y + 1, rowc[r * 2 + 1]);
        }
    }
}

/* ---------- główna pętla ---------- */
int main(void)
{
    make_theme();
    make_logo_runs();
    make_stars();

    micromod_initialise(music_mod, dac_rate());     /* częstotliwość DAC ustawiona przez gospodarza */
    micromod_set_gain(48);
    platform_init(audio_cb);

    unsigned prev_pad = 0;
    int cur = 0, scroll = 0, menu_hold = 0, pending = -1, level = 0;
    uint32_t last = ms, next = ms, scene_start = 0, manual_until = 0, next_comet = 6000;
    for (;;) {
        uint32_t now = ms, dt = now - last;
        last = now;
        vt += dt * (uint32_t)speed / 2;

        /* pad */
        unsigned pad = pad_read(), hit = pad & ~prev_pad;
        prev_pad = pad;
        menu_hold = (menu_button() || (pad & (PAD_SELECT | PAD_START)) == (PAD_SELECT | PAD_START)) ? menu_hold + 1 : 0;
        if (menu_hold >= 30) exit_to_menu();      /* ok. 1 s trzymania */
        if ((hit & (PAD_LEFT | PAD_RIGHT)) && pending < 0) {
            pending = (scene + (hit & PAD_RIGHT ? 1 : NSCENES - 1)) % NSCENES;
            manual_until = now + 30000;
        }
        if (hit & PAD_UP && speed < 5) speed++;
        if (hit & PAD_DOWN && speed > 1) speed--;
        if (hit & PAD_A) { if (scene == 4) want_shot = 1; else spawn_comet(); }
        if (hit & PAD_B) { theme = (theme + 1) & 3; make_theme(); }
        if (hit & PAD_SELECT) logo_mode = (logo_mode + 1) % 3;
        if (hit & PAD_START) music_on = !music_on;

        /* automatyczna zmiana sceny co 2 wzorce muzyki i komety co kilka sekund */
        if (pending < 0 && (int)(now - manual_until) > 0 && now - scene_start >= SCENE_MS) {
            pending = (scene + 1) % NSCENES;
        }
        if ((int)(now - next_comet) >= 0) { spawn_comet(); next_comet = now + 5000 + rnd() % 6000; }

        /* przejście: jeden poziom jasności (0..256) zmieniany najwyżej o mały krok na klatkę,
           więc nie ma skoków nawet przy szybkim naciskaniu strzałek */
        int target = pending >= 0 ? 0 : 256, step = 256 * FRAME_MS / FADE_MS + 1;
        if (now < 1500) step = 256 * FRAME_MS / 1500 + 1;          /* start: wolniejsze rozjaśnienie */
        level = level < target ? (level + step > target ? target : level + step)
                               : (level - step < target ? target : level - step);
        if (pending >= 0 && level == 0) { scene = pending; pending = -1; scene_start = now; }
        int bright = level >> 4;
        uint16_t *f = fb[cur];
        scenes[scene](f, vt);
        draw_comets(f);
        if (bright < 16) dim_frame(f, bright);
        draw_logo(f, vt, now < 2000 ? (int)now * 256 / 2000 : 256);
        draw_scroller(f, vt, scroll);
        scroll += 1 + speed / 2;
        if (scene_start && now - scene_start < 3000 && pending < 0) {
            const char *nm = scene_names[scene];
            text8(f, W - 8 * slen(nm) - 6, 4, nm, rgb(200, 210, 225));
        }

        lcd_present(f);
        cur ^= 1;

        next += FRAME_MS;
        if ((int)(ms - next) > 4 * FRAME_MS) next = ms;   /* nie nadrabiać zaległości */
        idle_until(next);
    }
}
