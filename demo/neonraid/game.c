/*
 * NEON RAID — neonowa strzelanka (fale wrogów, nurkowanie, boss) dla BL-903.
 * Własna gra w gatunku „fixed shooter” od SPARKSOME; grafika, dźwięki i muzyka
 * są generowane w programie albo przez skrypty w tools/.
 *
 * Program działa jako gość oryginalnej gry BIG EATER (sdk): jej SDK
 * inicjalizuje sprzęt, potem gra przejmuje procesor. Rysuje do bufora RGB565
 * 320×240, który sdk/platform.c wysyła na panel tak jak SDK; muzyka MOD
 * (micromod) i efekty dźwiękowe są miksowane w przerwaniu DAC.
 *
 * Sterowanie:  krzyżak  ruch            A       ogień (przytrzymaj)
 *              B        bomba           START   start / pauza
 *              SELECT+START albo przycisk menu (pin 41, w emulatorze F1) — powrót do menu
 * Na ekranie tytułowym gra sama (prosty „autopilot”), więc działa bez pada.
 *
 * Bezpieczeństwo (fotowrażliwość): brak rozbłysków całego ekranu i migania;
 * wybuchy to drobne iskry i pierścienie, bomba to rozszerzający się okrąg.
 * Rekord jest trzymany tylko w RAM (gra nie zapisuje niczego do flash).
 */
#include <stdint.h>
#include "platform.h"
#include "micromod.h"
#include "font8x8_basic.h"
#include "logo.h"
#include "slogo.h"                  /* małe logo na pasku w trakcie gry */
#include "sin.h"
#include "music.h"

#define W 320
#define H 240
#define MUS_MAIN 2                  /* pozycje w kolejności wzorców (tools/mkmusic.py) */
#define MUS_BOSS 6

void *memset(void *d, int c, unsigned n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, unsigned n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }

static uint16_t fb[2][W * H] __attribute__((aligned(8)));
static uint32_t rng = 0x1CEB00DAu;
static uint32_t frame;                        /* licznik klatek logiki */

static inline uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static inline int rndi(int n) { return (int)(rnd() % (uint32_t)n); }
static inline int isin(int a) { return sintab[a & (SIN_N - 1)]; }
static inline int icos(int a) { return sintab[(a + SIN_N / 4) & (SIN_N - 1)]; }
static inline int iabs(int v) { return v < 0 ? -v : v; }
static inline int clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static inline uint16_t rgb(int r, int g, int b)
{
    return (uint16_t)((clamp8(r) >> 3) << 11 | (clamp8(g) >> 2) << 5 | clamp8(b) >> 3);
}
static inline uint16_t blend(uint16_t fg, uint16_t bg, uint32_t a)      /* a = 0..32 */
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
static int isqrt(int v) { int r = 0, b = 1 << 28; while (b > v) b >>= 2; while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return r; }

/* ================= dźwięk: muzyka + efekty ================= */
#define MIX_MAX 1024
static short aud_mix[MIX_MAX * 2];

/* efekty generowane przy starcie (16 kHz, mono) */
#define SFX_SHOT_N 900
#define SFX_HIT_N 500
#define SFX_BOOM_N 4200
#define SFX_BIG_N 14000
#define SFX_PICK_N 2400
#define SFX_BOMB_N 10000
static int16_t sfx_shot[SFX_SHOT_N], sfx_hit[SFX_HIT_N], sfx_boom[SFX_BOOM_N], sfx_big[SFX_BIG_N],
               sfx_pick[SFX_PICK_N], sfx_bomb[SFX_BOMB_N];
#define NVOICE 5
static volatile struct { const int16_t *p; int n, pos, vol; } voice[NVOICE];
static int sfx_on = 1;

static void make_sfx(int rate)
{
    uint32_t ph = 0;
    for (int i = 0; i < SFX_SHOT_N; i++) {                    /* „piu”: opadający kwadrat, cichy */
        int f = 1700 - i * 1100 / SFX_SHOT_N;
        ph += (uint32_t)f * 65536u / rate;
        int env = (SFX_SHOT_N - i) * 256 / SFX_SHOT_N;
        sfx_shot[i] = (int16_t)(((ph >> 15) & 1 ? 1 : -1) * 900 * env / 256);
    }
    for (int i = 0; i < SFX_HIT_N; i++) {                     /* trafienie: krótki szum */
        int env = (SFX_HIT_N - i) * 256 / SFX_HIT_N;
        sfx_hit[i] = (int16_t)(((int)(rnd() & 2047) - 1024) * 2 * env / 256);
    }
    int lp = 0;
    for (int i = 0; i < SFX_BOOM_N; i++) {                    /* wybuch: szum filtrowany + uderzenie */
        int env = (SFX_BOOM_N - i) * 256 / SFX_BOOM_N; env = env * env / 256;
        lp += (((int)(rnd() & 4095) - 2048) - lp) / 4;
        ph += (uint32_t)(140 - i * 90 / SFX_BOOM_N) * 65536u / rate;
        sfx_boom[i] = (int16_t)((lp * 3 + isin((int)(ph >> 6)) * 14) * env / 256);
    }
    lp = 0;
    for (int i = 0; i < SFX_BIG_N; i++) {                     /* duży wybuch: niższy, dłuższy */
        int env = (SFX_BIG_N - i) * 256 / SFX_BIG_N; env = env * env / 256;
        lp += (((int)(rnd() & 4095) - 2048) - lp) / 10;
        ph += (uint32_t)(90 - i * 50 / SFX_BIG_N) * 65536u / rate;
        sfx_big[i] = (int16_t)((lp * 5 + isin((int)(ph >> 6)) * 20) * env / 256);
    }
    static const int notes[3] = { 880, 1109, 1319 };          /* zebranie: arpeggio A-dur */
    for (int i = 0; i < SFX_PICK_N; i++) {
        int k = i * 3 / SFX_PICK_N, env = 256 - (i % (SFX_PICK_N / 3)) * 160 / (SFX_PICK_N / 3);
        ph += (uint32_t)notes[k] * 65536u / rate;
        int tri = (int)((ph >> 6) & 1023); tri = tri < 512 ? tri - 256 : 767 - tri;
        sfx_pick[i] = (int16_t)(tri * 9 * env / 256);
    }
    lp = 0;
    for (int i = 0; i < SFX_BOMB_N; i++) {                    /* bomba: opadający ton + szum */
        int env = (SFX_BOMB_N - i) * 256 / SFX_BOMB_N;
        ph += (uint32_t)(420 - i * 360 / SFX_BOMB_N) * 65536u / rate;
        lp += (((int)(rnd() & 4095) - 2048) - lp) / 6;
        sfx_bomb[i] = (int16_t)((isin((int)(ph >> 6)) * 22 + lp * 2) * env / 256);
    }
}

static void sfx(const int16_t *p, int n, int vol, int slot)
{
    if (!sfx_on) return;
    irq_off();
    int v = slot;
    if (v < 0) {                                               /* wolny głos albo najstarszy */
        v = 1;
        for (int i = 1; i < NVOICE; i++) {
            if (!voice[i].p) { v = i; break; }
            if (voice[i].pos > voice[v].pos) v = i;
        }
    }
    voice[v].p = p; voice[v].n = n; voice[v].pos = 0; voice[v].vol = vol;
    irq_on();
}
#define SFX(name, vol, slot) sfx(sfx_##name, (int)(sizeof sfx_##name / 2), vol, slot)

