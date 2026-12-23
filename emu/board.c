/* Peryferia i HLE płyty BL-903 (uzupełniane iteracyjnie). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "board.h"
#include "audio.h"
#include "frontend.h"

static uint32_t idle_loop;
static uint64_t hook_mask[16];
static int nes_idx;
static int nes_clock;
static uint32_t latched_keys[2];
static uint32_t gpioa_odat;
int board_reset_requested;
static uint32_t envaddr(const char *n, uint32_t d) { char *e = getenv(n); return e ? strtoul(e, 0, 0) : d; }

static unsigned hook_slot(uint32_t pc) { return (pc >> 1) & 1023; }

static void mark_hook(uint32_t pc)
{
    unsigned slot = hook_slot(pc);
    if (pc) hook_mask[slot / 64] |= UINT64_C(1) << (slot % 64);
}

void board_prepare_hooks(void)
{
    memset(hook_mask, 0, sizeof hook_mask);
    if (idle_loop) mark_hook(idle_loop + 4);
    mark_hook(envaddr("U7_LOGPC", 0));
}

void board_init(void)
{
    /* ROM: tablica API pod 0x180 -> adresy 0xF000+4*i obsługiwane w board_hook() */
    mem_map(0x00000000, 0x10000);
    for (int i = 0; i < 64; i++) wr(0x180 + 4 * i, 0xF000 + 4 * i, 4);
    /* blok DFPA, który na konsoli przekazuje dane między menu a programem: magic i suma */
    wr(DFPA_ADDR, 0x44465041, 4);
    uint8_t sum = 0;
    for (uint32_t a = DFPA_ADDR; a < DFPA_ADDR + DFPA_SIZE - 1; a++) sum += rd(a, 1);
    wr(DFPA_ADDR + DFPA_SIZE - 1, (uint8_t)(0 - sum), 1);
}

static void ret(uint32_t r0) { cpu.r[0] = r0; cpu.pc = cpu.r[15] & ~1u; }

int board_hook(uint32_t pc)
{
    /* Maska odrzuca zwykłe instrukcje. Kolizje rozstrzyga porównanie pełnego adresu. */
    unsigned slot = hook_slot(pc);
    if (pc >= 0x10000 && !(hook_mask[slot / 64] & (UINT64_C(1) << (slot % 64)))) return 0;
    switch (pc) {
    case 0x584: { /* memset(d, c, n) */
        uint32_t d = cpu.r[0], c = cpu.r[1], n = cpu.r[2];
        for (uint32_t i = 0; i < n; i++) wr(d + i, c, 1);
        ret(d); return 1; }
    case 0x624: { /* memcpy(d, s, n) */
        uint32_t d = cpu.r[0], s = cpu.r[1], n = cpu.r[2];
        if (d < s) for (uint32_t i = 0; i < n; i++) wr(d + i, rd(s + i, 1), 1);
        else for (uint32_t i = n; i-- > 0;) wr(d + i, rd(s + i, 1), 1);
        ret(d); return 1; }
    case 0x6a4: { /* memcmp(a, b, n) */
        uint32_t a = cpu.r[0], b = cpu.r[1], n = cpu.r[2]; int r = 0;
        for (uint32_t i = 0; i < n && !r; i++) r = (int)rd(a + i, 1) - (int)rd(b + i, 1);
        ret(r); return 1; }
    }
    { static uint32_t lp = 1; if (lp == 1) { char *e = getenv("U7_LOGPC"); lp = e ? strtoul(e, 0, 0) : 0; }
      if (lp && pc == lp) { static uint32_t seen[64][2]; static int ns; int k; for (k = 0; k < ns; k++) if (seen[k][0] == cpu.r[15] && seen[k][1] == cpu.r[0]) break;
        if (k == ns && ns < 64) { seen[ns][0] = cpu.r[15]; seen[ns][1] = cpu.r[0]; ns++; fprintf(stderr, "[logpc] r0=%u lr=%08x psr=%08x sp=%08x\n", cpu.r[0], cpu.r[15], get_psr(), cpu.r[14]); } } }
    if (idle_loop && pc == idle_loop + 4) {
        { static int dn; uint32_t ne = board_next_event(); if (getenv("U7_DBG_IDLE") && dn++ < 8) fprintf(stderr, "[idle] next=%u ic=%llu\n", ne, (unsigned long long)cpu.icount); board_advance(ne); } irq_dirty = 1; }
    if (pc >= 0xF000 && pc < 0xF100) {
        int i = (pc - 0xF000) / 4;
        static int seen[64];
        if (seen[i]++ < 3) fprintf(stderr, "[rom] API[0x%x] (r0=%08x r1=%08x r2=%08x r3=%08x) lr=%08x\n", 0x180 + 4 * i, cpu.r[0], cpu.r[1], cpu.r[2], cpu.r[3], cpu.r[15]);
        ret(0); return 1;
    }
    if (pc < 0x10000) { fprintf(stderr, "\n!!! skok do nieznanej funkcji ROM %08x (lr=%08x)\n", pc, cpu.r[15]); cpu.halt = 1; return 1; }
    return 0;
}
extern uint32_t (*mmio_read_hook)(uint32_t a, int sz, int *handled);
extern int (*mmio_write_hook)(uint32_t a, uint32_t v, int sz);

