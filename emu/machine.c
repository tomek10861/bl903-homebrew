/* Maszyna "BL-903": SoC HuGe IC (hgSDK) z rdzeniem C-SKY CK803.
   Etap rozpoznawczy: pamięci + MMIO z logowaniem, HLE dodawane iteracyjnie. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <signal.h>
#include <unistd.h>
#include "cpu.h"
#include "board.h"
#include "audio.h"
#include "frontend.h"

#define APP_BASE 0x38000000u
#define APP_RAM_SIZE 0x01000000u
#define SRAM_BASE 0x20000000u
#define SRAM_SIZE 0x00080000u

/* ---------- MMIO: rejestr "echo" + log ---------- */
#define MAXR 4096
typedef struct { uint32_t a, val, first_pc; uint32_t nr, nw; uint32_t spc, streak; int flip; } Reg;
static Reg regs[MAXR]; static int nregs;
static int mmio_log = 1;

static Reg *reg(uint32_t a)
{
    for (int i = 0; i < nregs; i++) if (regs[i].a == a) return &regs[i];
    if (nregs >= MAXR) return &regs[0];
    Reg *r = &regs[nregs++]; memset(r, 0, sizeof *r); r->a = a; r->first_pc = cpu.pc;
    return r;
}

uint32_t (*mmio_read_hook)(uint32_t a, int sz, int *handled);
int (*mmio_write_hook)(uint32_t a, uint32_t v, int sz);

/* pełny ślad MMIO do pliku (U7_MMIO_TRACE=ścieżka, U7_MMIO_TRACE_MAX = limit wierszy) */
static FILE *mtrace; static long mtrace_left = -1;
static int trace_on(void)
{
    if (mtrace_left < 0) {
        const char *p = getenv("U7_MMIO_TRACE");
        mtrace_left = 0;
        if (p && (mtrace = fopen(p, "w"))) mtrace_left = getenv("U7_MMIO_TRACE_MAX") ? atol(getenv("U7_MMIO_TRACE_MAX")) : 2000000;
    }
    return mtrace_left > 0;
}
static void trace_acc(char rw, uint32_t a, uint32_t v, int sz)
{
    static int skip_coret = -1;
    if (skip_coret < 0) skip_coret = getenv("U7_MMIO_TRACE_NOCORET") != NULL;
    if (skip_coret && rw == 'R' && (a == 0xe000e010 || a == 0xe000e018 || a == 0xe000ec08)) return;
    fprintf(mtrace, "%c%d %08x %08x pc=%08x ic=%llu\n", rw, sz * 8, a, v, cpu.pc, (unsigned long long)cpu.icount);
    if (--mtrace_left == 0) fflush(mtrace);
}

static uint32_t mmio_read_inner(uint32_t a, int sz);
uint32_t mmio_read(uint32_t a, int sz)
{
    uint32_t v = mmio_read_inner(a, sz);
    if (trace_on()) trace_acc('R', a, v, sz);
    return v;
}
static uint32_t mmio_read_inner(uint32_t a, int sz)
{
    int h = 0; uint32_t v = 0;
    if (mmio_read_hook) { v = mmio_read_hook(a, sz, &h); if (h) return v; }
    Reg *r = reg(a & ~3u); r->nr++;
    if (r->spc == cpu.pc) r->streak++; else { r->spc = cpu.pc; r->streak = 0; }
    if (r->streak == 2000) { r->flip = !r->flip; r->streak = 0;
        fprintf(stderr, "[unstick] %08x pc=%08x -> %s\n", a, cpu.pc, r->flip ? "~val" : "val"); }
    v = (r->flip ? ~r->val : r->val) >> (8 * (a & 3));
    if (mmio_log > 1) fprintf(stderr, "  R%d [%08x] -> %08x  pc=%08x\n", sz * 8, a, v, cpu.pc);
    return sz == 4 ? v : v & ((1u << (8 * sz)) - 1);
}
void mmio_write(uint32_t a, uint32_t v, int sz)
{
    if (trace_on()) trace_acc('W', a, v, sz);
    if (mmio_write_hook && mmio_write_hook(a, v, sz)) return;
    Reg *r = reg(a & ~3u); r->nw++; r->flip = 0; r->streak = 0;
    if (sz == 4) r->val = v;
    else { int sh = 8 * (a & 3); uint32_t m = ((1u << (8 * sz)) - 1) << sh; r->val = (r->val & ~m) | ((v << sh) & m); }
    if (mmio_log > 1) fprintf(stderr, "  W%d [%08x] <- %08x  pc=%08x\n", sz * 8, a, v, cpu.pc);
}

