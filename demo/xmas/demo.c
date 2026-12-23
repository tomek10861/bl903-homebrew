/*
 * SPARKSOME XMAS — świąteczne demo dla konsoli BL-903 (TXW818, CK803).
 *
 * Gość oryginalnej gry BIG EATER (sdk): jej SDK inicjalizuje sprzęt, potem
 * demo przejmuje procesor. Pięć scen, śnieg, logo Sparksome w czapce i „Jingle Bells”
 * (J. L. Pierpont, 1857, domena publiczna; aranżacja własna, tools/makejingle.py).
 * Działa samo; pad tylko dodaje efekty:
 *   lewo/prawo  poprzednia/następna scena     A       prezent na spadochronie
 *   góra/dół    więcej/mniej śniegu           B       kolory światełek
 *   SELECT      wiatr                         START   muzyka wł./wył.
 *   SELECT+START albo przycisk menu, trzymane ok. 1 s — powrót do menu
 *
 * Bezpieczeństwo (fotowrażliwość, WCAG 2.3): brak rozbłysków; światełka „oddychają”
 * z okresem ok. 5 s, sceny przechodzą przez płynne ściemnienie.
 */
#include <stdint.h>
#include "platform.h"
#include "micromod.h"
#include "font8x8_basic.h"
#include "logo.h"
#include "sin.h"
#include "music.h"

#define W 320
#define H 240
#define FRAME_MS 40
#define SCENE_MS 12800              /* 2 wzorce muzyki: 2 × 64 wiersze × 100 ms */
#define FADE_MS 700
#define MIX_MAX 1024

/* ---------- drobne funkcje biblioteczne (gcc może je wołać) ---------- */
void *memset(void *d, int c, unsigned n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, unsigned n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }

/* ---------- stan ---------- */
static uint16_t fb[2][W * H] __attribute__((aligned(8)));
static short aud_mix[MIX_MAX * 2];
static volatile int music_on = 1;
static uint32_t rng = 0x5EED1857u;
static int scene, palette, wind = 1, density = 3;
typedef struct { uint8_t r, g, b; } C3;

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
/* ---------- grafika pomocnicza ---------- */
static uint16_t bg[W * H] __attribute__((aligned(8)));      /* nieruchome tło bieżącej sceny */
static uint8_t glowt[33 * 33];                              /* miękka kropka światła, 0..32 */

static int isqrt(int v) { int r = 0, b = 1 << 28; while (b > v) b >>= 2; while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return r; }
static void make_glow(void)
{
    for (int y = 0; y < 33; y++) for (int x = 0; x < 33; x++) {
        int d = isqrt(((x - 16) * (x - 16) + (y - 16) * (y - 16)) * 256);       /* odległość × 16 */
        int v = d >= 256 ? 0 : (256 - d) * (256 - d) / 2048;
        glowt[y * 33 + x] = (uint8_t)v;
    }
}
/* poświata o promieniu r, siła 0..32 */
static void glow(uint16_t *f, int cx, int cy, int r, uint16_t c, int k)
{
    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) {
        int a = glowt[(y * 16 / r + 16) * 33 + x * 16 / r + 16] * k >> 5;
        if (a) padd(f, cx + x, cy + y, blend(c, 0, (uint32_t)a));
    }
}
static void ell(uint16_t *f, int cx, int cy, int rx, int ry, uint16_t c)
{
    for (int y = -ry; y <= ry; y++) {
        int w = rx * isqrt((ry * ry - y * y) * 256 / (ry > 0 ? ry * ry : 1)) / 16;
        for (int x = -w; x <= w; x++) pset(f, cx + x, cy + y, c);
    }
}
/* kula: oświetlenie z lewej-góry */
static void ball(uint16_t *f, int cx, int cy, int r, int cr, int cg, int cb)
{
    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) {
        int d = x * x + y * y;
        if (d > r * r + r / 2) continue;
        int hx = x + r / 3, hy = y + r / 3, l = 256 - (hx * hx + hy * hy) * 150 / (r * r + 1);
        int s = (hx * hx + hy * hy) * 12 < r * r ? 70 : 0;
        pset(f, cx + x, cy + y, rgb((cr * l >> 8) + s, (cg * l >> 8) + s, (cb * l >> 8) + s));
    }
}
static void rect(uint16_t *f, int x, int y, int w, int h, uint16_t c)
{
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) pset(f, x + i, y + j, c);
}
static void thick(uint16_t *f, int x0, int y0, int x1, int y1, int r, uint16_t c)
{
    int dx = x1 - x0, dy = y1 - y0, n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    if (!n) n = 1;
    for (int i = 0; i <= n; i++) { int x = x0 + dx * i / n, y = y0 + dy * i / n; if (r) ell(f, x, y, r, r, c); else pset(f, x, y, c); }
}
static void sky(int r0, int g0, int b0, int r1, int g1, int b1, int h, int stars)
{
    for (int y = 0; y < H; y++) {
        int k = y < h ? y : h;
        for (int x = 0; x < W; x++) {                       /* drobny raster zamiast pasów */
            int d = ((x ^ y) & 1) * 3 + ((x >> 1 ^ y) & 1);
            bg[y * W + x] = rgb(r0 + (r1 - r0) * k / h + d, g0 + (g1 - g0) * k / h + d / 2, b0 + (b1 - b0) * k / h + d);
        }
    }
    for (int i = 0; i < stars; i++) { int l = 70 + (int)(rnd() % 130); pset(bg, (int)(rnd() % W), (int)(rnd() % 150), rgb(l, l, l + 25)); }
}
/* zaspa: falista linia terenu, jaśniejsza u góry */
static int hill(int x, int base, int amp, int ph) { return base + isin(x * 3 + ph) * amp / 256 + isin(x * 7 + ph * 2) * amp / 900; }
static void snowfield(uint16_t *f, int base, int amp, int ph, int r, int g, int b)
{
    for (int x = 0; x < W; x++) {
        int y0 = hill(x, base, amp, ph);
        for (int y = y0 < 0 ? 0 : y0; y < H; y++) {
            int k = 256 - (y - y0) * 2; if (k < 150) k = 150;
            if (y - y0 < 2) k = 275;
            f[y * W + x] = rgb(r * k >> 8, g * k >> 8, b * k >> 8);
        }
    }
}
/* choinka: piętra z postrzępionym dołem, cieniowanie, śnieg na końcach gałęzi */
static void fir(uint16_t *f, int cx, int top, int h, int tiers, int bright)
{
    int hw = h * 42 / 100, trunk = h / 9 + 1;
    rect(f, cx - trunk / 2, top + h - 2, trunk, h / 8 + 2, rgb(70 * bright >> 8, 44 * bright >> 8, 26 * bright >> 8));
    for (int k = tiers - 1; k >= 0; k--) {
        int y0 = top + h * k * 72 / (tiers * 100), y1 = top + h * (k + 1) / tiers;
        int w1 = hw * (k + 2) / (tiers + 1);
        for (int y = y0; y <= y1 + 4; y++) {
            int w = w1 * (y - y0) / (y1 - y0 + 1);
            if (w > w1) w = w1;
            for (int x = -w; x <= w; x++) {
                int ed = y1 - 3 + ((x * 5 + k * 3) & 7) * h / 170 + x * x * 5 / (w1 * w1 / 2 + 1);   /* strzępy, końce niżej */
                if (y > ed) continue;
                int n = (int)((unsigned)(x * 73 + y * 151 + (x * y >> 2) * 37) & 15);
                int l = 150 - x * 70 / (w1 + 1) + (y - y0) * 60 / (y1 - y0 + 1) - 40 + n * 3;
                uint16_t c = rgb((14 + l / 9) * bright >> 8, (24 + l * 52 / 100) * bright >> 8, (22 + l / 5) * bright >> 8);
                if (ed - y < 2 && n < 9) c = rgb(200 * bright >> 8, 218 * bright >> 8, 236 * bright >> 8);
                pset(f, cx + x, y, c);
            }
        }
    }
}
static void gift(uint16_t *f, int x, int y, int w, int h, uint16_t box, uint16_t dark, uint16_t rib)
{
    rect(f, x, y, w, h, box); rect(f, x + w * 3 / 4, y, w - w * 3 / 4, h, dark);
    rect(f, x - 1, y, w + 2, h / 4 + 1, box); rect(f, x - 1, y + h / 4 + 1, w + 2, 1, dark);
    rect(f, x + w / 2 - 1, y, 3, h, rib);
    ell(f, x + w / 2 - 3, y - 2, 3, 2, rib); ell(f, x + w / 2 + 3, y - 2, 3, 2, rib); pset(f, x + w / 2, y - 1, dark);
}
static void star5(uint16_t *f, int cx, int cy, int r, int a, uint16_t c, uint16_t c2)
{
    int px[10], py[10];
    for (int i = 0; i < 10; i++) {
        int rr = i & 1 ? r * 2 / 5 : r, an = a + i * SIN_N / 10 - SIN_N / 4;
        px[i] = cx + icos(an) * rr / 256; py[i] = cy + isin(an) * rr / 256;
    }
    for (int i = 0; i < 10; i++) tri_fill(f, cx, cy, px[i], py[i], px[(i + 1) % 10], py[(i + 1) % 10], i & 1 ? c : c2);
}