/* ---------- LCDC (0x40007000): interfejs MCU 8080 + DMA ramki ---------- */
static uint32_t lcdc[0x100 / 4];
static uint16_t screen[240][320];
static int frame_no, lcd_pending_cycles;
static uint32_t lcd_status_pend;
void raise_irq(int n);
static const char *outdir = "frames";
__attribute__((constructor)) static void set_out(void) { if (getenv("U7_OUT")) outdir = getenv("U7_OUT"); }

static void save_bmp(const char *fn)
{
    FILE *f = fopen(fn, "wb"); if (!f) return;
    int w = 320, h = 240, rowsz = w * 3, sz = 54 + rowsz * h;
    uint8_t hd[54] = {'B','M'}; *(uint32_t *)(hd + 2) = sz; *(uint32_t *)(hd + 10) = 54; *(uint32_t *)(hd + 14) = 40;
    *(int32_t *)(hd + 18) = w; *(int32_t *)(hd + 22) = -h; *(uint16_t *)(hd + 26) = 1; *(uint16_t *)(hd + 28) = 24;
    fwrite(hd, 1, 54, f);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint16_t c = screen[y][x];
        uint8_t px[3] = { (c & 0x1f) << 3 | (c & 0x1f) >> 2, ((c >> 5) & 0x3f) << 2 | ((c >> 5) & 0x3f) >> 4, (c >> 11) << 3 | (c >> 11) >> 2 };
        fwrite(px, 1, 3, f);
    }
    fclose(f);
}
int lcd_swap = 0;
/* Tryb ścisły (U7_STRICT_HW=1) — SYMULACJA, nie pomiar sprzętu:
   - panel po resecie śpi i ma wyłączony obraz; klatki są widoczne dopiero po
     komendach 0x11 (Sleep Out) i 0x29 (Display ON), które wysyła sterownik SDK
     w każdej oryginalnej grze (ślad BIG EATER); program bez nich ma czarny ekran;
   - watchdog (WDT_BASE 0x40015000): po kluczu 0xCCCC brak karmienia 0xAAAA dłużej
     niż U7_WDT_MS (domyślnie 100 ms) resetuje układ. Prawdziwy limit nie jest znany. */
