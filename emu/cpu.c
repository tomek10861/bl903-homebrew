/* Interpreter C-SKY ABIv2 (CK803) — semantyka instrukcji. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"

Cpu cpu;

/* ---------- pamięć ---------- */
#define PAGE_BITS 16
static uint8_t *pages[1u << (32 - PAGE_BITS)];

/* region ciągły: strony wskazują w jeden blok (memcpy przez granice stron jest bezpieczne) */
void mem_map(uint32_t base, uint32_t size)
{
    size = (size + (1u << PAGE_BITS) - 1) & ~((1u << PAGE_BITS) - 1);
    uint8_t *blk = calloc(1, size);
    for (uint32_t off = 0; off < size; off += 1u << PAGE_BITS)
        if (!pages[(base + off) >> PAGE_BITS]) pages[(base + off) >> PAGE_BITS] = blk + off;
}
uint8_t *mem_ptr(uint32_t a) { uint8_t *p = pages[a >> PAGE_BITS]; return p ? p + (a & ((1u << PAGE_BITS) - 1)) : NULL; }

uint32_t rd(uint32_t a, int sz)
{
    uint8_t *p = mem_ptr(a);
    if (p && ((a & ((1u << PAGE_BITS) - 1)) + sz <= (1u << PAGE_BITS))) {
        if (sz == 1) return p[0];
        if (sz == 2) return p[0] | p[1] << 8;
        return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
    }
    if (p) { uint32_t v = 0; for (int i = 0; i < sz; i++) v |= rd(a + i, 1) << (8 * i); return v; }
    return mmio_read(a, sz);
}
void wr(uint32_t a, uint32_t v, int sz)
{
    uint8_t *p = mem_ptr(a);
    if (p && ((a & ((1u << PAGE_BITS) - 1)) + sz <= (1u << PAGE_BITS))) {
        p[0] = v; if (sz > 1) { p[1] = v >> 8; } if (sz > 2) { p[2] = v >> 16; p[3] = v >> 24; }
        if (a < cpu.code_hi && (uint64_t)a + sz > cpu.code_lo) {
            icache_inval(a);
            if (sz > 1) icache_inval(a + sz - 1);
        }
        return;
    }
    if (p) { for (int i = 0; i < sz; i++) wr(a + i, v >> (8 * i), 1); return; }
    mmio_write(a, v, sz);
}
static uint16_t f16(uint32_t a) { return rd(a, 2); }

/* ---------- cache dekodowania ---------- */
#define IC_BITS 20
typedef struct { uint32_t pc, word; Ins ins; uint8_t valid; } ICE;
static ICE *ic;
void icache_inval(uint32_t a) { if (ic) { ic[(a >> 1) & ((1 << IC_BITS) - 1)].valid = 0; ic[((a - 2) >> 1) & ((1 << IC_BITS) - 1)].valid = 0; } }
void icache_flush(void) { if (ic) memset(ic, 0, sizeof(ICE) << IC_BITS); }

static const Ins *fetch(uint32_t pc)
{
    if (!ic) ic = calloc(1u << IC_BITS, sizeof(ICE));
    ICE *e = &ic[(pc >> 1) & ((1 << IC_BITS) - 1)];
    if (e->valid && e->pc == pc) return &e->ins;
    e->pc = pc; e->valid = 1;
    if (csky_decode(pc, f16, &e->ins) < 0) e->ins.mn = NULL;
    return &e->ins;
}

/* ---------- PSR / wyjątki ---------- */
#define PSR_S   (1u << 31)
#define PSR_EE  (1u << 8)
#define PSR_IE  (1u << 6)
#define PSR_FE  (1u << 4)
#define PSR_AF  (1u << 1)

uint32_t get_psr(void) { return (cpu.psr & ~1u) | (cpu.c & 1); }
void set_psr(uint32_t v)
{
    static int dbg = -1; if (dbg < 0) dbg = getenv("U7_DBG_IE") != NULL;
    if (dbg && ((cpu.psr ^ v) & (1u << 6)) && cpu.icount > 1000000 && cpu.icount < 1309000)
        fprintf(stderr, "[IE %d->%d] pc=%08x icount=%llu\n", (cpu.psr >> 6) & 1, (v >> 6) & 1, cpu.pc, (unsigned long long)cpu.icount);
    cpu.psr = v; cpu.c = v & 1;
}