static void dump_regs(void)
{
    fprintf(stderr, "\n--- MMIO (%d adresów) ---\n", nregs);
    for (int i = 0; i < nregs; i++)
        fprintf(stderr, "%08x  R%-7u W%-7u val=%08x first_pc=%08x\n", regs[i].a, regs[i].nr, regs[i].nw, regs[i].val, regs[i].first_pc);
}

/* ---------- histogram PC (wykrywanie pętli oczekiwania) ---------- */
#define HB 1024
static uint32_t hpc[HB]; static uint32_t hcnt[HB];
static void hist(uint32_t pc) { uint32_t i = (pc >> 1) % HB; if (hpc[i] != pc) { if (hcnt[i] > 0) { hcnt[i]--; return; } hpc[i] = pc; } hcnt[i]++; }
static void dump_hist(void)
{
    fprintf(stderr, "--- gorące PC ---\n");
    for (int k = 0; k < 12; k++) {
        int best = -1; for (int i = 0; i < HB; i++) if (hcnt[i] && (best < 0 || hcnt[i] > hcnt[best])) best = i;
        if (best < 0) break; fprintf(stderr, "%08x %u\n", hpc[best], hcnt[best]); hcnt[best] = 0;
    }
}

static void dump_cpu(void)
{
    fprintf(stderr, "pc=%08x psr=%08x C=%u icount=%llu\n", cpu.pc, get_psr(), cpu.c, (unsigned long long)cpu.icount);
    for (int i = 0; i < 32; i++) fprintf(stderr, "r%-2d=%08x%s", i, cpu.r[i], i % 8 == 7 ? "\n" : " ");
}

static int load_app(const char *fn, size_t *n)
{
    FILE *f = fopen(fn, "rb");
    if (!f) { perror(fn); return 0; }
    int ok = 0;
    if (!fseek(f, 0, SEEK_END)) {
        long length = ftell(f);
        if (length >= 4 && length <= APP_RAM_SIZE && !fseek(f, 0, SEEK_SET)) {
            *n = length;
            ok = fread(mem_ptr(APP_BASE), 1, *n, f) == *n;
            if (ok && getenv("U7_PSRAM_FILL"))      /* diagnostyka: wzorzec za obrazem, by wykryć zapisy */
                memset(mem_ptr(APP_BASE) + *n, (int)strtoul(getenv("U7_PSRAM_FILL"), 0, 0), APP_RAM_SIZE - *n);
        }
    }
    fclose(f);
    if (!ok) fprintf(stderr, "Niepoprawny obraz aplikacji: %s\n", fn);
    return ok;
}

static uint32_t ring[64]; static unsigned rpos;
static uint32_t jring[64][2]; static unsigned jpos; static uint32_t lastpc;
static volatile sig_atomic_t stop_req;
static void on_int(int s) { (void)s; stop_req = 1; }

/* Programy z sdk/start.S oznaczają swoją pętlę oczekiwania: "SPKIDLE\0" i jej adres.
   Emulator przeskakuje w niej do następnego zdarzenia. Bez znacznika wykonuje wszystko. */
static uint32_t find_idle(size_t n)
{
    const uint8_t *p = mem_ptr(APP_BASE);
    for (size_t i = 0; i + 12 <= n; i += 4)
        if (!memcmp(p + i, "SPKIDLE", 8)) return rd(APP_BASE + i + 8, 4);
    return 0;
}

static int boot_app(const char *path)
{
    size_t n;
    if (!load_app(path, &n)) return 0;
    uint32_t reset = rd(APP_BASE, 4) & ~1u;
    if (reset < APP_BASE || reset >= APP_BASE + n - 1) {
        fprintf(stderr, "Niepoprawny wektor resetu: %08x (%s)\n", reset, path);
        return 0;
    }
    cpu = (Cpu){.pc = reset, .icount = cpu.icount, .trace = cpu.trace,
                .trace_exc = cpu.trace_exc, .code_lo = APP_BASE,
                .code_hi = APP_BASE + n, .hook = board_hook};
    cpu.cr[1] = APP_BASE;
    set_psr(0x80000000);
    icache_flush();
    board_boot(find_idle(n));
    fprintf(stderr, "reset -> %08x (%s)\n", cpu.pc, path);
    return 1;
}