static int strict_hw = -1, panel_awake, panel_on, panel_dark_frames, wdt_on;
static uint64_t wdt_deadline, wdt_period;
static int strict(void)
{
    if (strict_hw < 0) {
        strict_hw = getenv("U7_STRICT_HW") && atoi(getenv("U7_STRICT_HW"));
        wdt_period = (uint64_t)(getenv("U7_WDT_MS") ? atoi(getenv("U7_WDT_MS")) : 100) * 240000;
    }
    return strict_hw;
}
static void panel_command(uint32_t c)
{
    switch (c & 0xff) {
    case 0x01: panel_awake = panel_on = 0; break;   /* SWRESET */
    case 0x10: panel_awake = 0; break;
    case 0x11: panel_awake = 1; break;
    case 0x28: panel_on = 0; break;
    case 0x29: panel_on = 1; break;
    }
}
static void wdt_key(uint32_t v)
{
    v &= 0xffff;
    if (v == 0xcccc) { wdt_on = 1; wdt_deadline = board_cycles + wdt_period; }
    else if (v == 0xaaaa && wdt_on) wdt_deadline = board_cycles + wdt_period;
    else if (v == 0xdddd) wdt_on = 0;
}
static void lcd_dma_frame(void)
{
    if (strict() && !(panel_awake && panel_on)) {
        if (!panel_dark_frames++) fprintf(stderr, "[strict] klatka LCD do uśpionego panelu (brak 0x11/0x29 od resetu) pc=%08x\n", cpu.pc);
        frame_no++; lcd_pending_cycles = 20000;
        return;
    }
    uint32_t src = lcdc[0x38 / 4], words = lcdc[0x40 / 4];
    uint32_t win = lcdc[0x44 / 4]; int w = (win & 0xffff) + 1, h = (win >> 16) + 1;
    if (w > 320 || w <= 0) w = 320; if (h > 240 || h <= 0) h = 240;
    uint32_t n = words * 2;                      /* pikseli 16-bit */
    if (n > (uint32_t)(w * h)) n = w * h;
    for (uint32_t i = 0; i < n; i++) {
        uint16_t c = rd(src + 2 * i, 2);
        if (lcd_swap) c = (c >> 8) | (c << 8);
        screen[(i / w) % 240][i % w] = c;
    }
    frame_no++;
    { extern void sdl_present(uint16_t (*)[320]); sdl_present(screen); }
    static int saved;
    int every = getenv("U7_FRAME_EVERY") ? atoi(getenv("U7_FRAME_EVERY")) : 25;
    if (every > 0 && (frame_no - 1) % every == 0 && saved < 400) { char fn[256]; snprintf(fn, sizeof fn, "%s/f%05d.bmp", outdir, frame_no); save_bmp(fn); saved++; }
    lcd_pending_cycles = 20000;                  /* ~ czas transferu */
}
void lcd_save_last(void) { char fn[256]; snprintf(fn, sizeof fn, "%s/last.bmp", outdir); save_bmp(fn); }
void board_redraw(void) { sdl_present(screen); }

void board_screenshot(void)
{
    static unsigned number;
    char filename[4096];
    int n = snprintf(filename, sizeof filename, "%s/screenshot-%llu-%04u.bmp", outdir,
                     (unsigned long long)board_cycles, ++number);
    if (n > 0 && (size_t)n < sizeof filename) save_bmp(filename);
}

/* ---------- VIC + CORET (CK80x) ---------- */
static uint32_t m2m[2][7];
static uint32_t vic_en[2], vic_pend[2], tspend;
static uint32_t coret_ctrl, coret_load, coret_val, coret_flag;
int irq_dirty;

void board_boot(uint32_t idle)
{
    idle_loop = idle;
    board_prepare_hooks();
    nes_idx = 8;
    nes_clock = 0;
    gpioa_odat = 0;
    memset(latched_keys, 0, sizeof latched_keys);
    board_reset_requested = 0;
    panel_awake = panel_on = panel_dark_frames = wdt_on = 0;
    memset(vic_en, 0, sizeof vic_en);
    memset(vic_pend, 0, sizeof vic_pend);
    memset(m2m, 0, sizeof m2m);
    memset(lcdc, 0, sizeof lcdc);
    memset(screen, 0, sizeof screen);
    irq_dirty = tspend = 0;
    coret_ctrl = coret_load = coret_val = coret_flag = 0;
    lcd_status_pend = lcd_pending_cycles = 0;
    audio_reset();
}

/* Rejestrowy model pada NES: GPIOA latch PA11, zegar PA10, dane 1P PA8 i 2P PA9,
   dodatkowe PA14 i PC9 (przycisk menu). */