/* wołane z przerwania DAC: muzyka (stereo -> mono) + efekty */
static void audio_cb(int16_t *dst, int n)
{
    if (n > MIX_MAX) n = MIX_MAX;
    for (int i = 0; i < n * 2; i++) aud_mix[i] = 0;
    micromod_get_audio(aud_mix, n);
    for (int i = 0; i < n; i++) dst[i] = (int16_t)((aud_mix[2 * i] + aud_mix[2 * i + 1]) >> 1);
    for (int v = 0; v < NVOICE; v++) {
        const int16_t *p = voice[v].p;
        if (!p) continue;
        int pos = voice[v].pos, len = voice[v].n, vol = voice[v].vol;
        for (int i = 0; i < n && pos < len; i++, pos++) {
            int s = dst[i] + (p[pos] * vol >> 8);
            dst[i] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
        voice[v].pos = pos;
        if (pos >= len) voice[v].p = 0;
    }
}

static int music_pos = -1;
static void music_to(int pos)
{
    if (pos == music_pos) return;
    music_pos = pos;
    irq_off();
    micromod_set_position(pos);
    irq_on();
}

/* ================= rysowanie na „płótnie” (ekran albo sprite) ================= */
static uint16_t *cv;
static int cvw = W, cvh = H;

static inline void pset(int x, int y, uint16_t c) { if ((unsigned)x < (unsigned)cvw && (unsigned)y < (unsigned)cvh) cv[y * cvw + x] = c; }
static inline void padd(int x, int y, uint16_t c) { if ((unsigned)x < (unsigned)cvw && (unsigned)y < (unsigned)cvh) cv[y * cvw + x] = add565(cv[y * cvw + x], c); }

static void line_add(int x0, int y0, int x1, int y1, uint16_t c)
{
    int dx = iabs(x1 - x0), dy = -iabs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (int n = 0; n < 1024; n++) {
        padd(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void neon_line(int x0, int y0, int x1, int y1, uint16_t glow, uint16_t core)
{
    line_add(x0 - 1, y0, x1 - 1, y1, glow); line_add(x0 + 1, y0, x1 + 1, y1, glow);
    line_add(x0, y0 - 1, x1, y1 - 1, glow); line_add(x0, y0 + 1, x1, y1 + 1, glow);
    line_add(x0, y0, x1, y1, core);
}
static void circle_add(int cx, int cy, int r, uint16_t c)
{
    int x = r, y = 0, e = 1 - r;
    while (x >= y) {
        padd(cx + x, cy + y, c); padd(cx - x, cy + y, c); padd(cx + x, cy - y, c); padd(cx - x, cy - y, c);
        if (x != y) { padd(cx + y, cy + x, c); padd(cx - y, cy + x, c); padd(cx + y, cy - x, c); padd(cx - y, cy - x, c); }
        y++;
        if (e < 0) e += 2 * y + 1; else { x--; e += 2 * (y - x) + 1; }
    }
}
static void neon_circle(int cx, int cy, int r, uint16_t glow, uint16_t core)
{
    if (r > 1) circle_add(cx, cy, r - 1, glow);
    circle_add(cx, cy, r + 1, glow);
    circle_add(cx, cy, r, core);
}

static void text8(int x, int y, const char *s, uint16_t c)
{
    for (; *s; s++, x += 8) {
        const char *g = font8x8_basic[(unsigned char)*s & 127];
        for (int r = 0; r < 8; r++)
            for (int k = 0; k < 8; k++)
                if (g[r] >> k & 1) pset(x + k, y + r, c);
    }
}
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void text8c(int y, const char *s, uint16_t c) { text8((W - 8 * slen(s)) / 2 + 1, y + 1, s, 0); text8((W - 8 * slen(s)) / 2, y, s, c); }

/* duży napis: każdy piksel czcionki to blok sc×sc, gradient od góry do dołu, cień */
static void text_big(int x, int y, const char *s, int sc, uint16_t top, uint16_t bot)
{
    for (int pass = 0; pass < 2; pass++) {
        int ox = pass ? 0 : sc / 2 + 1, oy = ox;
        for (const char *p = s; *p; p++) {
            const char *g = font8x8_basic[(unsigned char)*p & 127];
            int cx = x + (int)(p - s) * 8 * sc;
            for (int r = 0; r < 8; r++) {
                uint16_t c = pass ? blend(bot, top, (uint32_t)(r * 32 / 7)) : 0;
                for (int k = 0; k < 8; k++) {
                    if (!(g[r] >> k & 1)) continue;
                    for (int yy = 0; yy < sc; yy++)
                        for (int xx = 0; xx < sc; xx++) pset(cx + k * sc + xx + ox, y + r * sc + yy + oy, c);
                }
            }
        }
    }
}
static void text_bigc(int y, const char *s, int sc, uint16_t top, uint16_t bot) { text_big((W - slen(s) * 8 * sc) / 2, y, s, sc, top, bot); }

static void utoa_pad(char *out, uint32_t v, int digits)
{
    for (int i = digits - 1; i >= 0; i--) { out[i] = (char)('0' + v % 10); v /= 10; }
    out[digits] = 0;
}
static char *strcat_(char *d, const char *s) { char *p = d; while (*p) p++; while ((*p++ = *s++)) ; return d; }

/* ================= sprite'y (prerenderowane przy starcie) ================= */
typedef struct { uint16_t w, h; uint32_t off; } Spr;
static uint16_t atlas[56000];
static Spr spr[48];
static int nspr;
static uint32_t atlas_used;

static int spr_begin(int w, int h)
{
    Spr *s = &spr[nspr];
    s->w = (uint16_t)w; s->h = (uint16_t)h; s->off = atlas_used;
    atlas_used += (uint32_t)(w * h);
    cv = atlas + s->off; cvw = w; cvh = h;
    for (int i = 0; i < w * h; i++) cv[i] = 0;
    return nspr++;
}
static void to_screen(uint16_t *f) { cv = f; cvw = W; cvh = H; }

static void blit_add(int id, int cx, int cy)
{
    const Spr *s = &spr[id];
    int x0 = cx - s->w / 2, y0 = cy - s->h / 2;
    int xa = x0 < 0 ? -x0 : 0, xb = x0 + s->w > W ? W - x0 : s->w;
    for (int y = 0; y < s->h; y++) {
        int yy = y0 + y;
        if ((unsigned)yy >= H) continue;
        const uint16_t *src = atlas + s->off + y * s->w;
        uint16_t *dst = cv + yy * W + x0;
        for (int x = xa; x < xb; x++) { uint16_t c = src[x]; if (c) dst[x] = add565(dst[x], c); }
    }
}
static void blit(int id, int cx, int cy)
{
    const Spr *s = &spr[id];
    int x0 = cx - s->w / 2, y0 = cy - s->h / 2;
    int xa = x0 < 0 ? -x0 : 0, xb = x0 + s->w > W ? W - x0 : s->w;
    for (int y = 0; y < s->h; y++) {
        int yy = y0 + y;
        if ((unsigned)yy >= H) continue;
        const uint16_t *src = atlas + s->off + y * s->w;
        uint16_t *dst = cv + yy * W + x0;
        for (int x = xa; x < xb; x++) { uint16_t c = src[x]; if (c) dst[x] = c; }
    }
}

/* myśliwiec z dema SPARKSOME (własny projekt): prawa połowa konturu, dziób w -y */
static const int8_t ship_half[][2] = {
    {0, -30}, {3, -21}, {4, -11}, {7, -5}, {8, 3}, {25, 13}, {25, 18}, {9, 16},
    {8, 22}, {13, 28}, {13, 31}, {4, 28}, {0, 30},
};
static const int8_t ship_detail[][4] = {
    {0, -19, 3, -11}, {3, -11, 0, -6}, {0, -6, -3, -11}, {-3, -11, 0, -19},
    {8, 3, 8, 16}, {-8, 3, -8, 16}, {4, -2, 4, 24}, {-4, -2, -4, 24},
};
static void ship_shape(int cx, int cy, int fx, int fy, int s, int flen,
                       uint16_t glow, uint16_t core, uint16_t dglow, uint16_t dcore)
{
    int rx = -fy, ry = fx;
#define TX(X, Y) (cx + (((X) * rx - (Y) * fx) >> 8) * s / 256)
#define TY(X, Y) (cy + (((X) * ry - (Y) * fy) >> 8) * s / 256)
    if (flen)
        for (int side = -1; side <= 1; side += 2) {
            int ex = side * 4;
            for (int k = -2; k <= 2; k++) {
                int len = flen - iabs(k) * 2;
                line_add(TX(ex + k / 2, 29), TY(ex + k / 2, 29), TX(ex, 29 + len), TY(ex, 29 + len), k ? rgb(70, 30, 0) : rgb(110, 70, 10));
            }
        }
    for (int m = -1; m <= 1; m += 2)
        for (unsigned i = 0; i + 1 < sizeof ship_half / sizeof ship_half[0]; i++) {
            int x0 = ship_half[i][0] * m, y0 = ship_half[i][1], x1 = ship_half[i + 1][0] * m, y1 = ship_half[i + 1][1];
            neon_line(TX(x0, y0), TY(x0, y0), TX(x1, y1), TY(x1, y1), glow, core);
        }
    for (unsigned i = 0; i < sizeof ship_detail / sizeof ship_detail[0]; i++) {
        const int8_t *d = ship_detail[i];
        neon_line(TX(d[0], d[1]), TY(d[0], d[1]), TX(d[2], d[3]), TY(d[2], d[3]), dglow, dcore);
    }
#undef TX
#undef TY
}

static void poly_neon(const int *px, const int *py, int n, uint16_t glow, uint16_t core)
{
    for (int i = 0; i < n; i++) neon_line(px[i], py[i], px[(i + 1) % n], py[(i + 1) % n], glow, core);
}

/* świecąca kula (pocisk wroga) */
static void orb_shape(int cx, int cy, int r, int cr, int cg, int cb)
{
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++) {
            int d2 = x * x + y * y, R2 = r * r;
            if (d2 > R2) continue;
            int k = 256 - d2 * 256 / R2; k = k * k / 256;
            int core = d2 <= 2 ? 200 : 0;
            padd(cx + x, cy + y, rgb(cr * k / 256 + core, cg * k / 256 + core, cb * k / 256 + core));
        }
}

/* znak w rombie (power-up) */
static void pickup_shape(int sz, char ch, uint16_t glow, uint16_t core)
{
    int c = sz / 2, r = sz / 2 - 3;
    int px[4] = { c, c + r, c, c - r }, py[4] = { c - r, c, c + r, c };
    poly_neon(px, py, 4, glow, core);
    const char *g = font8x8_basic[(unsigned char)ch];
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) if (g[y] >> x & 1) pset(c - 4 + x, c - 4 + y, rgb(240, 255, 240));
}

enum { E_DART, E_SAUCER, E_SPIN, E_TANK, NETYPE };
static int SP_PLAYER, SP_DART, SP_SAUCER, SP_SPIN, SP_TANK, SP_BOSS, SP_ORB, SP_ORB2, SP_STAR, SP_POW, SP_BOMB, SP_LIFE;
#define SPIN_FR 8
#define STAR_FR 6

static void make_sprites(void)
{
    /* gracz: trzy klatki przechyłu */
    for (int k = -1; k <= 1; k++) {
        int id = spr_begin(34, 36);
        if (k == -1) SP_PLAYER = id;
        int fx = k * 70, fy = -246;
        ship_shape(17, 17, fx, fy, 116, 0, rgb(0, 60, 20), rgb(120, 255, 150), rgb(0, 30, 12), rgb(50, 140, 80));
    }
    /* zwiad (cyjan), dziób w dół; dwie klatki płomieni */
    for (int k = 0; k < 2; k++) {
        int id = spr_begin(26, 28);
        if (!k) SP_DART = id;
        ship_shape(13, 13, 0, 256, 84, k ? 9 : 6, rgb(0, 40, 60), rgb(110, 220, 255), rgb(0, 20, 30), rgb(40, 110, 150));
    }
    /* spodek (magenta): elipsa, kopuła, światła na zmianę */
    for (int k = 0; k < 2; k++) {
        int id = spr_begin(32, 22);
        if (!k) SP_SAUCER = id;
        uint16_t g = rgb(60, 0, 50), c = rgb(255, 110, 230);
        int px[16], py[16];
        for (int i = 0; i < 16; i++) { int a = i * SIN_N / 16; px[i] = 16 + icos(a) * 13 / 256; py[i] = 13 + isin(a) * 5 / 256; }
        poly_neon(px, py, 16, g, c);
        for (int i = 0; i < 9; i++) { int a = SIN_N / 2 + i * SIN_N / 16; px[i] = 16 + icos(a) * 7 / 256; py[i] = 11 + isin(a) * 7 / 256; }
        for (int i = 0; i + 1 < 9; i++) neon_line(px[i], py[i], px[i + 1], py[i + 1], rgb(30, 20, 60), rgb(170, 150, 255));
        for (int i = 0; i < 3; i++) {
            int on = (i + k) & 1;
            orb_shape(9 + i * 7, 14, 2, on ? 255 : 90, on ? 230 : 60, on ? 120 : 40);
        }
    }
    /* wirnik (pomarańcz): gwiazda czteroramienna, 8 klatek obrotu o 90° */
    for (int k = 0; k < SPIN_FR; k++) {
        int id = spr_begin(28, 28);
        if (!k) SP_SPIN = id;
        int px[8], py[8];
        for (int i = 0; i < 8; i++) {
            int a = k * (SIN_N / 4) / SPIN_FR + i * SIN_N / 8, r = i & 1 ? 4 : 11;
            px[i] = 14 + icos(a) * r / 256; py[i] = 14 + isin(a) * r / 256;
        }
        poly_neon(px, py, 8, rgb(70, 30, 0), rgb(255, 170, 60));
        neon_circle(14, 14, 2, rgb(60, 40, 0), rgb(255, 230, 150));
    }
    /* krążownik (limonka): sześciokąt z rdzeniem i działkami */
    for (int k = 0; k < 2; k++) {
        int id = spr_begin(30, 30);
        if (!k) SP_TANK = id;
        int px[6], py[6], qx[6], qy[6];
        for (int i = 0; i < 6; i++) {
            int a = i * SIN_N / 6;
            px[i] = 15 + icos(a) * 12 / 256; py[i] = 14 + isin(a) * 11 / 256;
            qx[i] = 15 + icos(a + SIN_N / 12) * 6 / 256; qy[i] = 14 + isin(a + SIN_N / 12) * 6 / 256;
        }
        poly_neon(px, py, 6, rgb(30, 60, 0), rgb(190, 255, 90));
        poly_neon(qx, qy, 6, rgb(20, 40, 0), rgb(120, 190, 60));
        neon_line(9, 22, 9, 27, rgb(30, 60, 0), rgb(190, 255, 90));
        neon_line(21, 22, 21, 27, rgb(30, 60, 0), rgb(190, 255, 90));
        orb_shape(15, 14, k ? 3 : 2, 255, 255, 120);
    }
    /* boss: duży okręt (magenta + cyjan), rdzeń dorysowywany na żywo */
    {
        SP_BOSS = spr_begin(168, 64);
        static const int8_t hull[][2] = { {0, -24}, {18, -26}, {38, -18}, {60, -8}, {78, 2}, {72, 8}, {56, 6},
                                          {44, 14}, {30, 24}, {14, 26}, {6, 18}, {0, 20} };
        int n = (int)(sizeof hull / sizeof hull[0]), cx = 84, cy = 30;
        for (int m = -1; m <= 1; m += 2)
            for (int i = 0; i + 1 < n; i++)
                neon_line(cx + hull[i][0] * m, cy + hull[i][1], cx + hull[i + 1][0] * m, cy + hull[i + 1][1], rgb(60, 0, 60), rgb(255, 100, 240));
        static const int8_t det[][4] = { {18, -18, 36, -10}, {36, -10, 60, -4}, {14, 12, 30, 16}, {30, 16, 44, 8},
                                         {44, 8, 64, 4}, {10, -12, 18, 0}, {18, 0, 10, 12} };
        for (int m = -1; m <= 1; m += 2)
            for (unsigned i = 0; i < sizeof det / sizeof det[0]; i++)
                neon_line(cx + det[i][0] * m, cy + det[i][1], cx + det[i][2] * m, cy + det[i][3], rgb(0, 30, 50), rgb(90, 200, 255));
        for (int m = -1; m <= 1; m += 2) {               /* działka */
            neon_circle(cx + 40 * m, cy + 12, 4, rgb(50, 30, 0), rgb(255, 180, 80));
            neon_line(cx + 40 * m, cy + 16, cx + 40 * m, cy + 22, rgb(50, 30, 0), rgb(255, 180, 80));
        }
        neon_circle(cx, cy, 12, rgb(40, 0, 50), rgb(220, 120, 255));
    }
    SP_ORB = spr_begin(11, 11);  orb_shape(5, 5, 5, 255, 60, 200);
    SP_ORB2 = spr_begin(11, 11); orb_shape(5, 5, 5, 255, 140, 30);
    for (int k = 0; k < STAR_FR; k++) {                  /* gwiazdka bonusowa */
        int id = spr_begin(22, 22);
        if (!k) SP_STAR = id;
        int px[10], py[10];
        for (int i = 0; i < 10; i++) {
            int rr = i & 1 ? 3 : 8, an = k * (SIN_N / 5) / STAR_FR + i * SIN_N / 10 - SIN_N / 4;
            px[i] = 11 + icos(an) * rr / 256; py[i] = 11 + isin(an) * rr / 256;
        }
        poly_neon(px, py, 10, rgb(60, 40, 0), rgb(255, 210, 80));
    }
    SP_POW = spr_begin(24, 24);  pickup_shape(24, 'P', rgb(0, 60, 20), rgb(120, 255, 150));
    SP_BOMB = spr_begin(24, 24); pickup_shape(24, 'B', rgb(0, 40, 60), rgb(110, 220, 255));
    SP_LIFE = spr_begin(16, 18);
    ship_shape(8, 9, 0, -256, 58, 0, rgb(0, 40, 14), rgb(100, 220, 130), 0, 0);
}

/* ================= tło: siatka i gwiazdy ================= */
#define NSTAR 140
static int16_t st_x[NSTAR], st_y[NSTAR];
static void make_stars(void) { for (int i = 0; i < NSTAR; i++) { st_x[i] = (int16_t)rndi(W); st_y[i] = (int16_t)rndi(H * 4); } }
static void draw_background(uint16_t *f, uint32_t t)
{
    uint32_t cc = rgb(2, 3, 8), *p = (uint32_t *)f;
    cc |= cc << 16;
    for (int i = 0; i < W * H / 2; i += 4) { p[i] = cc; p[i + 1] = cc; p[i + 2] = cc; p[i + 3] = cc; }
    uint16_t gc = rgb(0, 26, 16);
    int gy = (int)(t / 2) % 32;
    for (int x = 16; x < W; x += 32) for (int y = 0; y < H; y++) f[y * W + x] = gc;
    for (int y = gy; y < H; y += 32) { uint16_t *q = f + y * W; for (int x = 0; x < W; x++) q[x] = gc; }
    for (int i = 0; i < NSTAR; i++) {
        int layer = i % 3;
        int y = (st_y[i] + (int)t * (layer + 1) / 2) % H;
        int l = 60 + layer * 60;
        f[y * W + st_x[i]] = rgb(l, l, l + 30);
    }
}

/* ================= logo SPARKSOME (RLE) ================= */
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
static void draw_logo(uint16_t *f, int y0)
{
    int x0 = (W - LOGO_W) / 2;
    for (int y = 0; y < LOGO_H; y++) {
        int yy = y0 + y;
        if ((unsigned)yy >= H) continue;
        const uint16_t *src = logo_rgb + y * LOGO_W;
        const uint8_t *al = logo_a + y * LOGO_W;
        uint16_t *dst = f + yy * W + x0;
        for (int r = row_first[y]; r < row_first[y + 1]; r++)
            for (int x = run_x[r], e = x + run_n[r]; x < e; x++)
                dst[x] = al[x] >= 248 ? src[x] : blend(src[x], dst[x], (uint32_t)al[x] >> 3);
    }
}

/* ściemnienie całej klatki do k/16 jasności (przejścia między ekranami) */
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

/* małe logo na dolnym pasku, lekko przygaszone */
static void draw_small_logo(uint16_t *f, int cx, int y0)
{
    int x0 = cx - SLOGO_W / 2;
    for (int y = 0; y < SLOGO_H; y++) {
        uint16_t *dst = f + (y0 + y) * W + x0;
        const uint16_t *src = slogo_rgb + y * SLOGO_W;
        const uint8_t *al = slogo_a + y * SLOGO_W;
        for (int x = 0; x < SLOGO_W; x++)
            if (al[x]) dst[x] = blend(src[x], dst[x], (uint32_t)al[x] * 26 / 256);
    }
}

/* przyciemnienie prostokąta o połowę (pod napisy) */
static void shade_rect(uint16_t *f, int y0, int y1)
{
    if (y0 < 0) y0 = 0; if (y1 > H) y1 = H;
    uint32_t *p = (uint32_t *)(f + y0 * W);
    for (int i = 0; i < (y1 - y0) * W / 2; i++) p[i] = (p[i] >> 1) & 0x7BEF7BEFu;
}

/* ================= obiekty gry ================= */
#define Q 8                                   /* pozycje w 1/256 piksela */
#define NPB 48
#define NEB 72
#define NEN 40
#define NPART 240
#define NRING 16
#define NPICK 12
#define NPOP 10

typedef struct { int x, y, vx, vy; uint8_t on, kind; } Bullet;
static Bullet pb[NPB], eb[NEB];

enum { S_OFF, S_WAIT, S_ENTER, S_FORM, S_DIVE, S_RETURN };
typedef struct {
    uint8_t on, type, state, row, col, side, bombed, freeflier;
    int16_t hp;
    int x, y;                                  /* Q8 */
    int t, dur, delay, fired;
    int x0, y0, ax, ay, bx, by;                /* krzywa Béziera: start, kontrola, koniec (piksele) */
} Enemy;
static Enemy en[NEN];

typedef struct { int x, y, vx, vy; int16_t life, max; uint16_t c; } Part;
static Part part[NPART];
typedef struct { int x, y, r, dr; int16_t life, max; uint16_t glow, core; } Ring;
static Ring ring[NRING];
typedef struct { int x, y, kind, on, t; } Pick;
static Pick pick[NPICK];
typedef struct { int x, y, life; char txt[8]; } Pop;
static Pop pop[NPOP];

static const struct { int hp, pts; uint16_t col; } etype[NETYPE] = {
    { 1, 100, 0 }, { 2, 150, 0 }, { 2, 200, 0 }, { 4, 300, 0 },
};
static uint16_t ecol[NETYPE];

/* gracz i stan gry */
enum { G_TITLE, G_PLAY, G_OVER };
static int gstate, attract, paused;
static int px_, py_, alive, respawn, invul, lives, bombs, weapon, fire_cd, tilt;
static uint32_t score, hiscore = 10000, next_life;
static int wave, wave_t, clear_t, banner_t, over_t;
static char banner[24], banner2[24];
static int form_cols, form_rows, dive_iv, dive_t, fire_p, orb_speed;
static int bomb_r, bomb_on;
static struct { int on, x, y, hp, max, t, dying, level, hitc; } boss;

static void spawn_part(int x, int y, int n, int spd, uint16_t c, int life)
{
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < NPART; i++) {
            if (part[i].life > 0) continue;
            int a = rndi(SIN_N), v = spd / 2 + rndi(spd);
            part[i].x = x; part[i].y = y;
            part[i].vx = icos(a) * v / 256; part[i].vy = isin(a) * v / 256;
            part[i].max = part[i].life = (int16_t)(life / 2 + rndi(life));
            part[i].c = c;
            break;
        }
    }
}
static void spawn_ring(int x, int y, int r, int dr, int life, uint16_t glow, uint16_t core)
{
    for (int i = 0; i < NRING; i++)
        if (ring[i].life <= 0) {
            ring[i].x = x; ring[i].y = y; ring[i].r = r << 4; ring[i].dr = dr;
            ring[i].life = ring[i].max = (int16_t)life; ring[i].glow = glow; ring[i].core = core;
            return;
        }
}
static void spawn_pop(int x, int y, uint32_t v)
{
    if (attract) return;
    for (int i = 0; i < NPOP; i++)
        if (pop[i].life <= 0) {
            char *p = pop[i].txt; int d = 0; uint32_t t = v;
            do { d++; t /= 10; } while (t);
            p[0] = '+'; for (int k = d; k >= 1; k--) { p[k] = (char)('0' + v % 10); v /= 10; } p[d + 1] = 0;
            pop[i].x = x - (d + 1) * 4; pop[i].y = y; pop[i].life = 40;
            return;
        }
}
static void spawn_pick(int x, int y, int kind)
{
    for (int i = 0; i < NPICK; i++)
        if (!pick[i].on) { pick[i].on = 1; pick[i].x = x << Q; pick[i].y = y << Q; pick[i].kind = kind; pick[i].t = rndi(SIN_N); return; }
}
static void add_score(uint32_t v)
{
    if (attract) return;
    score += v;
    if (score >= next_life) { next_life += 20000; if (lives < 6) lives++; }
    if (score > hiscore) hiscore = score;
}
static void enemy_bullet(int x, int y, int vx, int vy, int kind)
{
    for (int i = 0; i < NEB; i++)
        if (!eb[i].on) { eb[i].on = 1; eb[i].kind = (uint8_t)kind; eb[i].x = x; eb[i].y = y; eb[i].vx = vx; eb[i].vy = vy; return; }
}
static void aim_bullet(int x, int y, int spread, int kind)       /* x, y w Q8; spread w krokach SIN_N */
{
    int dx = (px_ - x) >> Q, dy = (py_ - y) >> Q;
    int len = isqrt(dx * dx + dy * dy); if (len < 1) len = 1;
    int vx = dx * orb_speed / len, vy = dy * orb_speed / len;
    if (spread) {
        int c = icos(spread), s = isin(spread);
        int rx = (vx * c - vy * s) / 256, ry = (vx * s + vy * c) / 256;
        vx = rx; vy = ry;
    }
    enemy_bullet(x, y, vx, vy, kind);
}