static int restart_app(const char *path)
{
    uint8_t dfpa[DFPA_SIZE];
    memcpy(dfpa, mem_ptr(DFPA_ADDR), sizeof dfpa);
    memset(mem_ptr(SRAM_BASE), 0, SRAM_SIZE);
    memcpy(mem_ptr(DFPA_ADDR), dfpa, sizeof dfpa);
    memset(mem_ptr(APP_BASE), 0, APP_RAM_SIZE);
    nregs = 0;
    return boot_app(path);
}

static void snapshot(int load, uint64_t image, int paused)
{
    const char *path = getenv("U7_STATE");
    const char *out = getenv("U7_OUT");
    char fallback[4096];
    if (!path) {
        int length = snprintf(fallback, sizeof fallback, "%s/state.u7s", out ? out : ".");
        if (length < 0 || (size_t)length >= sizeof fallback) return;
        path = fallback;
    }
    StateRegion regions[40] = {
        { &cpu, offsetof(Cpu, hook) }, REGION(regs), REGION(nregs), { mem_ptr(SRAM_BASE), SRAM_SIZE },
        { mem_ptr(APP_BASE), APP_RAM_SIZE },
    };
    size_t count = 5;
    count += board_state(regions + count);
    count += audio_state(regions + count);
    int ok = load ? state_load(path, image, regions, count) : state_save(path, image, regions, count);
    if (load && ok) {
        if (nregs < 0 || nregs > MAXR) nregs = 0;
        icache_flush();
        board_prepare_hooks();
        audio_flush();
        audio_pause(paused);
        board_pacing_reset();
        board_redraw();
    }
    fprintf(stderr, "[stan] %s: %s (%llu cykli)\n",
            ok ? (load ? "wczytano" : "zapisano") : "błąd", path,
            (unsigned long long)board_cycles);
}