static int nes_bit(int player)
{
    static const int map[8] = { 4, 5, 7, 6, 0, 1, 2, 3 };      /* A B SELECT START UP DOWN LEFT RIGHT */
    return nes_idx < 8 ? !((latched_keys[player] >> map[nes_idx]) & 1) : 1;
}
static void gpioa_write(uint32_t v)
{
    uint32_t rise = v & ~gpioa_odat;
    if (v & (1u << 11)) { nes_idx = 0; latched_keys[0] = keys; latched_keys[1] = keys2; }
    else if ((rise & (1u << 10)) && nes_idx < 8) nes_idx++;
    nes_clock = (v >> 10) & 1;
    gpioa_odat = v;
}

static uint32_t mrd(uint32_t a, int sz, int *h)
{
    *h = 1;
    if (sz == 4) {
        if (a == 0x40020a20) return (uint32_t)nes_bit(0) << 8 | (uint32_t)nes_bit(1) << 9 | (uint32_t)!(keys & (1u << 9)) << 14;
        if (a == 0x40020a24) return gpioa_odat;
        if (a == 0x40020c20) return (uint32_t)!(keys & (1u << 8)) << 9;
    }
    if (audio_handles(a)) return audio_read(a, sz);
    if (a >= 0x40021200 && a < 0x40021238) return m2m[(a - 0x40021200) / 0x1c][((a - 0x40021200) % 0x1c) / 4];
    if (a >= 0x4001a000 && a < 0x4001a040) { extern uint32_t adkey_read(uint32_t); return adkey_read(a); }
    switch (a) {
    case 0x4000a010: return 0x6;           /* eFuse: bezczynny (bit2) + odczyt gotowy (bit1) */
    case 0x4000a018: return 0;             /* eFuse: dane (pusty) */
    case 0x4002005c: return 0x00010000;    /* wersja układu (górne 16 bitów != 0) */
    case 0x40007018: return (1u << 18) | lcd_status_pend;   /* nie zajęty, dane gotowe, flagi zdarzeń */
    case 0x4000700c: return 0x04;                            /* odczyt z panelu (ID) */
    }
    if ((a >> 8) == 0x400070) { uint32_t v = lcdc[(a & 0xff) / 4] >> (8 * (a & 3)); return sz == 4 ? v : v & ((1u << (8 * sz)) - 1); }
    switch (a) {
    case 0xe000e010: { uint32_t v = coret_ctrl | (coret_flag << 16); coret_flag = 0; return v; }
    case 0xe000e014: return coret_load;
    case 0xe000e018: return coret_val;
    case 0xe000e100: case 0xe000e180: return vic_en[0];
    case 0xe000e104: case 0xe000e184: return vic_en[1];
    case 0xe000e200: case 0xe000e280: return vic_pend[0];
    case 0xe000e204: case 0xe000e284: return vic_pend[1];
    case 0xe000ec08: return tspend;
    }
    *h = 0; return 0;
}
/* ---------- M2M DMA (0x40021200, 2 kanały po 0x1C) wg hg_m2m_dma.h ---------- */
static void m2m_run(int ch)
{
    uint32_t *r = m2m[ch], con = r[0], n = (r[5] & 0xfffff) + 1, mode = (con >> 1) & 3;
    if (mode == 1) for (uint32_t i = 0; i < n; i++) wr(r[4] + i, r[2], 1);
    else {
        uint8_t *d = mem_ptr(r[4]), *s = mem_ptr(r[3]);
        if (d && s && mem_ptr(r[4] + n - 1) == d + n - 1 && mem_ptr(r[3] + n - 1) == s + n - 1) memmove(d, s, n);
        else for (uint32_t i = 0; i < n; i++) wr(r[4] + i, rd(r[3] + i, 1), 1);
    }
    r[0] &= ~1u; r[1] |= 1;
    if (r[1] & 0x10000) raise_irq(23 + ch);
}
static int mwr(uint32_t a, uint32_t v, int sz)
{
    if (strict()) {
        if (a == 0x4000700c && !(lcdc[1] & (1u << 18))) panel_command(v);  /* bit 18 CON1 = 0: komenda */
        if (a == 0x40015004) wdt_key(v);
    }
    if (sz == 4 && a == 0x40020a24) { gpioa_write(v); return 1; }
    if (audio_handles(a)) { audio_write(a, v, sz); return 1; }
    if (a >= 0x40021200 && a < 0x40021238) { int ch = (a - 0x40021200) / 0x1c, k = ((a - 0x40021200) % 0x1c) / 4;
        if (k == 1) { m2m[ch][1] = (v & 0xffff0000) | (m2m[ch][1] & 0xffff & ~(v & 0xffff)); return 1; }
        m2m[ch][k] = v; if (k == 0 && (v & 1)) m2m_run(ch); return 1; }
    if (getenv("U7_DBG_LCD") && (a >> 12) == 0x40007 && a != 0x4000700c && a != 0x40007004) fprintf(stderr, "[lcdc W] %03x <- %08x pc=%08x\n", a & 0xfff, v, cpu.pc);
    if ((a >> 12) == 0x40007 && (a & 0xfff) < 0x100) {
        uint32_t r = (a & 0xff) / 4;
        if (r == 0x18 / 4) { lcd_status_pend &= ~(v & 0xf); return 1; }
        if (sz < 4) { int sh = 8 * (a & 3); uint32_t m = ((1u << (8 * sz)) - 1) << sh; v = (lcdc[r] & ~m) | ((v << sh) & m); }
        lcdc[r] = v;
        if (r == 0 && (v & 1) && lcdc[0x40 / 4]) lcd_dma_frame();
        if (r == 1 && (v & (1u << 20)) && lcdc[0x40 / 4] && !lcd_pending_cycles) lcd_dma_frame();
        return 1;
    }
    switch (a) {
    case 0xe000e010: coret_ctrl = v & 7; return 1;
    case 0xe000e014: coret_load = v & 0xffffff; fprintf(stderr, "[coret] LOAD=%u (pc=%08x)\n", coret_load, cpu.pc); return 1;
    case 0xe000e018: coret_val = 0; coret_flag = 0; return 1;
    case 0xe000e100: vic_en[0] |= v; irq_dirty = 1; return 1;
    case 0xe000e104: vic_en[1] |= v; irq_dirty = 1; return 1;
    case 0xe000e180: vic_en[0] &= ~v; return 1;
    case 0xe000e184: vic_en[1] &= ~v; return 1;
    case 0xe000e200: vic_pend[0] |= v; irq_dirty = 1; return 1;
    case 0xe000e204: vic_pend[1] |= v; irq_dirty = 1; return 1;
    case 0xe000e280: vic_pend[0] &= ~v; return 1;
    case 0xe000e284: vic_pend[1] &= ~v; return 1;
    case 0xe000ec08: if (v & 1) { tspend = 1; irq_dirty = 1; } return 1;
    }
    return 0;
}