/* ---------- fale ---------- */
static const uint8_t wave_rows[4][4] = {
    { E_SAUCER, E_DART, E_DART, 255 },
    { E_SAUCER, E_SPIN, E_DART, E_DART },
    { E_TANK, E_SAUCER, E_SPIN, E_DART },
    { E_TANK, E_SPIN, E_SAUCER, E_DART },
};
static int form_x(void) { return (W / 2 << Q) + isin((int)frame * 3) * 26; }
static void slot_pos(const Enemy *e, int *x, int *y)
{
    *x = form_x() + ((e->col * 2 - (form_cols - 1)) * 15 << Q);
    *y = ((30 + e->row * 24) << Q) + isin((int)frame * 5 + e->col * 60) * 2;
}

static void start_wave(void)
{
    wave++;
    int d = wave - 1;
    dive_iv = 110 - d * 7; if (dive_iv < 28) dive_iv = 28;
    fire_p = 90 + d * 30; if (fire_p > 520) fire_p = 520;
    orb_speed = 380 + d * 24; if (orb_speed > 760) orb_speed = 760;
    dive_t = 120;
    for (int i = 0; i < NEN; i++) en[i].on = 0;
    if (wave % 5 == 0) {                                     /* boss */
        boss.on = 1; boss.level = wave / 5;
        boss.max = boss.hp = 110 + 70 * (boss.level - 1);
        boss.x = W / 2 << Q; boss.y = -50 << Q; boss.t = 0; boss.dying = 0; boss.hitc = 0;
        if (!attract) music_to(MUS_BOSS);
        for (int i = 0; i < 24; i++) banner[i] = banner2[i] = 0;
        strcat_(banner, "WARNING");
        strcat_(banner2, "MOTHERSHIP APPROACHING");
    } else {
        const uint8_t *rows = wave_rows[(wave - 1 - wave / 5) % 4];
        form_rows = rows[3] == 255 ? 3 : 4;
        form_cols = 6 + (wave > 3) + (wave > 7);
        int n = 0;
        for (int r = 0; r < form_rows; r++)
            for (int c = 0; c < form_cols && n < NEN; c++, n++) {
                Enemy *e = &en[n];
                memset(e, 0, sizeof *e);
                e->on = 1; e->type = rows[r]; e->row = (uint8_t)r; e->col = (uint8_t)c;
                e->hp = (int16_t)(etype[e->type].hp + (wave > 10));
                e->state = S_WAIT; e->side = (uint8_t)((r & 1) ^ (c >= form_cols / 2));
                e->delay = 20 + (r * form_cols + (e->side ? form_cols - 1 - c : c)) * 7;
            }
        char num[4]; utoa_pad(num, (uint32_t)wave, 2);
        for (int i = 0; i < 24; i++) banner[i] = banner2[i] = 0;
        strcat_(banner, "WAVE "); strcat_(banner, num);
        strcat_(banner2, wave == 1 ? "GET READY" : "INCOMING");
    }
    banner_t = 75;
    wave_t = 0; clear_t = 0;
}