/* kolory światełek: 4 palety po 5 kolorów, przycisk B */
static const C3 lights[4][5] = {
    { {255, 70, 60}, {255, 200, 70}, {80, 230, 110}, {80, 150, 255}, {255, 110, 210} },
    { {255, 205, 110}, {255, 180, 80}, {255, 225, 160}, {255, 190, 100}, {255, 215, 130} },
    { {90, 210, 255}, {190, 235, 255}, {60, 150, 255}, {140, 200, 255}, {6, 182, 212} },
    { {255, 60, 50}, {250, 250, 240}, {60, 200, 90}, {250, 250, 240}, {255, 60, 50} },
};
/* jasność światełka i: powolny oddech, okres ok. 5 s, bez migania */
static int breathe(uint32_t t, int i) { return 20 + isin((int)(t / 5) + i * 157) * 10 / 256; }
static void bulb(uint16_t *f, int x, int y, int i, uint32_t t, int r)
{
    C3 c = lights[palette][i % 5];
    int k = breathe(t, i);
    glow(f, x, y, r, rgb(c.r, c.g, c.b), k);
    uint16_t core = rgb((c.r + 255) / 2 * (k + 8) >> 5, (c.g + 255) / 2 * (k + 8) >> 5, (c.b + 255) / 2 * (k + 8) >> 5);
    pset(f, x, y, core); pset(f, x + 1, y, core); pset(f, x, y + 1, core); pset(f, x + 1, y + 1, core);
}