void raise_exc(int vec, uint32_t ret_pc)
{
    cpu.cr[2] = get_psr();               /* EPSR */
    cpu.cr[4] = ret_pc;                  /* EPC  */
    uint32_t p = get_psr();
    p = (p & ~(0xffu << 16)) | ((uint32_t)vec << 16);
    p |= PSR_S; p &= ~(PSR_EE | PSR_IE);
    set_psr(p);
    cpu.pc = rd(cpu.cr[1] + vec * 4, 4) & ~1u;
    if (cpu.trace_exc) fprintf(stderr, "[exc] vec=%d epc=%08x -> %08x\n", vec, ret_pc, cpu.pc);
}

/* ---------- pomocnicze ---------- */
#define O(i) (in->o[i])
static inline uint32_t val(const Ins *in, int i)
{
    const Opnd *o = &in->o[i];
    switch (o->k) {
    case K_REG: return cpu.r[o->v];
    case K_LIT: return rd(o->v, 4);
    default: return o->v;
    }
}
#define RZ (cpu.r[O(0).v])
static inline uint32_t src2(const Ins *in) { return in->n == 2 ? val(in, 1) : val(in, 2); }
static inline uint32_t src1(const Ins *in) { return in->n == 2 ? cpu.r[O(0).v] : val(in, 1); }

static uint32_t plist_regs(uint32_t v, int *out)
{
    int n = 0;
    for (int i = 0; i < (int)(v & 0xf); i++) out[n++] = 4 + i;
    if (v & 0x10) out[n++] = 15;
    for (int i = 0; i < (int)((v >> 5) & 7); i++) out[n++] = 16 + i;
    if (v & 0x100) out[n++] = 28;
    return n;
}

static int is(const char *a, const char *b) { return a[0] == b[0] && strcmp(a, b) == 0; }

static void unimpl(const Ins *in, uint32_t pc)
{
    fprintf(stderr, "\n!!! nieobsłużona instrukcja @%08x: %s (word %08x, len %d)\n", pc, in->mn ? in->mn : "<none>", in->word, in->len);
    cpu.halt = 1;
}