static void new_game(int is_attract)
{
    attract = is_attract;
    sfx_on = !is_attract;
    memset(en, 0, sizeof en); memset(pb, 0, sizeof pb); memset(eb, 0, sizeof eb);
    memset(part, 0, sizeof part); memset(ring, 0, sizeof ring); memset(pick, 0, sizeof pick); memset(pop, 0, sizeof pop);
    boss.on = 0;
    score = 0; next_life = 20000;
    lives = 3; bombs = 2; weapon = 1; alive = 1; respawn = 0; invul = 90; fire_cd = 0;
    px_ = W / 2 << Q; py_ = 200 << Q;
#ifndef START_WAVE
#define START_WAVE 1                          /* testy: make EXTRA=-DSTART_WAVE=5 */
#endif
    wave = START_WAVE - 1; bomb_on = 0; paused = 0;
    if (!attract || music_pos >= MUS_BOSS) music_to(MUS_MAIN);
    start_wave();
}

static void kill_player(void)
{
    alive = 0; respawn = 70;
    spawn_part(px_, py_, 50, 900, rgb(140, 255, 160), 40);
    spawn_part(px_, py_, 30, 600, rgb(255, 170, 60), 30);
    spawn_ring(px_ >> Q, py_ >> Q, 4, 40, 24, rgb(0, 50, 20), rgb(120, 255, 150));
    SFX(big, 230, -1);
    if (weapon > 1) weapon--;
    lives--;
}