static int process_controls(uint64_t image, int *paused, const char *app)
{
    uint32_t commands = ui_commands;
    ui_commands = 0;
    if (commands & UI_PAUSE) {
        *paused = !*paused;
        audio_pause(*paused);
        board_pacing_reset();
        fprintf(stderr, "[pauza] %s (%llu cykli)\n", *paused ? "włączona" : "wyłączona",
                (unsigned long long)board_cycles);
    }
    if (commands & UI_SAVE) snapshot(0, image, *paused);
    if (commands & UI_LOAD) snapshot(1, image, *paused);
    if ((commands & UI_RESTART) && !restart_app(app)) return 0;
    if (commands & UI_SCREENSHOT) board_screenshot();
    int speed = settings.speed, volume = settings.volume, fullscreen = settings.fullscreen;
    if (commands & UI_SLOWER) settings.speed = speed <= 25 ? 25 : speed - 25;
    if (commands & UI_FASTER) settings.speed = speed >= 400 ? 400 : speed + 25;
    if (settings.speed < 25) settings.speed = 25;
    if (settings.speed > 400) settings.speed = 400;
    if (commands & UI_QUIETER) settings.volume = volume <= 10 ? 0 : volume - 10;
    if (commands & UI_LOUDER) settings.volume = volume >= 90 ? 100 : volume + 10;
    if (commands & UI_FULLSCREEN) settings.fullscreen = !fullscreen;
    if (settings.speed != speed) board_pacing_reset();
    sdl_update_settings(*paused);
    if (settings.speed != speed || settings.volume != volume || settings.fullscreen != fullscreen) settings_save();
    return 1;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "użycie: %s program.img [max_instr] [-t] [-v]\n", argv[0]); return 1; }
    uint64_t maxi = argc > 2 ? strtoull(argv[2], 0, 0) : UINT64_MAX;
    for (int i = 3; i < argc; i++) { if (!strcmp(argv[i], "-t")) cpu.trace = 1; if (!strcmp(argv[i], "-v")) mmio_log = 2; if (!strcmp(argv[i], "-e")) cpu.trace_exc = 1; }

    settings_init();
    mem_map(SRAM_BASE, SRAM_SIZE);
    mem_map(APP_BASE, APP_RAM_SIZE);
    board_init();
    if (!boot_app(argv[1])) return 1;
    uint64_t image = state_hash(mem_ptr(APP_BASE), cpu.code_hi - cpu.code_lo, UINT64_C(14695981039346656037));
    signal(SIGINT, on_int);

    int failed = 0, paused = 0;
    uint64_t wait_cycles = 0;
    while (!cpu.halt && !stop_req && cpu.icount < maxi) {
        if (ui_commands && !process_controls(image, &paused, argv[1])) { failed = 1; break; }
        if (paused) {
            if (sdl_poll()) break;
            if (getenv("U7_NOSDL") && getenv("U7_INPUT")) input_cycles += 2400000;
            usleep(10000);
            continue;
        }
        hist(cpu.pc); ring[rpos++ & 63] = cpu.pc;
        if (cpu.pc != lastpc + 2 && cpu.pc != lastpc + 4 && cpu.pc != lastpc) { jring[jpos & 63][0] = lastpc; jring[jpos & 63][1] = cpu.pc; jpos++; }
        lastpc = cpu.pc;
        { static uint64_t tfrom = (uint64_t)-1, tlen = 400; static int init; if (!init) { init = 1; char *e = getenv("U7_TRACE_FROM"); if (e) tfrom = strtoull(e, 0, 0); if (getenv("U7_TRACE_LEN")) tlen = strtoull(getenv("U7_TRACE_LEN"), 0, 0); }
          if (cpu.icount == tfrom) { cpu.trace = 1; cpu.trace_exc = 1; } if (cpu.icount == tfrom + tlen) { cpu.trace = 0; } }
        if (irq_dirty) board_irq();
        if (cpu.waiting) {
            uint32_t step_cycles = board_next_event();
            board_advance(step_cycles);
            wait_cycles += step_cycles;
            irq_dirty = 1;
            board_tick();
            if (wait_cycles >= 240000000) {
                fprintf(stderr, "!!! WAIT bez wybudzenia przez sekundę emulacji: pc=%08x\n", cpu.pc);
                failed = 1;
                break;
            }
            continue;
        }
        wait_cycles = 0;
        { static uint32_t *prof; static int pinit; if (!pinit) { pinit = 1; if (getenv("U7_PROF")) prof = calloc(1 << 16, 4); }
          if (prof && cpu.pc >= 0x38000000 && cpu.pc < 0x38040000) prof[(cpu.pc - 0x38000000) >> 2]++;
          if (prof && (cpu.halt || stop_req || cpu.icount + 1 >= maxi)) { for (int k = 0; k < 15; k++) { int b = 0; for (int i = 0; i < 1 << 16; i++) if (prof[i] > prof[b]) b = i; fprintf(stderr, "[prof] %08x %u\n", 0x38000000 + b * 4, prof[b]); prof[b] = 0; } prof = 0; } }
        if (step() < 0) { failed = 1; break; }
        if ((cpu.icount & 0x3f) == 0) { board_advance(64); }
        if ((cpu.icount & 0x3ff) == 0) board_tick();
    }
    fprintf(stderr, "--- ostatnie PC ---\n"); for (int i = 0; i < 24; i++) fprintf(stderr, "%08x%s", ring[(rpos - 24 + i) & 63], i % 8 == 7 ? "\n" : " ");
    fprintf(stderr, "--- ostatnie skoki ---\n"); for (int i = 0; i < 40; i++) { unsigned k = (jpos - 40 + i) & 63; fprintf(stderr, "%08x->%08x%s", jring[k][0], jring[k][1], i % 4 == 3 ? "\n" : "  "); }
    dump_cpu();
    dump_hist();
    dump_regs();
    board_finish();
    const char *outdir = getenv("U7_OUT");
    char ram_path[4096];
    int ram_path_len = snprintf(ram_path, sizeof ram_path, "%s/sram_dump.bin", outdir ? outdir : ".");
    if (ram_path_len > 0 && (size_t)ram_path_len < sizeof ram_path) {
        FILE *f = fopen(ram_path, "wb");
        if (f) { fwrite(mem_ptr(SRAM_BASE), 1, 0x40000, f); fclose(f); }
        else perror(ram_path);
    }
    if (getenv("U7_DUMP_PSRAM")) {                 /* diagnostyka: cała PSRAM aplikacji */
        FILE *f = fopen(getenv("U7_DUMP_PSRAM"), "wb");
        if (f) { fwrite(mem_ptr(APP_BASE), 1, APP_RAM_SIZE, f); fclose(f); }
    }
    return failed;
}