/* ---------- 1. choinka ---------- */
#define TX 160
#define TTOP 72
#define TH 128
static int garland(int k, int i, int n, int *x)             /* punkt i z n na łańcuchu k */
{
    int y0 = TTOP + 24 + k * 23, w = 9 + k * 10;
    *x = TX - w + 2 * w * i / n;
    int u = 2 * i - n;
    return y0 + 7 - u * u * 7 / (n * n) + (*x - TX) / 9;
}
static void bg_tree(void)
{
    sky(6, 10, 34, 38, 48, 92, 200, 90);
    static const int16_t far[][3] = { {14, 150, 48}, {44, 138, 62}, {78, 154, 44}, {246, 152, 46}, {276, 136, 64}, {306, 150, 48} };
    for (int i = 0; i < 6; i++) fir(bg, far[i][0], far[i][1], far[i][2], 4, 110);
    snowfield(bg, 194, 6, 100, 150, 172, 214);
    ell(bg, TX, 206, 66, 7, rgb(92, 112, 158));             /* cień pod choinką */
    fir(bg, TX, TTOP, TH, 5, 256);
    for (int k = 0; k < 5; k++) for (int i = 0; i < 60; i++) {
        int x, y = garland(k, i, 60, &x); pset(bg, x, y, rgb(214, 176, 80)); pset(bg, x, y + 1, rgb(120, 90, 30));
    }
    static const uint8_t orn[][4] = { {150, 113, 5, 0}, {172, 122, 5, 1}, {140, 139, 6, 2}, {162, 140, 6, 0}, {183, 146, 5, 3}, {128, 163, 6, 1},
        {150, 164, 7, 3}, {174, 167, 6, 0}, {197, 172, 6, 2}, {120, 185, 6, 0}, {143, 189, 6, 2}, {166, 191, 7, 1}, {190, 193, 6, 3} };
    static const C3 oc[4] = { {225, 45, 45}, {235, 185, 60}, {60, 130, 235}, {200, 80, 190} };
    for (unsigned i = 0; i < sizeof orn / 4; i++) {
        C3 c = oc[orn[i][3]];
        rect(bg, orn[i][0] - 1, orn[i][1] - orn[i][2] - 2, 3, 2, rgb(220, 200, 130));
        ball(bg, orn[i][0], orn[i][1], orn[i][2], c.r, c.g, c.b);
    }
    gift(bg, 88, 190, 26, 18, rgb(200, 40, 45), rgb(140, 25, 32), rgb(250, 215, 110));
    gift(bg, 207, 187, 30, 21, rgb(40, 110, 200), rgb(25, 72, 145), rgb(240, 240, 250));
    gift(bg, 186, 198, 20, 12, rgb(45, 150, 80), rgb(28, 100, 54), rgb(240, 70, 70));
    gift(bg, 116, 199, 18, 11, rgb(235, 185, 70), rgb(170, 125, 40), rgb(150, 40, 120));
}
static void scene_tree(uint16_t *f, uint32_t t)
{
    for (int k = 0, n = 0; k < 5; k++) for (int i = 0; i <= 4 + k * 2; i++) {
        int x, y = garland(k, i, 4 + k * 2, &x);
        bulb(f, x, y + 2, n++, t, 7);
    }
    glow(f, TX, TTOP - 3, 24, rgb(255, 215, 120), 15 + isin((int)(t / 6)) * 4 / 256);
    star5(f, TX, TTOP - 2, 11, isin((int)(t / 7)) * 14 / 256, rgb(255, 214, 90), rgb(255, 240, 170));
}