static void enemy_die(Enemy *e)
{
    int x = e->x, y = e->y;
    e->on = 0;
    add_score((uint32_t)etype[e->type].pts * (e->state == S_DIVE ? 2 : 1));
    spawn_pop(x >> Q, (y >> Q) - 6, (uint32_t)etype[e->type].pts * (e->state == S_DIVE ? 2 : 1));
    spawn_part(x, y, 22, 700, ecol[e->type], 26);
    spawn_ring(x >> Q, y >> Q, 3, 28, 14, blend(ecol[e->type], 0, 8), ecol[e->type]);
    SFX(boom, 150, -1);
    int r = rndi(100);
    if (r < 8) spawn_pick(x >> Q, y >> Q, 1);
    else if (r < 11) spawn_pick(x >> Q, y >> Q, 2);
    else if (r < 24) spawn_pick(x >> Q, y >> Q, 0);
}

static void start_dive(Enemy *e)
{
    int x = e->x >> Q, y = e->y >> Q, tx = (px_ >> Q) + rndi(60) - 30;
    int side = x < W / 2 ? 1 : -1;
    e->state = S_DIVE; e->t = 0; e->fired = 0;
    e->dur = e->type == E_TANK ? 150 : e->type == E_DART ? 95 : 115;
    e->x0 = x; e->y0 = y;
    e->ax = x + side * (60 + rndi(40)); e->ay = y + 90;
    e->bx = tx; e->by = H + 30;
}

/* kwadratowa krzywa Béziera w pikselach, u = 0..256; wynik w Q8 */
static int bez(int p0, int p1, int p2, int u)
{
    int v = 256 - u;
    return (v * v * p0 + 2 * u * v * p1 + u * u * p2) >> 8;
}

static void update_enemies(void)
{
    for (int i = 0; i < NEN; i++) {
        Enemy *e = &en[i];
        if (!e->on) continue;
        int sx, sy;
        slot_pos(e, &sx, &sy);
        switch (e->state) {
        case S_WAIT:
            if (--e->delay <= 0) {
                e->state = S_ENTER; e->t = 0; e->dur = 70;
                e->x0 = e->side ? W + 20 : -20; e->y0 = -20;                /* start w górnym rogu */
                e->ax = e->side ? 60 : W - 60; e->ay = 190;                 /* zawijas przez środek */
            }
            break;
        case S_ENTER: {
            int u = e->t * 256 / e->dur;
            e->x = bez(e->x0, e->ax, sx >> Q, u); e->y = bez(e->y0, e->ay, sy >> Q, u);
            if (++e->t > e->dur) e->state = S_FORM;
            break;
        }
        case S_FORM:
            e->x = sx; e->y = sy;
            if (alive && (int)(rnd() & 65535) < fire_p / (form_rows * form_cols / 8 + 1)) {
                if (e->type == E_TANK) { aim_bullet(e->x, e->y + (8 << Q), -40, 1); aim_bullet(e->x, e->y + (8 << Q), 40, 1); }
                else aim_bullet(e->x, e->y + (6 << Q), 0, 0);
            }
            break;
        case S_DIVE: {
            int u = e->t * 256 / e->dur;
            e->x = bez(e->x0, e->ax, e->bx, u); e->y = bez(e->y0, e->ay, e->by, u);
            if (e->type == E_SPIN) e->x += isin(e->t * 24) * 24;
            if (!e->fired && e->t >= e->dur / 3 && alive) {
                e->fired = 1;
                if (e->type == E_TANK) { aim_bullet(e->x, e->y, -60, 1); aim_bullet(e->x, e->y, 0, 1); aim_bullet(e->x, e->y, 60, 1); }
                else aim_bullet(e->x, e->y, 0, e->type == E_SPIN);
            }
            if (++e->t > e->dur) {
                if (e->freeflier) { e->on = 0; break; }
                e->state = S_RETURN; e->t = 0; e->dur = 50;
            }
            break;
        }
        case S_RETURN: {
            int u = e->t * 256 / e->dur;
            int y0 = -24 << Q;
            e->x = sx; e->y = y0 + (int)((int64_t)(sy - y0) * u / 256);
            if (++e->t > e->dur) e->state = S_FORM;
            break;
        }
        }
        if (e->state != S_WAIT && alive && !invul) {
            int dx = iabs((e->x - px_) >> Q), dy = iabs((e->y - py_) >> Q);
            if (dx < 12 && dy < 12) { e->hp = 0; enemy_die(e); kill_player(); }
        }
    }
    /* wybór nurkujących */
    if (alive && !boss.on && --dive_t <= 0) {
        dive_t = dive_iv + rndi(dive_iv);
        int cand[NEN], n = 0;
        for (int i = 0; i < NEN; i++) if (en[i].on && en[i].state == S_FORM) cand[n++] = i;
        int k = wave > 3 && rndi(3) == 0 ? 2 : 1;
        while (k-- && n) {
            int j = rndi(n);
            Enemy *e = &en[cand[j]];
            cand[j] = cand[--n];
            start_dive(e);
        }
    }
}