/* Zwraca 0 normalnie. */
int step(void)
{
    uint32_t pc = cpu.pc;
    if (cpu.hook && cpu.hook(pc)) return 0;      /* HLE */
    const Ins *in = fetch(pc);
    const char *m = in->mn;
    uint32_t npc = pc + in->len;
    cpu.icount++;
    if (!m) { unimpl(in, pc); return -1; }
    if (cpu.trace) fprintf(stderr, "%08x %s\n", pc, m);

    switch (m[0]) {
    case 'a':
        if (is(m, "addi") || is(m, "addu")) { RZ = src1(in) + src2(in); goto done; }
        if (is(m, "addc")) { uint32_t a = src1(in), b = src2(in); uint64_t s = (uint64_t)a + b + cpu.c; RZ = s; cpu.c = s >> 32; goto done; }
        if (is(m, "and")) { RZ = src1(in) & src2(in); goto done; }
        if (is(m, "andi")) { RZ = src1(in) & src2(in); goto done; }
        if (is(m, "andn") || is(m, "andni")) { RZ = src1(in) & ~src2(in); goto done; }
        if (is(m, "asr") || is(m, "asri")) { uint32_t s = src2(in) & (is(m, "asr") ? 0x3f : 0x1f); int32_t a = src1(in); RZ = s > 31 ? (uint32_t)(a >> 31) : (uint32_t)(a >> s); goto done; }
        if (is(m, "abs")) { uint32_t a = in->n == 1 ? RZ : val(in, 1); RZ = (int32_t)a < 0 ? 0u - a : a; goto done; }
        break;
    case 'b':
        if (is(m, "br")) { npc = O(0).v; goto done; }
        if (is(m, "bt")) { if (cpu.c) npc = O(0).v; goto done; }
        if (is(m, "bf")) { if (!cpu.c) npc = O(0).v; goto done; }
        if (is(m, "bsr")) { cpu.r[15] = npc; npc = O(0).v; goto done; }
        if (is(m, "bez")) { if (val(in, 0) == 0) npc = O(1).v; goto done; }
        if (is(m, "bnez")) { if (val(in, 0) != 0) npc = O(1).v; goto done; }
        if (is(m, "bhz")) { if ((int32_t)val(in, 0) > 0) npc = O(1).v; goto done; }
        if (is(m, "blsz")) { if ((int32_t)val(in, 0) <= 0) npc = O(1).v; goto done; }
        if (is(m, "blz")) { if ((int32_t)val(in, 0) < 0) npc = O(1).v; goto done; }
        if (is(m, "bhsz")) { if ((int32_t)val(in, 0) >= 0) npc = O(1).v; goto done; }
        if (is(m, "bclri")) { RZ = src1(in) & ~(1u << (src2(in) & 31)); goto done; }
        if (is(m, "bseti")) { RZ = src1(in) | (1u << (src2(in) & 31)); goto done; }
        if (is(m, "btsti")) { cpu.c = (val(in, 0) >> (val(in, 1) & 31)) & 1; goto done; }
        if (is(m, "bmaski")) { uint32_t k = val(in, 1); RZ = k >= 32 ? 0xffffffffu : ((1u << k) - 1); goto done; }
        if (is(m, "bkpt")) { fprintf(stderr, "\n!!! bkpt @%08x\n", pc); cpu.halt = 1; return -1; }
        if (is(m, "brev")) { uint32_t x = val(in, 1), r = 0; for (int i = 0; i < 32; i++) if (x & (1u << i)) r |= 1u << (31 - i); RZ = r; goto done; }
        break;
    case 'c':
        if (is(m, "cmphs") || is(m, "cmphsi")) { cpu.c = val(in, 0) >= val(in, 1); goto done; }
        if (is(m, "cmplt") || is(m, "cmplti")) { cpu.c = (int32_t)val(in, 0) < (int32_t)val(in, 1); goto done; }
        if (is(m, "cmpne") || is(m, "cmpnei")) { cpu.c = val(in, 0) != val(in, 1); goto done; }
        break;
    case 'd':
        if (is(m, "divu")) { uint32_t b = src2(in); RZ = b ? src1(in) / b : 0; goto done; }
        if (is(m, "divs")) { int32_t a = src1(in), b = src2(in); RZ = b ? (b == -1 ? (uint32_t)-(int64_t)a : (uint32_t)(a / b)) : 0; goto done; }
        if (is(m, "decf")) { if (!cpu.c) RZ = val(in, 1) - val(in, 2); goto done; }
        if (is(m, "dect")) { if (cpu.c) RZ = val(in, 1) - val(in, 2); goto done; }
        if (is(m, "decgt")) { int32_t r = val(in, 1) - val(in, 2); RZ = r; cpu.c = r > 0; goto done; }
        if (is(m, "declt")) { int32_t r = val(in, 1) - val(in, 2); RZ = r; cpu.c = r < 0; goto done; }
        if (is(m, "decne")) { int32_t r = val(in, 1) - val(in, 2); RZ = r; cpu.c = r != 0; goto done; }
        if (is(m, "doze")) goto wait;
        break;
    case 'f':
        if (is(m, "ff1")) { uint32_t x = val(in, in->n - 1); RZ = x ? __builtin_clz(x) : 32; goto done; }
        if (is(m, "ff0")) { uint32_t x = ~val(in, in->n - 1); RZ = x ? __builtin_clz(x) : 32; goto done; }
        break;
    case 'g':
        if (is(m, "grs")) { RZ = O(1).v; goto done; }
        break;
    case 'i':
        if (is(m, "ixh")) { RZ = src1(in) + (src2(in) << 1); goto done; }
        if (is(m, "ixw")) { RZ = src1(in) + (src2(in) << 2); goto done; }
        if (is(m, "ixd")) { RZ = src1(in) + (src2(in) << 3); goto done; }
        if (is(m, "inct")) { if (cpu.c) RZ = val(in, 1) + val(in, 2); goto done; }
        if (is(m, "incf")) { if (!cpu.c) RZ = val(in, 1) + val(in, 2); goto done; }
        if (is(m, "ins")) { uint32_t msb = val(in, 2), lsb = val(in, 3), w = msb - lsb + 1;
            uint32_t mk = (w >= 32 ? 0xffffffffu : ((1u << w) - 1)) << lsb; RZ = (RZ & ~mk) | ((val(in, 1) << lsb) & mk); goto done; }
        if (is(m, "ipush")) { uint32_t sp = cpu.r[14] - 24; int rr[6] = {0,1,2,3,12,13}; for (int i = 0; i < 6; i++) wr(sp + 4 * i, cpu.r[rr[i]], 4); cpu.r[14] = sp; goto done; }
        if (is(m, "ipop")) { uint32_t sp = cpu.r[14]; int rr[6] = {0,1,2,3,12,13}; for (int i = 0; i < 6; i++) cpu.r[rr[i]] = rd(sp + 4 * i, 4); cpu.r[14] = sp + 24; goto done; }
        if (is(m, "idly")) goto done;
        break;
    case 'j':
        if (is(m, "jmp")) { npc = val(in, 0) & ~1u; goto done; }
        if (is(m, "jsr")) { uint32_t t = val(in, 0) & ~1u; cpu.r[15] = npc; npc = t; goto done; }
        if (is(m, "jmpi")) { npc = val(in, 0) & ~1u; goto done; }
        if (is(m, "jsri")) { uint32_t t = val(in, 0) & ~1u; cpu.r[15] = npc; npc = t; goto done; }
        break;
    case 'l':
        if (is(m, "lrw")) { RZ = val(in, 1); goto done; }
        if (is(m, "ld.w")) { RZ = rd(val(in, 1) + val(in, 2), 4); goto done; }
        if (is(m, "ld.h")) { RZ = rd(val(in, 1) + val(in, 2), 2); goto done; }
        if (is(m, "ld.b")) { RZ = rd(val(in, 1) + val(in, 2), 1); goto done; }
        if (is(m, "ld.hs")) { RZ = (int32_t)(int16_t)rd(val(in, 1) + val(in, 2), 2); goto done; }
        if (is(m, "ld.bs")) { RZ = (int32_t)(int8_t)rd(val(in, 1) + val(in, 2), 1); goto done; }
        if (is(m, "ld.d")) { uint32_t a = val(in, 1) + val(in, 2); uint32_t z = O(0).v; cpu.r[z] = rd(a, 4); cpu.r[(z + 1) & 31] = rd(a + 4, 4); goto done; }
        if (m[1] == 'd' && m[2] == 'r') {   /* ldr.* rz, (rx, ry << sh) */
            uint32_t a = val(in, 1) + (cpu.r[O(2).v] << O(2).sh);
            if (is(m, "ldr.w")) RZ = rd(a, 4); else if (is(m, "ldr.h")) RZ = rd(a, 2); else if (is(m, "ldr.b")) RZ = rd(a, 1);
            else if (is(m, "ldr.hs")) RZ = (int32_t)(int16_t)rd(a, 2); else if (is(m, "ldr.bs")) RZ = (int32_t)(int8_t)rd(a, 1); else break;
            goto done; }
        if (is(m, "ldm")) { uint32_t a = val(in, 1); for (int r = O(0).lo; r <= O(0).hi; r++, a += 4) cpu.r[r] = rd(a, 4); goto done; }
        if (is(m, "lsl") || is(m, "lsli")) { uint32_t s = src2(in) & (is(m, "lsl") ? 0x3f : 0x1f); RZ = s > 31 ? 0 : src1(in) << s; goto done; }
        if (is(m, "lsr") || is(m, "lsri")) { uint32_t s = src2(in) & (is(m, "lsr") ? 0x3f : 0x1f); RZ = s > 31 ? 0 : src1(in) >> s; goto done; }
        if (is(m, "lrs.w")) { RZ = rd(cpu.r[28] + O(1).v, 4); goto done; }
        if (is(m, "lrs.h")) { RZ = rd(cpu.r[28] + O(1).v, 2); goto done; }
        if (is(m, "lrs.b")) { RZ = rd(cpu.r[28] + O(1).v, 1); goto done; }
        break;
    case 'm':
        if (is(m, "movi")) { RZ = val(in, 1); goto done; }
        if (is(m, "movih")) { RZ = val(in, 1) << 16; goto done; }
        if (is(m, "mov")) { RZ = val(in, 1); goto done; }
        if (is(m, "mvc")) { RZ = cpu.c; goto done; }
        if (is(m, "mvcv")) { RZ = !cpu.c; goto done; }
        if (is(m, "mult")) { RZ = src1(in) * src2(in); goto done; }
        if (is(m, "mulsh")) { RZ = (int32_t)(int16_t)src1(in) * (int32_t)(int16_t)src2(in); goto done; }
        if (is(m, "mulu")) { uint64_t p = (uint64_t)val(in, 0) * val(in, 1); cpu.lo = p; cpu.hi = p >> 32; goto done; }
        if (is(m, "muls")) { int64_t p = (int64_t)(int32_t)val(in, 0) * (int32_t)val(in, 1); cpu.lo = p; cpu.hi = (uint64_t)p >> 32; goto done; }
        if (is(m, "mfhi")) { RZ = cpu.hi; goto done; }
        if (is(m, "mflo")) { RZ = cpu.lo; goto done; }
        if (is(m, "mthi")) { cpu.hi = val(in, 0); goto done; }
        if (is(m, "mtlo")) { cpu.lo = val(in, 0); goto done; }
        if (is(m, "mfcr")) { int n = O(1).v; RZ = n == 0 ? get_psr() : cpu.cr[n]; goto done; }
        if (is(m, "mtcr")) { int n = O(1).v; uint32_t v = val(in, 0); if (n == 0) set_psr(v); else cpu.cr[n] = v;
            /* CHR (cr<31,0>): wartość 0xABCD w bitach 31..16 wyzwala reset programowy (jak sys_reset w SDK) */
            if (n == 31 && (v >> 16) == 0xABCD) { extern int board_reset_requested; fprintf(stderr, "\n[reset systemu] CHR pc=%08x\n", cpu.pc); board_reset_requested = 1; cpu.halt = 1; }
            goto done; }
        break;
    case 'n':
        if (is(m, "nor")) { RZ = ~(src1(in) | src2(in)); goto done; }
        if (is(m, "not")) { RZ = ~val(in, in->n - 1); goto done; }
        if (is(m, "nie")) { uint32_t sp = cpu.r[14] - 8; wr(sp, cpu.cr[4], 4); wr(sp + 4, cpu.cr[2], 4); cpu.r[14] = sp; set_psr(get_psr() | PSR_EE | PSR_IE); goto done; }
        if (is(m, "nir")) { uint32_t sp = cpu.r[14]; set_psr(get_psr() & ~(PSR_EE | PSR_IE)); cpu.cr[4] = rd(sp, 4); cpu.cr[2] = rd(sp + 4, 4); cpu.r[14] = sp + 8; npc = cpu.cr[4]; set_psr(cpu.cr[2]); goto done; }
        if (is(m, "nop")) goto done;
        break;
    case 'o':
        if (is(m, "or") || is(m, "ori")) { RZ = src1(in) | src2(in); goto done; }
        break;
    case 'p':
        if (is(m, "push")) { int rr[16]; int n = plist_regs(O(0).v, rr); uint32_t sp = cpu.r[14] - 4 * n; for (int i = 0; i < n; i++) wr(sp + 4 * i, cpu.r[rr[i]], 4); cpu.r[14] = sp; goto done; }
        if (is(m, "pop")) { int rr[16]; int n = plist_regs(O(0).v, rr); uint32_t sp = cpu.r[14]; for (int i = 0; i < n; i++) cpu.r[rr[i]] = rd(sp + 4 * i, 4); cpu.r[14] = sp + 4 * n; npc = cpu.r[15] & ~1u; goto done; }
        if (is(m, "psrset")) { uint32_t b = O(0).v, p = get_psr(); if (b & 8) p |= PSR_EE; if (b & 4) p |= PSR_IE; if (b & 2) p |= PSR_FE; if (b & 1) p |= PSR_AF; set_psr(p); goto done; }
        if (is(m, "psrclr")) { uint32_t b = O(0).v, p = get_psr(); if (b & 8) p &= ~PSR_EE; if (b & 4) p &= ~PSR_IE; if (b & 2) p &= ~PSR_FE; if (b & 1) p &= ~PSR_AF; set_psr(p); goto done; }
        break;
    case 'r':
        if (is(m, "rts")) { npc = cpu.r[15] & ~1u; goto done; }
        if (is(m, "rotl") || is(m, "rotli")) { uint32_t s = src2(in) & 31, x = src1(in); RZ = s ? (x << s) | (x >> (32 - s)) : x; goto done; }
        if (is(m, "revb")) { RZ = __builtin_bswap32(val(in, in->n - 1)); goto done; }
        if (is(m, "revh")) { uint32_t x = val(in, in->n - 1); RZ = ((x & 0x00ff00ff) << 8) | ((x >> 8) & 0x00ff00ff); goto done; }
        if (is(m, "rte")) { npc = cpu.cr[4]; set_psr(cpu.cr[2]); if (cpu.trace_exc) fprintf(stderr, "[rte] -> %08x psr=%08x\n", npc, cpu.cr[2]); goto done; }
        if (is(m, "rfi")) { npc = cpu.cr[4]; set_psr(cpu.cr[2]); goto done; }
        break;
    case 's':
        if (is(m, "subi") || is(m, "subu")) { RZ = src1(in) - src2(in); goto done; }
        if (is(m, "subc")) { uint32_t a = src1(in), b = src2(in), nb = !cpu.c; RZ = a - b - nb; cpu.c = (uint64_t)a >= (uint64_t)b + nb; goto done; }
        if (is(m, "st.w")) { wr(val(in, 1) + val(in, 2), RZ, 4); goto done; }
        if (is(m, "st.h")) { wr(val(in, 1) + val(in, 2), RZ, 2); goto done; }
        if (is(m, "st.b")) { wr(val(in, 1) + val(in, 2), RZ, 1); goto done; }
        if (is(m, "st.d")) { uint32_t a = val(in, 1) + val(in, 2); uint32_t z = O(0).v; wr(a, cpu.r[z], 4); wr(a + 4, cpu.r[(z + 1) & 31], 4); goto done; }
        if (m[1] == 't' && m[2] == 'r') {
            uint32_t a = val(in, 1) + (cpu.r[O(2).v] << O(2).sh);
            if (is(m, "str.w")) wr(a, RZ, 4); else if (is(m, "str.h")) wr(a, RZ, 2); else if (is(m, "str.b")) wr(a, RZ, 1); else break;
            goto done; }
        if (is(m, "stm")) { uint32_t a = val(in, 1); for (int r = O(0).lo; r <= O(0).hi; r++, a += 4) wr(a, cpu.r[r], 4); goto done; }
        if (is(m, "sextb")) { RZ = (int32_t)(int8_t)val(in, 1); goto done; }
        if (is(m, "sexth")) { RZ = (int32_t)(int16_t)val(in, 1); goto done; }
        if (is(m, "sext")) { uint32_t msb = val(in, 2), lsb = val(in, 3); int32_t x = val(in, 1) << (31 - msb); RZ = (uint32_t)(x >> (31 - msb + lsb)); goto done; }
        if (is(m, "srs.w")) { wr(cpu.r[28] + O(1).v, RZ, 4); goto done; }
        if (is(m, "srs.h")) { wr(cpu.r[28] + O(1).v, RZ, 2); goto done; }
        if (is(m, "srs.b")) { wr(cpu.r[28] + O(1).v, RZ, 1); goto done; }
        if (is(m, "sync") || is(m, "sce")) goto done;
        if (is(m, "stop")) goto wait;
        break;
    case 't':
        if (is(m, "tst")) { cpu.c = (val(in, 0) & val(in, 1)) != 0; goto done; }
        if (is(m, "tstnbz")) { uint32_t x = val(in, 0); cpu.c = (x & 0xff) && (x & 0xff00) && (x & 0xff0000) && (x & 0xff000000); goto done; }
        if (is(m, "trap")) { raise_exc(16 + (O(0).v & 3), npc); return 0; }
        break;
    case 'w':
        if (is(m, "wait")) goto wait;
        break;
    case 'x':
        if (is(m, "xor") || is(m, "xori")) { RZ = src1(in) ^ src2(in); goto done; }
        if (!strncmp(m, "xtrb", 4)) { int b = m[4] - '0'; uint32_t r = (val(in, 1) >> (8 * (3 - b))) & 0xff; RZ = r; cpu.c = r != 0; goto done; }
        break;
    case 'z':
        if (is(m, "zextb")) { RZ = val(in, 1) & 0xff; goto done; }
        if (is(m, "zexth")) { RZ = val(in, 1) & 0xffff; goto done; }
        if (is(m, "zext")) { uint32_t msb = val(in, 2), lsb = val(in, 3), w = msb - lsb + 1; uint32_t x = val(in, 1) >> lsb; RZ = w >= 32 ? x : x & ((1u << w) - 1); goto done; }
        break;
    }
    unimpl(in, pc);
    return -1;
wait:
    cpu.waiting = 1;
done:
    cpu.pc = npc;
    return 0;
}