/* ---------- 2. wioska i sanie ---------- */
static void house(int x, int y, int w, int h, int r, int g, int b)
{
    rect(bg, x, y, w, h, rgb(r, g, b)); rect(bg, x + w - 5, y, 5, h, rgb(r * 2 / 3, g * 2 / 3, b * 2 / 3));
    rect(bg, x + w * 3 / 4, y - h * 3 / 4 - 4, 6, h / 2 + 4, rgb(96, 60, 56)); rect(bg, x + w * 3 / 4 - 1, y - h * 3 / 4 - 6, 8, 3, rgb(214, 226, 244));
    tri_fill(bg, x - 6, y + 1, x + w + 6, y + 1, x + w / 2, y - h * 3 / 4, rgb(172, 190, 222));
    tri_fill(bg, x + 2, y - 1, x + w - 2, y - 1, x + w / 2, y - h * 3 / 4 + 4, rgb(214, 226, 244));
    for (int i = 0; i < 2; i++) {
        int wx = x + 5 + i * (w - 21), wy = y + h / 4;
        rect(bg, wx - 1, wy - 1, 11, 11, rgb(70, 46, 36)); rect(bg, wx, wy, 9, 9, rgb(255, 212, 120));
        rect(bg, wx + 4, wy, 1, 9, rgb(120, 80, 46)); rect(bg, wx, wy + 4, 9, 1, rgb(120, 80, 46));
        glow(bg, wx + 4, wy + 4, 18, rgb(255, 170, 60), 14);
    }
    rect(bg, x + w / 2 - 4, y + h - 13, 8, 13, rgb(94, 52, 36)); pset(bg, x + w / 2 + 2, y + h - 6, rgb(240, 200, 90));
}
static void bg_village(void)
{
    sky(5, 9, 36, 44, 50, 104, 190, 130);
    glow(bg, 262, 92, 46, rgb(200, 210, 255), 12);
    ell(bg, 262, 92, 21, 21, rgb(236, 238, 226));
    ell(bg, 256, 86, 4, 4, rgb(214, 216, 208)); ell(bg, 268, 97, 6, 5, rgb(218, 220, 210)); ell(bg, 257, 101, 3, 2, rgb(216, 218, 208));
    snowfield(bg, 160, 13, 60, 78, 94, 146);
    for (int i = 0; i < 9; i++) fir(bg, 12 + i * 38 + (i * 13) % 11, 132 + (i * 7) % 12, 30 + (i * 5) % 9, 3, 130);
    snowfield(bg, 186, 8, 330, 122, 142, 190);
    house(34, 168, 44, 28, 150, 74, 60); house(132, 172, 40, 26, 168, 122, 74); house(232, 167, 48, 30, 108, 82, 122);
    fir(bg, 104, 156, 44, 4, 200); fir(bg, 204, 158, 42, 4, 200); fir(bg, 305, 156, 46, 4, 200);
    snowfield(bg, 200, 4, 500, 168, 186, 222);
}
static void reindeer(uint16_t *f, int x, int y, int ph, int lead)
{
    uint16_t fur = rgb(168, 112, 66), dk = rgb(112, 70, 42), horn = rgb(222, 194, 146);
    for (int i = 0; i < 4; i++) {                           /* galop: nogi na sinusie */
        int s = isin(ph + (i & 1) * 90 + (i > 1) * SIN_N / 2), hx = x + (i > 1 ? 7 : -7), kx = hx + s * 4 / 256;
        thick(f, hx, y + 3, kx, y + 8, 0, dk); thick(f, kx, y + 8, kx + s * 4 / 256 - 1, y + 13, 0, dk);
    }
    ell(f, x, y, 10, 4, fur); thick(f, x + 8, y - 1, x + 12, y - 8, 1, fur);
    ell(f, x + 14, y - 9, 4, 2, fur); pset(f, x + 14, y - 10, 0); thick(f, x - 10, y - 2, x - 12, y - 4, 0, rgb(236, 226, 210));
    thick(f, x + 12, y - 11, x + 9, y - 17, 0, horn); thick(f, x + 10, y - 14, x + 6, y - 16, 0, horn);
    thick(f, x + 13, y - 11, x + 15, y - 17, 0, horn); thick(f, x + 14, y - 14, x + 18, y - 16, 0, horn);
    if (lead) { glow(f, x + 19, y - 9, 8, rgb(255, 60, 40), 22); ell(f, x + 18, y - 9, 1, 1, rgb(255, 90, 70)); }
    else pset(f, x + 18, y - 9, 0);
}
static void sleigh(uint16_t *f, int x, int y)
{
    uint16_t red = rgb(206, 36, 40), dr = rgb(140, 20, 28), gold = rgb(246, 200, 90), skin = rgb(244, 196, 160), wh = rgb(244, 246, 250);
    ell(f, x - 13, y - 9, 11, 10, rgb(122, 84, 50)); ell(f, x - 15, y - 12, 6, 5, rgb(146, 104, 64));   /* worek */
    gift(f, x - 14, y - 24, 9, 7, rgb(50, 150, 90), rgb(30, 100, 60), gold);
    ell(f, x + 6, y - 9, 8, 9, red); rect(f, x - 1, y - 6, 15, 2, rgb(30, 26, 30)); rect(f, x + 5, y - 6, 3, 2, gold);
    ell(f, x + 7, y - 20, 5, 5, skin); ell(f, x + 8, y - 15, 6, 5, wh); ell(f, x + 11, y - 20, 1, 1, rgb(230, 130, 110)); pset(f, x + 9, y - 21, 0);
    tri_fill(f, x + 1, y - 23, x + 13, y - 23, x + 1, y - 34, red); thick(f, x + 2, y - 23, x + 12, y - 23, 1, wh); ell(f, x, y - 33, 2, 2, wh);
    thick(f, x + 10, y - 10, x + 20, y - 9, 1, red); ell(f, x + 21, y - 9, 1, 1, wh);
    for (int j = 0; j < 12; j++) {                          /* pudło sań: wysoki tył, wywinięty przód */
        int l = -23 + j / 3, r = 22 + (j < 6 ? (6 - j) : 0) - j / 2;
        rect(f, x + l, y - 5 + j, r - l, 1, j < 2 ? gold : j > 8 ? dr : red);
    }
    thick(f, x - 24, y - 5, x - 27, y - 14, 1, red); ell(f, x - 28, y - 15, 2, 2, gold);
    thick(f, x - 14, y + 7, x - 14, y + 11, 0, gold); thick(f, x + 12, y + 7, x + 12, y + 11, 0, gold);
    thick(f, x - 26, y + 11, x + 24, y + 11, 0, gold); thick(f, x + 24, y + 11, x + 30, y + 6, 0, gold);
}
static void scene_village(uint16_t *f, uint32_t t)
{
    for (int h = 0; h < 3; h++) {                           /* dym z kominów */
        static const int16_t ch[3][2] = { {70, 140}, {165, 146}, {271, 138} };
        for (int i = 0; i < 7; i++) {
            int a = (int)((t / 26 + (uint32_t)i * 32 + (uint32_t)h * 11) % 224), y = ch[h][1] - a / 6;
            int x = ch[h][0] + isin(a * 3 + h * 200) * a / 9000 * 4 + wind * a / 24, r = 3 + a / 26;
            glow(f, x, y, r + 3, rgb(118, 124, 150), 14 - a * 14 / 224);
        }
    }
    int span = W + 260, p = (int)(t / 24) % span - 40;      /* przelot ok. 14 s */
#define PY(X) (104 + isin((X) * 3) * 11 / 256)
    for (int i = 0; i < 34; i++) {                          /* złoty pył za saniami */
        int x = p - 30 - i * 5, y = PY(x) + 8 + isin(i * 211) * (4 + i / 3) / 256 + i / 4, a = 24 - i * 2 / 3;
        if (a > 0) glow(f, x, y, 3 + (i & 1), rgb(255, 214, 120), a);
    }
    int prev = p + 28, py = PY(p) + 2;
    for (int i = 0; i < 3; i++) {
        int x = p + 60 + i * 38, y = PY(x);
        line_add(f, prev, py, x, y - 2, rgb(150, 116, 60)); prev = x + 8; py = y - 2;
        reindeer(f, x, y, (int)(t / 2) + i * 170, i == 2);
    }
    sleigh(f, p, PY(p));
#undef PY
}