/* ---------- boss ---------- */
static void boss_fire_ring(int n, int kind)
{
    for (int k = 0; k < n; k++) {
        int a = k * SIN_N / n + (int)frame * 7;
        enemy_bullet(boss.x, boss.y, icos(a) * orb_speed / 300, isin(a) * orb_speed / 300, kind);
    }
}
static void boss_launch_dart(void)
{
    for (int i = 0; i < NEN; i++) {
        if (en[i].on) continue;
        Enemy *e = &en[i];
        memset(e, 0, sizeof *e);
        e->on = 1; e->type = E_DART; e->hp = 1; e->freeflier = 1;
        e->x = boss.x + ((rndi(2) ? 40 : -40) << Q); e->y = boss.y + (14 << Q);
        start_dive(e);
        return;
    }
}
static void update_boss(void)
{
    if (!boss.on) return;
    boss.t++;
    if (boss.dying) {
        if (boss.dying % 5 == 0) {
            int x = boss.x + ((rndi(140) - 70) << Q), y = boss.y + ((rndi(40) - 20) << Q);
            spawn_part(x, y, 14, 700, rndi(2) ? rgb(255, 110, 230) : rgb(110, 220, 255), 26);
            spawn_ring(x >> Q, y >> Q, 2, 24, 12, rgb(60, 0, 50), rgb(255, 120, 230));
            if (boss.dying % 15 == 0) SFX(boom, 170, -1);
        }
        if (++boss.dying > 75) {
            boss.on = 0;
            spawn_part(boss.x, boss.y, 90, 1300, rgb(255, 140, 240), 50);
            spawn_part(boss.x, boss.y, 50, 900, rgb(255, 230, 150), 40);
            spawn_ring(boss.x >> Q, boss.y >> Q, 6, 56, 30, rgb(60, 0, 60), rgb(255, 120, 240));
            SFX(big, 255, -1);
            uint32_t bonus = 5000u * (uint32_t)boss.level;
            add_score(bonus); spawn_pop(boss.x >> Q, boss.y >> Q, bonus);
            for (int k = 0; k < 3; k++) spawn_pick((boss.x >> Q) - 40 + k * 40, boss.y >> Q, 1);
            for (int k = 0; k < 4; k++) spawn_pick((boss.x >> Q) - 60 + k * 40, (boss.y >> Q) + 16, 0);
            spawn_pick(boss.x >> Q, (boss.y >> Q) - 10, 2);
            if (!attract) music_to(MUS_MAIN);
        }
        return;
    }
    int ty = 62 << Q;
    if (boss.t < 90) boss.y += (ty - boss.y) / 16;                    /* wlot */
    else {
        boss.x = (W / 2 << Q) + isin(boss.t * 3) * 92;
        boss.y = ty + isin(boss.t * 2) * 12;
    }
    if (boss.t < 90 || !alive) return;
    int angry = boss.hp * 2 < boss.max;
    int iv = (angry ? 28 : 40) - boss.level * 2; if (iv < 18) iv = 18;
    if (boss.t % iv == 0) {
        int m = (boss.t / iv) & 1 ? 1 : -1;
        int x = boss.x + (40 * m << Q), y = boss.y + (20 << Q);
        aim_bullet(x, y, -50, 1); aim_bullet(x, y, 0, 1); aim_bullet(x, y, 50, 1);
    }
    if (boss.t % (angry ? 110 : 160) == 0) boss_fire_ring(10 + boss.level * 2, 0);
    if (angry && boss.t % 120 == 60) boss_launch_dart();
}

/* ---------- gracz ---------- */
static void fire(void)
{
    static const int8_t pat[6][5][2] = {           /* (przesunięcie x, kąt ×1/10) dla poziomów broni */
        {{0, 0}},
        {{-4, 0}, {4, 0}},
        {{0, 0}, {-6, -2}, {6, 2}},
        {{-4, 0}, {4, 0}, {-8, -3}, {8, 3}},
        {{0, 0}, {-5, -1}, {5, 1}, {-9, -4}, {9, 4}},
    };
    int n = weapon > 5 ? 5 : weapon;
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < NPB; i++) {
            if (pb[i].on) continue;
            pb[i].on = 1;
            pb[i].x = px_ + (pat[n - 1][k][0] << Q); pb[i].y = py_ - (14 << Q);
            pb[i].vx = pat[n - 1][k][1] * 60; pb[i].vy = -7 << Q;
            break;
        }
    }
    SFX(shot, 70, 0);
}

static void use_bomb(void)
{
    if (bombs <= 0 || bomb_on || !alive) return;
    bombs--; bomb_on = 1; bomb_r = 8;
    for (int i = 0; i < NEN; i++) en[i].bombed = 0;
    boss.hitc = 0;
    SFX(bomb, 220, -1);
}

/* autopilot ekranu tytułowego: unika pocisków, celuje pod najbliższego wroga */
static unsigned ai_pad(void)
{
    unsigned k = PAD_A;
    int x = px_ >> Q, y = py_ >> Q, tx = x, danger = 0, dodge = 0;
    int best = 9999;
    for (int i = 0; i < NEN; i++) {
        if (!en[i].on || en[i].state == S_WAIT) continue;
        int d = iabs((en[i].x >> Q) - x) + (en[i].state == S_DIVE ? 0 : 40);
        if (d < best) { best = d; tx = en[i].x >> Q; }
    }
    if (boss.on) tx = boss.x >> Q;
    for (int i = 0; i < NEB; i++) {
        if (!eb[i].on) continue;
        int dx = (eb[i].x >> Q) - x, dy = y - (eb[i].y >> Q);
        if (dy > -6 && dy < 70 && iabs(dx) < 18) { danger++; dodge += dx > 0 ? -1 : 1; }
    }
    for (int i = 0; i < NEN; i++) {
        if (!en[i].on || en[i].state != S_DIVE) continue;
        int dx = (en[i].x >> Q) - x, dy = y - (en[i].y >> Q);
        if (dy > -10 && dy < 80 && iabs(dx) < 26) { danger++; dodge += dx > 0 ? -2 : 2; }
    }
    if (danger) { if (dodge < 0 || (dodge == 0 && x > W / 2)) k |= PAD_LEFT; else k |= PAD_RIGHT; }
    else if (tx < x - 4) k |= PAD_LEFT;
    else if (tx > x + 4) k |= PAD_RIGHT;
    if (y < 196) k |= PAD_DOWN;
    if (danger >= 4 && bombs > 0 && !(frame & 15)) k |= PAD_B;
    return k;
}

static void update_player(unsigned pad, unsigned hit)
{
    if (!alive) {
        if (respawn > 0 && --respawn == 0) {
            if (lives > 0) { alive = 1; invul = 120; px_ = W / 2 << Q; py_ = 204 << Q; }
            else if (!attract) { gstate = G_OVER; over_t = 0; }
            else new_game(1);
        }
        return;
    }
    int sp = 3 << Q;
    tilt = 1;
    if (pad & PAD_LEFT) { px_ -= sp; tilt = 0; }
    if (pad & PAD_RIGHT) { px_ += sp; tilt = 2; }
    if (pad & PAD_UP) py_ -= sp * 3 / 4;
    if (pad & PAD_DOWN) py_ += sp * 3 / 4;
    if (px_ < 14 << Q) px_ = 14 << Q;
    if (px_ > (W - 14) << Q) px_ = (W - 14) << Q;
    if (py_ < 120 << Q) py_ = 120 << Q;
    if (py_ > 214 << Q) py_ = 214 << Q;
    if (fire_cd > 0) fire_cd--;
    if ((pad & PAD_A) && !fire_cd) { fire(); fire_cd = 6; }
    if (hit & PAD_B) use_bomb();
    if (invul > 0) invul--;
#ifdef TEST_GOD
    invul = 2;                                    /* testy: gracz nietykalny */
#endif
}

static void hurt_boss(int dmg, int x, int y)
{
    if (!boss.on || boss.dying || boss.t < 60) return;
    boss.hp -= dmg;
    add_score(10u * (uint32_t)dmg);
    spawn_part(x, y, 3, 400, rgb(255, 160, 240), 10);
    if (boss.hp <= 0) { boss.hp = 0; boss.dying = 1; }
}