void raise_irq(int n) { vic_pend[n >> 5] |= 1u << (n & 31); irq_dirty = 1; }

__attribute__((constructor)) static void hooks(void) { mmio_read_hook = mrd; mmio_write_hook = mwr; }

/* wywoływane co instrukcję gdy irq_dirty lub co pewien czas */
int board_irq(void)
{
    if (!((vic_pend[0] & vic_en[0]) | (vic_pend[1] & vic_en[1]) | tspend)) { irq_dirty = 0; return 0; }
    if (!(get_psr() & (1u << 6))) return 0;          /* PSR.IE: czeka, flaga zostaje */
    if (((get_psr() >> 16) & 0xff) != 0) return 0;  /* w obsłudze wyjątku: bez zagnieżdżania (TSPEND ma najniższy priorytet) */
    for (int w = 0; w < 2; w++) {
        uint32_t p = vic_pend[w] & vic_en[w];
        if (p) { int b = __builtin_ctz(p); vic_pend[w] &= ~(1u << b); cpu.waiting = 0; raise_exc(32 + w * 32 + b, cpu.pc); return 1; }
    }
    if (tspend) { tspend = 0; cpu.waiting = 0; raise_exc(22, cpu.pc); return 1; }
    return 0;
}

/* upływ czasu: n cykli (1 instrukcja = 1 cykl) */
uint64_t board_cycles, input_cycles;
void board_advance(uint32_t n)
{
    board_cycles += n;
    input_cycles += n;
    if (wdt_on && board_cycles > wdt_deadline && !board_reset_requested) {
        fprintf(stderr, "\n[reset systemu] WDT: brak karmienia przez %llu ms (symulacja) pc=%08x\n",
                (unsigned long long)(wdt_period / 240000), cpu.pc);
        wdt_on = 0; board_reset_requested = 1; cpu.halt = 1;
    }
    if (audio_next_event()) audio_advance(n);
    if (lcd_pending_cycles && n >= (uint32_t)lcd_pending_cycles) {
        lcd_pending_cycles = 0; lcd_status_pend |= 1; lcdc[0] &= ~1u; lcdc[1] &= ~(1u << 20); raise_irq(4);
    } else if (lcd_pending_cycles) lcd_pending_cycles -= n;
    if (!(coret_ctrl & 1) || !coret_load) return;
    while (n) {
        if (coret_val == 0) coret_val = coret_load;
        if (n < coret_val) { coret_val -= n; break; }
        n -= coret_val; coret_val = 0;
        coret_flag = 1;
        if (coret_ctrl & 2) raise_irq(25);
    }
}
/* cykle do najbliższego zdarzenia (dla wait) */
uint32_t board_next_event(void)
{
    uint32_t next = 0;
    if ((coret_ctrl & 1) && coret_load) next = coret_val ? coret_val : coret_load;
    if (lcd_pending_cycles && (!next || (uint32_t)lcd_pending_cycles < next)) next = lcd_pending_cycles;
    uint32_t dac = audio_next_event();
    if (dac && (!next || dac < next)) next = dac;
    return next ? next : 1000;
}