/* ---------- 3. bałwan ---------- */
static void bg_snowman(void)
{
    sky(18, 16, 58, 120, 74, 116, 190, 60);
    snowfield(bg, 164, 12, 700, 112, 110, 166);
    for (int i = 0; i < 6; i++) fir(bg, 20 + i * 58, 128 + (i * 11) % 15, 42 + (i * 7) % 12, 4, 120);
    snowfield(bg, 188, 7, 200, 176, 182, 224);
    fir(bg, 50, 104, 90, 5, 230); fir(bg, 274, 98, 98, 5, 230);
    ell(bg, 162, 207, 50, 6, rgb(126, 130, 184));
    gift(bg, 218, 192, 24, 16, rgb(200, 40, 45), rgb(140, 25, 32), rgb(250, 215, 110));
    gift(bg, 86, 194, 20, 14, rgb(40, 110, 200), rgb(25, 72, 145), rgb(240, 240, 250));
}
static void snowball(uint16_t *f, int cx, int cy, int r)
{
    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) {
        if (x * x + y * y > r * r) continue;
        int l = 238 - ((x + y) * 46 / r) - (x * x + y * y) * 34 / (r * r);
        pset(f, cx + x, cy + y, rgb(l - 14, l - 6, l + 14));
    }
}
static void scene_snowman(uint16_t *f, uint32_t t)
{
    for (int s = 0; s < 2; s++) for (int i = 0; i < 12; i++) {      /* lampki na choinkach po bokach */
        int k = i / 3 + 1, cx = s ? 274 : 50, y = (s ? 108 : 112) + k * 17 + (i % 3 == 1 ? 3 : 0);
        bulb(f, cx + (i % 3 - 1) * (3 + k * 6), y, i + s * 2, t, 6);
    }
    int sw = isin((int)(t / 8)), hx = 160 + sw * 4 / 256, hy = 114, wave = isin((int)(t / 3)) * 7 / 256;
    uint16_t twig = rgb(104, 68, 42), coal = rgb(34, 32, 42), red = rgb(206, 44, 50), dr = rgb(150, 26, 36);
    thick(f, 138, 148, 112, 134, 1, twig); thick(f, 118, 137, 110, 143, 0, twig); thick(f, 116, 136, 113, 127, 0, twig);
    thick(f, 182, 148, 204 + wave / 2, 126, 1, twig);                               /* macha prawą ręką */
    thick(f, 204 + wave / 2, 126, 208 + wave, 113, 1, twig); thick(f, 206 + wave, 119, 214 + wave, 114, 0, twig); thick(f, 205 + wave, 121, 200 + wave, 113, 0, twig);
    snowball(f, 160, 184, 28); snowball(f, 160, 148, 21); snowball(f, hx, hy, 16);
    for (int i = 0; i < 3; i++) ell(f, 159, 146 + i * 11 + (i == 2) * 8, 2, 2, coal);
    ell(f, hx - 6, hy - 4, 2, 2, coal); ell(f, hx + 6, hy - 4, 2, 2, coal);
    for (int i = -3; i <= 3; i++) ell(f, hx + i * 3, hy + 9 - i * i / 3, 1, 1, coal);
    tri_fill(f, hx - 1, hy - 2, hx - 1, hy + 4, hx + 17, hy + 3, rgb(246, 134, 44));
    for (int x = -16; x <= 16; x++) rect(f, 160 + sw * 2 / 256 + x, 128 + (256 - x * x) / 80, 1, 6, x / 4 & 1 ? red : dr);   /* szalik */
    for (int y = 0; y < 24; y++) rect(f, 168 + isin((int)(t / 4) + y * 14) * y / 1800 + y / 6 * (wind + 1) / 2, 131 + y, 8, 1, y / 4 & 1 ? red : dr);
    rect(f, hx - 17, hy - 15, 35, 4, coal); rect(f, hx - 11, hy - 35, 23, 20, coal); rect(f, hx - 11, hy - 20, 23, 4, red);
    rect(f, hx - 17, hy - 16, 35, 1, rgb(220, 228, 244)); rect(f, hx - 11, hy - 36, 23, 2, rgb(228, 234, 248));
}

/* ---------- 4. choinka ze świateł 3D ---------- */
static void bg_magic(void)
{
    sky(3, 4, 16, 14, 16, 46, 200, 110);
    for (int y = 0; y < 26; y++) for (int x = -110; x <= 110; x++) {        /* poświata na śniegu */
        int d = x * x * 100 / 12100 + (y - 8) * (y - 8) * 100 / 330;
        if (d < 100) padd(bg, 160 + x, 196 + y, rgb((100 - d) / 3, (100 - d) / 3, (100 - d) * 2 / 3));
    }
}
static void scene_magic(uint16_t *f, uint32_t t)
{
    int spin = (int)(t / 9);
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < 520; i++) {    /* pięć spiral na stożku */
        int st = i % 5, h = i / 5, an = h * 17 + st * SIN_N / 5 + spin, r = 6 + h * 70 / 104;
        int z = isin(an) * r / 256, x = icos(an) * r / 256;
        if ((z >= 0) != pass) continue;                     /* najpierw tył, potem przód */
        int d = 300 - z, sx = 160 + x * 300 / d, sy = 78 + h * 118 / 104 + z * 5 / 76;
        C3 c = lights[palette][st];
        int k = 13 + z * 9 / 76 + isin((int)(t / 4) - h * 24 + st * 100) * 5 / 256;     /* fala światła w górę */
        uint16_t cc = blend(rgb(c.r, c.g, c.b), 0, (uint32_t)(k < 3 ? 3 : k + 6));
        padd(f, sx, sy, cc); padd(f, sx + 1, sy, cc); padd(f, sx, sy + 1, cc); padd(f, sx + 1, sy + 1, cc);
        if (h % 4 == 0) glow(f, sx, sy, 6, rgb(c.r, c.g, c.b), k);
    }
    for (int i = 0; i < 40; i++) {                          /* pył wirujący wokół */
        int an = i * 97 - (int)(t / 14), r = 88 + (i * 31) % 40, z = isin(an) * r / 256;
        int y = 90 + (int)(((uint32_t)i * 53 + 4000 - t / 60 % 4000) % 112);
        padd(f, 160 + icos(an) * r / 256, y + z / 6, rgb(90 + z / 2, 100 + z / 2, 130 + z / 2));
    }
    glow(f, 160, 70, 22, rgb(255, 215, 120), 16);
    star5(f, 160, 70, 10, 0, rgb(255, 214, 90), rgb(255, 242, 180));
}