static void update_world(void)
{
    /* pociski gracza */
    for (int i = 0; i < NPB; i++) {
        Bullet *b = &pb[i];
        if (!b->on) continue;
        b->x += b->vx; b->y += b->vy;
        if (b->y < -10 << Q || b->x < 0 || b->x > W << Q) { b->on = 0; continue; }
        for (int j = 0; j < NEN; j++) {
            Enemy *e = &en[j];
            if (!e->on || e->state == S_WAIT) continue;
            if (iabs((e->x - b->x) >> Q) < 11 && iabs((e->y - b->y) >> Q) < 11) {
                b->on = 0;
                if (--e->hp <= 0) enemy_die(e);
                else { spawn_part(b->x, b->y, 4, 500, ecol[e->type], 10); SFX(hit, 90, -1); }
                break;
            }
        }
        if (b->on && boss.on && !boss.dying && iabs((b->x - boss.x) >> Q) < 66 && iabs(((b->y - boss.y) >> Q) - 2) < 20) {
            b->on = 0;
            hurt_boss(1, b->x, b->y);
            if (!(frame & 3)) SFX(hit, 70, -1);
        }
    }
    /* pociski wrogów */
    for (int i = 0; i < NEB; i++) {
        Bullet *b = &eb[i];
        if (!b->on) continue;
        b->x += b->vx; b->y += b->vy;
        if (b->y > (H + 8) << Q || b->y < -16 << Q || b->x < -8 << Q || b->x > (W + 8) << Q) { b->on = 0; continue; }
        if (alive && !invul && iabs((b->x - px_) >> Q) < 4 && iabs(((b->y - py_) >> Q) + 2) < 6) { b->on = 0; kill_player(); }
    }
    /* bomba: rosnący pierścień niszczy pociski i rani wrogów */
    if (bomb_on) {
        bomb_r += 9;
        int bx = px_ >> Q, by = py_ >> Q, r2 = bomb_r * bomb_r;
        for (int i = 0; i < NEB; i++) {
            if (!eb[i].on) continue;
            int dx = (eb[i].x >> Q) - bx, dy = (eb[i].y >> Q) - by;
            if (dx * dx + dy * dy < r2) { eb[i].on = 0; spawn_part(eb[i].x, eb[i].y, 2, 300, rgb(110, 220, 255), 10); }
        }
        for (int i = 0; i < NEN; i++) {
            Enemy *e = &en[i];
            if (!e->on || e->bombed || e->state == S_WAIT) continue;
            int dx = (e->x >> Q) - bx, dy = (e->y >> Q) - by;
            if (dx * dx + dy * dy < r2) { e->bombed = 1; e->hp -= 3; if (e->hp <= 0) enemy_die(e); }
        }
        if (boss.on && !boss.hitc) {
            int dx = (boss.x >> Q) - bx, dy = (boss.y >> Q) - by;
            if (dx * dx + dy * dy < r2) { boss.hitc = 1; hurt_boss(20, boss.x, boss.y + (10 << Q)); }
        }
        if (bomb_r > 380) bomb_on = 0;
    }
    /* znajdźki */
    for (int i = 0; i < NPICK; i++) {
        Pick *k = &pick[i];
        if (!k->on) continue;
        k->t++;
        k->y += 200; k->x += isin(k->t * 12) * 2 / 3;
        if (k->y > (H + 12) << Q) { k->on = 0; continue; }
        if (alive && iabs((k->x - px_) >> Q) < 16 && iabs((k->y - py_) >> Q) < 16) {
            k->on = 0;
            if (k->kind == 1) { if (weapon < 5) weapon++; else { add_score(1000); spawn_pop(k->x >> Q, k->y >> Q, 1000); } }
            else if (k->kind == 2) { if (bombs < 5) bombs++; }
            else { add_score(250); spawn_pop(k->x >> Q, k->y >> Q, 250); }
            spawn_ring(k->x >> Q, k->y >> Q, 6, 20, 10, rgb(40, 40, 0), rgb(255, 240, 150));
            SFX(pick, 160, -1);
        }
    }
    /* iskry, pierścienie, napisy punktów */
    for (int i = 0; i < NPART; i++) {
        Part *p = &part[i];
        if (p->life <= 0) continue;
        p->life--; p->x += p->vx; p->y += p->vy; p->vx -= p->vx / 16; p->vy -= p->vy / 16;
    }
    for (int i = 0; i < NRING; i++) if (ring[i].life > 0) { ring[i].life--; ring[i].r += ring[i].dr; }
    for (int i = 0; i < NPOP; i++) if (pop[i].life > 0) { pop[i].life--; if (pop[i].life & 1) pop[i].y--; }
}

/* ---------- rysowanie sceny ---------- */
static void draw_world(uint16_t *f)
{
    draw_background(f, frame);
    to_screen(f);
    for (int i = 0; i < NPICK; i++) {
        if (!pick[i].on) continue;
        int id = pick[i].kind == 1 ? SP_POW : pick[i].kind == 2 ? SP_BOMB : SP_STAR + (pick[i].t / 4) % STAR_FR;
        blit_add(id, pick[i].x >> Q, pick[i].y >> Q);
    }
    if (boss.on) {
        int bx = boss.x >> Q, by = boss.y >> Q;
        blit(SP_BOSS, bx, by + 2);
        int pr = 6 + isin(boss.t * 8) * 2 / 256;                   /* pulsujący rdzeń (mały, powolny) */
        int k = boss.hp * 255 / (boss.max ? boss.max : 1);
        orb_shape(bx, by, pr, 255, 60 + k / 2, 220);
    }
    for (int i = 0; i < NEN; i++) {
        Enemy *e = &en[i];
        if (!e->on || e->state == S_WAIT) continue;
        int x = e->x >> Q, y = e->y >> Q, id;
        switch (e->type) {
        case E_DART:   id = SP_DART + ((frame / 6 + i) & 1); break;
        case E_SAUCER: id = SP_SAUCER + ((frame / 12 + i) & 1); break;
        case E_SPIN:   id = SP_SPIN + (int)((frame / 2 + i) % SPIN_FR); break;
        default:       id = SP_TANK + (e->hp < etype[E_TANK].hp); break;
        }
        blit_add(id, x, y);
    }
    for (int i = 0; i < NPB; i++) {
        if (!pb[i].on) continue;
        int x = pb[i].x >> Q, y = pb[i].y >> Q, dx = pb[i].vx >> 7;
        neon_line(x, y, x - dx, y + 7, rgb(0, 50, 20), rgb(150, 255, 170));
    }
    for (int i = 0; i < NEB; i++)
        if (eb[i].on) blit_add(eb[i].kind ? SP_ORB2 : SP_ORB, eb[i].x >> Q, eb[i].y >> Q);
    if (alive) {
        int x = px_ >> Q, y = py_ >> Q;
        int fl = 5 + isin((int)frame * 40) * 2 / 256;               /* płomienie silników */
        for (int s = -1; s <= 1; s += 2) {
            line_add(x + s * 2, y + 14, x + s * 2, y + 14 + fl, rgb(120, 70, 10));
            line_add(x + s * 2 - 1, y + 14, x + s * 2, y + 12 + fl, rgb(60, 25, 0));
            line_add(x + s * 2 + 1, y + 14, x + s * 2, y + 12 + fl, rgb(60, 25, 0));
        }
        blit_add(SP_PLAYER + tilt, x, y);
        if (invul > 0 || bomb_on) {                                  /* tarcza: spokojnie pulsujący okrąg */
            int r = 20 + isin((int)frame * 10) * 2 / 256;
            neon_circle(x, y, r, rgb(0, 25, 40), rgb(60, 140, 190));
        }
    }
    for (int i = 0; i < NPART; i++) {
        Part *p = &part[i];
        if (p->life <= 0) continue;
        uint16_t c = blend(p->c, 0, (uint32_t)(p->life * 32 / p->max));
        int x = p->x >> Q, y = p->y >> Q;
        line_add(x, y, x - (p->vx >> 7), y - (p->vy >> 7), c);
    }
    for (int i = 0; i < NRING; i++) {
        Ring *r = &ring[i];
        if (r->life <= 0) continue;
        uint32_t a = (uint32_t)(r->life * 32 / r->max);
        neon_circle(r->x, r->y, r->r >> 4, blend(r->glow, 0, a), blend(r->core, 0, a));
    }
    if (bomb_on) neon_circle(px_ >> Q, py_ >> Q, bomb_r, rgb(0, 40, 60), rgb(130, 230, 255));
    for (int i = 0; i < NPOP; i++)
        if (pop[i].life > 0) text8(pop[i].x, pop[i].y, pop[i].txt, blend(rgb(255, 230, 120), 0, (uint32_t)(pop[i].life > 20 ? 32 : pop[i].life * 32 / 20)));
}