#include <time.h>
#include <unistd.h>
static double pacing_origin = -1;
void board_pacing_reset(void) { pacing_origin = -1; }

void board_tick(void)
{
    static unsigned n;
    if ((++n & 31) != 0) return;
    if (sdl_poll()) cpu.halt = 1;
    if (getenv("U7_NOSDL")) return;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double now = ts.tv_sec + ts.tv_nsec * 1e-9;
    double emulated = board_cycles / (240e6 * settings.speed / 100);
    if (pacing_origin < 0) pacing_origin = now - emulated;
    double ahead = emulated - (now - pacing_origin);
    if (ahead > 0.002) usleep((useconds_t)(ahead * 1e6));
}

size_t board_state(StateRegion *regions)
{
    const StateRegion hardware[] = {
        REGION(idle_loop), REGION(nes_idx), REGION(nes_clock), REGION(latched_keys), REGION(lcdc), REGION(screen),
        REGION(frame_no), REGION(lcd_pending_cycles), REGION(lcd_status_pend), REGION(lcd_swap),
        REGION(m2m), REGION(vic_en), REGION(vic_pend), REGION(tspend), REGION(coret_ctrl),
        REGION(coret_load), REGION(coret_val), REGION(coret_flag), REGION(irq_dirty),
        REGION(board_cycles)
    };
    memcpy(regions, hardware, sizeof hardware);
    return sizeof hardware / sizeof hardware[0];
}
void board_finish(void) { fprintf(stderr, "board_cycles=%llu\n", (unsigned long long)board_cycles);
    if (strict()) fprintf(stderr, "[strict] panel: sleep_out=%d display_on=%d, ciemnych klatek=%d, WDT=%s\n", panel_awake, panel_on, panel_dark_frames, wdt_on ? "aktywny" : "wyłączony"); lcd_save_last(); fprintf(stderr, "klatek LCD: %d\n", frame_no); fprintf(stderr, "VIC en=%08x %08x pend=%08x %08x\n", vic_en[0], vic_en[1], vic_pend[0], vic_pend[1]); audio_finish(); }