/* ---------- 5. kominek ---------- */
#define FW 60
#define FH 42
static uint8_t fire[(FH + 2) * FW];
static uint16_t firepal[64];
#define WX 246                                              /* okno ze śniegiem */
#define WY 78
#define WW 56
#define WH 66
static void fire_step(void)
{
    for (int x = 0; x < FW; x++) {
        int e = x < FW / 2 ? x : FW - 1 - x, v = 26 + e * 2 + (int)(rnd() % 14);
        uint8_t *p = &fire[FH * FW + x];
        v = e < 3 ? 0 : v > 63 ? 63 : v;
        *p = (uint8_t)((*p * 3 + v) >> 2); p[FW] = *p;
    }
    for (int y = 0; y < FH; y++) for (int x = 1; x < FW - 1; x++) {
        uint8_t *p = &fire[y * FW + x];
        int v = (p[FW - 1] + p[FW] * 2 + p[FW + 1] + p[y < FH ? 2 * FW : FW] * 2) / 6 - (int)(rnd() % 3 + 1) / 2 - (y < 14);
        *p = (uint8_t)((*p + (v < 0 ? 0 : v)) >> 1);
    }
}
static void bg_fireplace(void)
{
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {               /* ściana w pasy, podłoga z desek */
        int s = (x / 16 & 1) * 5, d = isqrt((x - 150) * (x - 150) + (y - 170) * (y - 170)), l = 86 - d / 4;
        if (l < 14) l = 14;
        bg[y * W + x] = y < 200 ? rgb(l * 11 / 10 + s, l / 2 + s, l / 2 + s) : rgb(l + 14 - (x + y * 3) % 40 / 38 * 20, l * 6 / 10 + 6, l * 4 / 10);
    }
    for (int y = 104; y < 202; y++) for (int x = 88; x < 212; x++) {        /* cegły */
        int row = (y - 104) / 9, bx = x + (row & 1) * 10, m = (y - 104) % 9 == 0 || bx % 20 == 0;
        int n = (int)((unsigned)(bx / 20 * 37 + row * 91) % 26);
        pset(bg, x, y, m ? rgb(74, 60, 58) : rgb(134 + n, 62 + n / 2, 48 + n / 3));
    }
    for (int y = 132; y < 200; y++) {                                       /* palenisko z łukiem */
        int w = y < 146 ? isqrt(196 - (146 - y) * (146 - y)) + 22 : 36;
        for (int x = -w; x <= w; x++) pset(bg, 150 + x, y, rgb(26, 14, 14));
    }
    rect(bg, 80, 96, 140, 8, rgb(122, 78, 46)); rect(bg, 80, 95, 140, 2, rgb(170, 116, 70)); rect(bg, 84, 104, 132, 2, rgb(70, 42, 28));
    for (int i = 0; i < 46; i++) {                                          /* girlanda na gzymsie */
        int x = 84 + i * 132 / 45, u = i % 15 - 7, y = 106 - u * u / 7 + 6;
        ell(bg, x, y, 4, 3, rgb(24 + i % 3 * 8, 92 + i % 4 * 12, 46)); if (i % 5 == 2) ball(bg, x, y + 2, 2, 230, 50, 50);
    }
    static const C3 st[3] = { {200, 40, 46}, {44, 140, 80}, {200, 40, 46} };
    for (int i = 0; i < 3; i++) {                                           /* skarpety */
        int x = 94 + i * 49, y = 116; uint16_t c = rgb(st[i].r, st[i].g, st[i].b);
        rect(bg, x, y, 10, 18, c); ell(bg, x + 9, y + 18, 9, 5, c); rect(bg, x - 1, y - 2, 12, 5, rgb(240, 240, 246));
        ell(bg, x + 16, y + 18, 2, 4, rgb(240, 240, 246));
    }
    for (int i = 0; i < 2; i++) { int x = 100 + i * 96; rect(bg, x, 82, 5, 14, rgb(240, 232, 212)); rect(bg, x - 2, 94, 9, 2, rgb(210, 170, 80)); }
    for (int i = 0; i < 3; i++) thick(bg, 126 + i * 6, 196 - i, 170 - i * 5, 194 - i * 3, 3, i & 1 ? rgb(108, 66, 38) : rgb(88, 52, 32));
    rect(bg, WX - 5, WY - 5, WW + 10, WH + 10, rgb(178, 128, 84)); rect(bg, WX - 8, WY + WH + 4, WW + 16, 5, rgb(206, 156, 106));
    for (int y = 0; y < WH; y++) for (int x = 0; x < WW; x++) pset(bg, WX + x, WY + y, rgb(12 + y / 3, 18 + y / 2, 58 + y));
    for (int x = 0; x < WW; x++) rect(bg, WX + x, WY + WH - 12 + isin(x * 9) * 4 / 256, 1, 12 - isin(x * 9) * 4 / 256, rgb(156, 176, 216));
    fir(bg, 38, 84, 104, 5, 220);                                           /* choinka w pokoju */
    ell(bg, 38, 206, 34, 5, rgb(48, 26, 22));
    gift(bg, 12, 192, 22, 15, rgb(40, 110, 200), rgb(25, 72, 145), rgb(240, 240, 250));
    gift(bg, 46, 195, 24, 13, rgb(200, 40, 45), rgb(140, 25, 32), rgb(250, 215, 110));
    ell(bg, 150, 208, 62, 6, rgb(120, 36, 40)); ell(bg, 150, 208, 52, 4, rgb(150, 56, 52));     /* dywan */
    for (int i = 0; i < 64; i++) firepal[i] = i < 24 ? rgb(26 + i * 7, 14 + i * 2, 14) : i < 48 ? rgb(194 + (i - 24) * 2, 62 + (i - 24) * 5, 14 + (i - 24)) : rgb(246, 182 + (i - 48) * 3, 40 + (i - 48) * 6);
    for (int i = 0; i < (int)sizeof fire; i++) fire[i] = 0;
    for (int i = 0; i < 90; i++) fire_step();                               /* scena zaczyna się od rozpalonego ognia */
}
static uint32_t fire_t;
static void scene_fireplace(uint16_t *f, uint32_t t)
{
    (void)t;
    if (ms - fire_t >= 75) { fire_t = ms; fire_step(); }    /* ogień liczony wolniej niż obraz: spokojny */
    for (int y = 0; y < FH; y++) for (int x = 0; x < FW; x++) { int v = fire[y * FW + x]; if (v > 3) pset(f, 120 + x, 152 + y, firepal[v]); }
    glow(f, 150, 186, 58, rgb(255, 120, 40), 7 + isin((int)(ms / 5)) / 256);
    for (int i = 0; i < 2; i++) {                           /* świece */
        int x = 102 + i * 96, s = isin((int)(ms / 4) + i * 300) / 200;
        glow(f, x, 77, 14, rgb(255, 170, 70), 15); ell(f, x + s, 77, 1, 4, rgb(255, 214, 110)); pset(f, x + s, 78, rgb(255, 250, 220));
    }
    for (int i = 0; i < 15; i++) { int k = i / 3, w = 4 + k * 7; bulb(f, 38 + (i % 3 - 1) * w, 104 + k * 18 + (i % 3 == 1) * 3, i, t, 6); }
    glow(f, 38, 82, 16, rgb(255, 215, 120), 14); star5(f, 38, 82, 8, 0, rgb(255, 214, 90), rgb(255, 240, 170));
}