static void draw_hud(uint16_t *f)
{
    char buf[32], num[12];
    to_screen(f);
    buf[0] = 0; utoa_pad(num, score, 6); strcat_(buf, "SCORE "); strcat_(buf, num);
    text8(5, 4, buf, 0); text8(4, 3, buf, rgb(220, 235, 255));
    buf[0] = 0; utoa_pad(num, hiscore, 6); strcat_(buf, "HI "); strcat_(buf, num);
    text8(W - 8 * slen(buf) - 3, 4, buf, 0); text8(W - 8 * slen(buf) - 4, 3, buf, rgb(255, 210, 120));
    buf[0] = 0; utoa_pad(num, (uint32_t)(wave > 0 ? wave : 1), 2); strcat_(buf, "WAVE "); strcat_(buf, num);
    text8((W - 8 * slen(buf)) / 2, 3, buf, rgb(120, 220, 255));
    for (int i = 0; i < lives && i < 6; i++) blit_add(SP_LIFE, 12 + i * 16, 229);
    for (int i = 0; i < bombs; i++) neon_circle(W - 12 - i * 14, 230, 4, rgb(0, 30, 50), rgb(110, 220, 255));
    for (int i = 0; i < 5; i++) {                                    /* poziom broni */
        uint16_t c = i < weapon ? rgb(120, 255, 150) : rgb(20, 50, 30);
        for (int y = 0; y < 6; y++) for (int x = 0; x < 6; x++) pset(196 + i * 9 + x, 227 + y, c);
    }
    draw_small_logo(f, W / 2, 230 - SLOGO_H / 2);
    if (boss.on && boss.t > 30) {                                    /* pasek życia bossa */
        int w = 200 * boss.hp / boss.max, x0 = (W - 200) / 2;
        for (int y = 14; y < 18; y++)
            for (int x = 0; x < 200; x++) pset(x0 + x, y, x < w ? rgb(255, 100, 230) : rgb(40, 10, 40));
    }
}

/* ---------- krok logiki ---------- */
static void step_game(unsigned pad, unsigned hit)
{
    frame++;
    if (banner_t > 0) banner_t--;
    update_player(pad, hit);
    update_enemies();
    update_boss();
    update_world();
    /* koniec fali */
    int any = boss.on;
    for (int i = 0; i < NEN && !any; i++) if (en[i].on && !en[i].freeflier) any = 1;
    if (!any && gstate != G_OVER) {
        if (++clear_t == 1 && wave % 5 && !attract) {
            uint32_t bonus = 500u * (uint32_t)wave;
            add_score(bonus);
            for (int i = 0; i < 24; i++) banner[i] = banner2[i] = 0;
            strcat_(banner, "WAVE CLEAR");
            char num[12]; utoa_pad(num, bonus, 5); strcat_(banner2, "BONUS ");
            strcat_(banner2, num[0] == '0' ? num + 1 : num);
            banner_t = 50;
        }
        if (clear_t > 70) start_wave();
    }
}

static void draw_banner(uint16_t *f)
{
    if (banner_t <= 0) return;
    int a = banner_t > 60 ? (75 - banner_t) * 32 / 15 : banner_t < 15 ? banner_t * 32 / 15 : 32;   /* łagodne wejście i wyjście */
    uint16_t top = blend(rgb(255, 255, 255), 0, (uint32_t)a), bot = blend(rgb(110, 220, 255), 0, (uint32_t)a);
    if (banner[0] == 'W' && banner[1] == 'A' && banner[2] == 'R') { top = blend(rgb(255, 230, 250), 0, (uint32_t)a); bot = blend(rgb(255, 90, 220), 0, (uint32_t)a); }
    text_bigc(96, banner, 3, top, bot);
    text8c(130, banner2, blend(rgb(230, 240, 255), 0, (uint32_t)a));
}

int main(void)
{
    int rate = dac_rate();                       /* częstotliwość DAC ustawiona przez gospodarza */
    make_sfx(rate);
    make_sprites();
    make_stars();
    make_logo_runs();
    ecol[E_DART] = rgb(110, 220, 255); ecol[E_SAUCER] = rgb(255, 110, 230);
    ecol[E_SPIN] = rgb(255, 170, 60);  ecol[E_TANK] = rgb(190, 255, 90);

    micromod_initialise(music_mod, rate);
    micromod_set_gain(40);
    music_pos = 0;
    platform_init(audio_cb);

    gstate = G_TITLE;
    new_game(1);
    unsigned prev = 0;
    int cur = 0, menu_hold = 0, title_t = 0;
    int level = 0, pending = -1;                   /* jasność 0..16 i ekran, na który przechodzimy */
    uint32_t next = ms;
    for (;;) {
        unsigned pad = pad_read(), hit = pad & ~prev;
        prev = pad;
        menu_hold = (menu_button() || (pad & (PAD_SELECT | PAD_START)) == (PAD_SELECT | PAD_START)) ? menu_hold + 1 : 0;
        if (menu_hold >= 30) exit_to_menu();      /* ok. 1 s trzymania */
        int sel = (pad & PAD_SELECT) != 0;
        if (pending >= 0) hit = 0;

        if (gstate == G_TITLE) {
            title_t++;
            static unsigned ai_prev;
            unsigned ai = ai_pad();
            step_game(ai, ai & ~ai_prev);
            ai_prev = ai;
            if (!sel && (hit & (PAD_START | PAD_A)) && title_t > 20) pending = G_PLAY;
        } else if (gstate == G_PLAY) {
            if (!sel && (hit & PAD_START)) paused = !paused;
            if (!paused) step_game(pad, hit);
        } else {
            over_t++;
            step_game(0, 0);
            if ((over_t > 60 && (hit & (PAD_START | PAD_A))) || over_t > 360) pending = G_TITLE;
        }
        /* płynne przejście: ściemnienie, zmiana ekranu, rozjaśnienie (po 1/8 na klatkę) */
        if (pending >= 0) {
            level -= 2;
            if (level <= 0) {
                level = 0;
                gstate = pending; pending = -1; title_t = 0;
                new_game(gstate == G_TITLE);
            }
        } else if (level < 16) level++;

        uint16_t *f = fb[cur];
        draw_world(f);
        to_screen(f);
        if (gstate == G_TITLE) {
            shade_rect(f, 0, H);
            draw_logo(f, 14);
            text8c(14 + LOGO_H + 6, "PRESENTS", rgb(150, 170, 200));
            text_bigc(78, "NEON RAID", 4, rgb(200, 255, 210), rgb(40, 200, 120));
            int pulse = 22 + isin(title_t * 12) * 10 / 256;               /* łagodne pulsowanie ~1,4 s */
            text8c(132, "PRESS START", blend(rgb(255, 255, 255), rgb(60, 70, 90), (uint32_t)pulse));
            char buf[24], num[12]; buf[0] = 0; utoa_pad(num, hiscore, 6); strcat_(buf, "HI SCORE "); strcat_(buf, num);
            text8c(152, buf, rgb(255, 210, 120));
            text8c(182, "D-PAD MOVE   A FIRE   B BOMB", rgb(150, 210, 240));
            text8c(194, "START PAUSE   SELECT+START MENU", rgb(150, 210, 240));
            text8c(222, "(C) 2026 SPARKSOME", rgb(90, 110, 140));
        } else {
            draw_banner(f);
            draw_hud(f);
            if (gstate == G_PLAY && paused) { shade_rect(f, 100, 140); text_bigc(108, "PAUSED", 3, rgb(255, 255, 255), rgb(110, 220, 255)); }
            if (gstate == G_OVER) {
                shade_rect(f, 80, 170);
                text_bigc(92, "GAME OVER", 3, rgb(255, 230, 250), rgb(255, 90, 220));
                char buf[24], num[12]; buf[0] = 0; utoa_pad(num, score, 6); strcat_(buf, "SCORE "); strcat_(buf, num);
                text8c(130, buf, rgb(230, 240, 255));
                if (score && score >= hiscore) text8c(146, "NEW HIGH SCORE!", rgb(255, 210, 120));
            }
        }
        if (level < 16) dim_frame(f, level);
        lcd_present(f);
        cur ^= 1;

        next += (frame % 3) ? 33 : 34;                              /* 30 klatek/s */
        if ((int)(ms - next) > 100) next = ms;
        idle_until(next);
    }
}