/* ---------- śnieg ---------- */
#define NSNOW 300
static struct { int32_t x, y; uint8_t layer, ph; } snow[NSNOW];
static void make_snow(void)
{
    for (int i = 0; i < NSNOW; i++) { snow[i].x = (int32_t)(rnd() % W) << 8; snow[i].y = (int32_t)(rnd() % H) << 8; snow[i].layer = (uint8_t)(i % 3); snow[i].ph = (uint8_t)rnd(); }
}
static void draw_snow(uint16_t *f, uint32_t t, int dt)
{
    int n = 60 * density, inside = scene == 4;              /* w kominkowej scenie śnieg tylko za oknem */
    for (int i = 0; i < n; i++) {
        int l = snow[i].layer;
        snow[i].y += dt * (5 + l * 5);
        snow[i].x += dt * (wind * (2 + l * 2)) + isin((int)(t / 6) + snow[i].ph * 8) * dt / 90;
        if (snow[i].y >= H << 8) snow[i].y -= H << 8;
        if (snow[i].x < 0) snow[i].x += W << 8; else if (snow[i].x >= W << 8) snow[i].x -= W << 8;
        int x = snow[i].x >> 8, y = snow[i].y >> 8;
        if (inside) {
            if (l == 2) continue;
            x = WX + x % WW; y = WY + y % WH;
            pset(f, x, y, rgb(150 + l * 50, 160 + l * 50, 190 + l * 50));
            continue;
        }
        uint16_t c = l == 0 ? rgb(110, 122, 160) : l == 1 ? rgb(172, 184, 214) : rgb(232, 238, 250);
        pset(f, x, y, c);
        if (l) { pset(f, x + 1, y, c); pset(f, x, y + 1, c); pset(f, x + 1, y + 1, c); }
        if (l == 2 && (i & 3) == 2) { pset(f, x - 1, y, rgb(150, 160, 190)); pset(f, x + 2, y + 1, rgb(150, 160, 190)); pset(f, x, y - 1, rgb(150, 160, 190)); pset(f, x + 1, y + 2, rgb(150, 160, 190)); }
    }
    if (inside) { rect(f, WX + WW / 2 - 1, WY, 3, WH, rgb(178, 128, 84)); rect(f, WX, WY + WH / 2 - 1, WW, 3, rgb(178, 128, 84)); }
}

/* ---------- prezenty na spadochronach (przycisk A i co kilkanaście sekund) ---------- */
#define NDROP 4
static struct { int x, y, on, col; } drop[NDROP];
static void spawn_gift(void)
{
    for (int i = 0; i < NDROP; i++) if (!drop[i].on) {
        drop[i].x = (30 + (int)(rnd() % (W - 60))) << 8; drop[i].y = -20 << 8; drop[i].col = (int)(rnd() % 3); drop[i].on = 1;
        return;
    }
}
static void draw_gifts(uint16_t *f, uint32_t t, int dt)
{
    static const C3 bc[3] = { {206, 44, 50}, {44, 116, 206}, {48, 156, 84} };
    for (int i = 0; i < NDROP; i++) {
        if (!drop[i].on) continue;
        drop[i].y += dt * 9; drop[i].x += dt * wind * 2;
        int sw = isin((int)(t / 5) + i * 200) * 5 / 256, x = drop[i].x >> 8, y = drop[i].y >> 8;
        if (y > H + 40) { drop[i].on = 0; continue; }
        C3 c = bc[drop[i].col];
        for (int k = -13; k <= 13; k++) {                   /* czasza w pasy */
            int h = isqrt(196 - k * k);
            rect(f, x + k, y - 24 - h * 3 / 4, 1, h * 3 / 4 + 1, (k + 13) / 5 & 1 ? rgb(240, 242, 248) : rgb(c.r, c.g, c.b));
        }
        line_add(f, x - 13, y - 23, x + sw, y - 4, rgb(120, 124, 140)); line_add(f, x + 13, y - 23, x + sw, y - 4, rgb(120, 124, 140));
        gift(f, x + sw - 7, y - 2, 14, 11, rgb(c.r, c.g, c.b), rgb(c.r * 2 / 3, c.g * 2 / 3, c.b * 2 / 3), rgb(250, 215, 110));
    }
}

typedef void (*SceneFn)(uint16_t *, uint32_t);
static const SceneFn scenes[] = { scene_tree, scene_village, scene_magic, scene_snowman, scene_fireplace };
static void (*const backs[])(void) = { bg_tree, bg_village, bg_magic, bg_snowman, bg_fireplace };
static const char *const scene_names[] = { "CHRISTMAS TREE", "SANTA IS COMING", "TREE OF LIGHTS", "SNOWMAN", "FIREPLACE" };
#define NSCENES 5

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
    y0 += isin((int)(t / 4)) * 3 / 256;                     /* łagodne unoszenie */
    for (int pass = 0; pass < 2; pass++) {                  /* 0: cień przesunięty o (3, 3), 1: logo */
        int off = pass ? 0 : 3;
        for (int y = 0; y < LOGO_H; y++) {
            int yy = y0 + y + off;
            if ((unsigned)yy >= H) continue;
            const uint16_t *src = logo_rgb + y * LOGO_W;
            const uint8_t *al = logo_a + y * LOGO_W;
            uint16_t *dst = f + yy * W + x0 + off;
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
    if (fade < 256) return;
    /* czapka Mikołaja na rogu znaku; pompon lekko się kołysze */
    int hx = x0 + 36, hy = y0 + 3, s = isin((int)(t / 6)) * 2 / 256;
    uint16_t red = rgb(214, 36, 42), wh = rgb(246, 248, 252);
    tri_fill(f, hx - 11, hy + 3, hx + 11, hy + 9, hx + 13 + s, hy - 11, red);
    thick(f, hx - 11, hy + 4, hx + 11, hy + 10, 2, wh);
    ell(f, hx + 14 + s, hy - 9, 3, 3, wh);
}

/* ---------- scroller ---------- */
static const char scrolltext[] =
    "      MERRY CHRISTMAS AND A HAPPY NEW YEAR FROM SPARKSOME !      WESOLYCH SWIAT I SZCZESLIWEGO NOWEGO ROKU !      "
    "RUNNING ON THE BL-903 HANDHELD (TAIXIN TXW818, C-SKY CK803 @ 240 MHZ) ...   GRAB THE PAD:  LEFT/RIGHT = SCENE   "
    "UP/DOWN = SNOW   A = GIFT   B = LIGHTS   SELECT = WIND   START = MUSIC   HOLD SELECT+START = MENU   ...   "
    "MUSIC: JINGLE BELLS (J. L. PIERPONT, 1857), PLAYED BY MICROMOD (C) MARTIN CAMERON   FONT: FONT8X8 BY DANIEL HEPPER   ...   "
    "KEEP THE SPARK ALIVE ...      ";

static void draw_scroller(uint16_t *f, uint32_t t, int pos)
{
    int n = slen(scrolltext), base = 214;
    uint16_t rowc[16];
    for (int r = 0; r < 16; r++) rowc[r] = blend(rgb(255, 96, 80), rgb(250, 250, 255), (uint32_t)(r * 2));   /* biel → czerwień */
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
    make_glow();
    make_logo_runs();
    make_snow();
    backs[0]();

    micromod_initialise(music_mod, dac_rate());     /* częstotliwość DAC ustawiona przez gospodarza */
    micromod_set_gain(72);
    platform_init(audio_cb);

    unsigned prev_pad = 0;
    int cur = 0, scroll = 0, menu_hold = 0, pending = -1, level = 0;
    uint32_t last = ms, next = ms, t0 = ms, scene_start = ms, manual_until = ms, next_gift = ms + 9000;
    for (;;) {
        uint32_t now = ms;
        int dt = (int)(now - last);
        last = now;
        if (dt > 200) dt = 200;

        unsigned pad = pad_read(), hit = pad & ~prev_pad;
        prev_pad = pad;
        menu_hold = (menu_button() || (pad & (PAD_SELECT | PAD_START)) == (PAD_SELECT | PAD_START)) ? menu_hold + 1 : 0;
        if (menu_hold >= 25) exit_to_menu();        /* ok. 1 s trzymania */
        if ((hit & (PAD_LEFT | PAD_RIGHT)) && pending < 0) {
            pending = (scene + (hit & PAD_RIGHT ? 1 : NSCENES - 1)) % NSCENES;
            manual_until = now + 30000;
        }
        if (hit & PAD_UP && density < 5) density++;
        if (hit & PAD_DOWN && density > 0) density--;
        if (hit & PAD_A) spawn_gift();
        if (hit & PAD_B) palette = (palette + 1) & 3;
        if (hit & PAD_SELECT) wind = wind == 2 ? -2 : wind + 1;
        if (hit & PAD_START) music_on = !music_on;

        if (pending < 0 && (int)(now - manual_until) >= 0 && now - scene_start >= SCENE_MS) pending = (scene + 1) % NSCENES;
        if ((int)(now - next_gift) >= 0) { if (scene != 4) spawn_gift(); next_gift = now + 11000 + rnd() % 6000; }

        /* przejście: jasność (0..256) zmienia się najwyżej o mały krok na klatkę */
        int target = pending >= 0 ? 0 : 256, step = 256 * FRAME_MS / FADE_MS + 1;
        if (now - t0 < 1500) step = 256 * FRAME_MS / 1500 + 1;
        level = level < target ? (level + step > target ? target : level + step)
                               : (level - step < target ? target : level - step);
        if (pending >= 0 && level == 0) {
            scene = pending; pending = -1;
            backs[scene]();                         /* nowe tło liczone, gdy scena jest całkiem ciemna */
            for (int i = 0; i < NDROP; i++) drop[i].on = 0;
            scene_start = ms;
        }
        uint32_t t = now - t0;
        uint16_t *f = fb[cur];
        const uint32_t *s = (const uint32_t *)bg;
        uint32_t *d = (uint32_t *)f;
        for (int i = 0; i < W * H / 2; i += 4) { d[i] = s[i]; d[i + 1] = s[i + 1]; d[i + 2] = s[i + 2]; d[i + 3] = s[i + 3]; }
        scenes[scene](f, t);
        if (scene != 4) draw_gifts(f, t, dt);
        draw_snow(f, t, dt);
        if (level >> 4 < 16) dim_frame(f, level >> 4);
        draw_logo(f, t, t < 2000 ? (int)t * 256 / 2000 : 256);
        draw_scroller(f, t, scroll);
        scroll += 2;
        if (now - scene_start < 3000 && pending < 0) {
            const char *nm = scene_names[scene];
            text8(f, W - 8 * slen(nm) - 5, 3, nm, 0); text8(f, W - 8 * slen(nm) - 6, 2, nm, rgb(200, 210, 225));
        }

        lcd_present(f);
        cur ^= 1;
        next += FRAME_MS;
        if ((int)(ms - next) > 4 * FRAME_MS) next = ms;     /* nie nadrabiać zaległości */
        idle_until(next);
    }
}
