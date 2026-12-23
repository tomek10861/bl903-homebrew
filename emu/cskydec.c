#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "ref/csky-opc.h"
#include "cskydec.h"

#define HAS_SUB_OPERAND 0xffffffffu

static unsigned opmask(const struct operand *o)
{
    if (o->mask == HAS_SUB_OPERAND) {
        const struct soperand *s = (const struct soperand *)o;
        return opmask(&s->subs[0]) | opmask(&s->subs[1]);
    }
    return o->mask;
}

static unsigned infomask(const struct csky_opcode_info *p)
{
    unsigned m = 0;
    if (p->operand_num == -1)
        m |= opmask(&p->oprnd.oprnds[0]);
    else
        for (int i = 0; i < p->operand_num; i++)
            m |= opmask(&p->oprnd.oprnds[i]);
    return ~m;
}

static uint32_t pext(uint32_t inst, uint32_t mask, uint32_t *maxp)
{
    uint32_t r = 0, max = 0; int bit = 0;
    for (uint32_t v = inst & mask, m = mask; m; m >>= 1, v >>= 1)
        if (m & 1) { r |= (v & 1) << bit; max |= 1u << bit; bit++; }
    if (maxp) *maxp = max;
    return r;
}

typedef struct { uint32_t pc, inst; const struct csky_opcode_info *pi; int msbsize; } Ctx;

/* -1 = operand nieprawidłowy (dis wtedy próbuje następnego wpisu) */
static int one(Ctx *c, const struct operand *o, Ins *out)
{
    uint32_t max, v = pext(c->inst, o->mask, &max);
    Opnd *r = &out->o[out->n];
    memset(r, 0, sizeof *r);
    switch (o->type) {
    case OPRND_TYPE_CTRLREG: r->k = K_CREG; r->v = v & 0x1f; r->sh = v >> 5; break;
    case OPRND_TYPE_DUMMY_REG:
        r->k = K_REG; r->v = pext(c->inst, c->pi->oprnd.oprnds[0].mask, NULL); break;
    case OPRND_TYPE_GREG0_7: case OPRND_TYPE_GREG0_15: case OPRND_TYPE_GREG16_31:
    case OPRND_TYPE_REGnsplr: case OPRND_TYPE_AREG:
    case OPRND_TYPE_REGnr4_r7: case OPRND_TYPE_AREG_WITH_BRACKET:
        r->k = K_REG; r->v = v; break;
    case OPRND_TYPE_CPREG: case OPRND_TYPE_CPCREG: case OPRND_TYPE_CPIDX:
    case OPRND_TYPE_FREG: case OPRND_TYPE_VREG:
        r->k = K_CREG; r->v = v; r->sh = 0xff; break;
    case OPRND_TYPE_IMM2b_JMPIX: r->k = K_IMM; r->v = (v + 2) << 3; break;
    case OPRND_TYPE_IMM_LDST: case OPRND_TYPE_IMM_FLDST: r->k = K_IMM; r->v = v << o->shift; break;
    case OPRND_TYPE_IMM7b_LS2: case OPRND_TYPE_IMM8b_LS2: r->k = K_IMM; r->v = v << 2; break;
    case OPRND_TYPE_IMM5b_BMASKI: if (v != 0 && (v > 31 || v < 8)) return -1; r->k = K_IMM; r->v = v; break;
    case OPRND_TYPE_IMM5b_1_31: if (v > 31 || v < 1) return -1; r->k = K_IMM; r->v = v; break;
    case OPRND_TYPE_IMM5b_7_31: if (v > 31 || v < 7) return -1; r->k = K_IMM; r->v = v; break;
    case OPRND_TYPE_IMM5b_VSH: r->k = K_IMM; r->v = ((v & 1) << 4) | (v >> 1); break;
    case OPRND_TYPE_MSB2SIZE: c->msbsize = v; return 1;            /* nie emitujemy */
    case OPRND_TYPE_LSB2SIZE:                                      /* emitujemy msb, lsb */
        r->k = K_IMM; r->v = c->msbsize + v; out->n++;
        r = &out->o[out->n]; memset(r, 0, sizeof *r); r->k = K_IMM; r->v = v; break;
    case OPRND_TYPE_IMM1b: case OPRND_TYPE_IMM2b: case OPRND_TYPE_IMM4b: case OPRND_TYPE_IMM5b:
    case OPRND_TYPE_IMM5b_LS: case OPRND_TYPE_IMM7b: case OPRND_TYPE_IMM8b: case OPRND_TYPE_IMM12b:
    case OPRND_TYPE_IMM15b: case OPRND_TYPE_IMM16b: case OPRND_TYPE_IMM16b_MOVIH: case OPRND_TYPE_IMM16b_ORI:
        r->k = K_IMM; r->v = v; break;
    case OPRND_TYPE_OFF8b: case OPRND_TYPE_OFF16b:
        r->k = K_LIT; r->v = (c->pc + (v << o->shift)) & 0xfffffffc; break;
    case OPRND_TYPE_BLOOP_OFF4b: case OPRND_TYPE_BLOOP_OFF12b: case OPRND_TYPE_OFF11b:
    case OPRND_TYPE_OFF16b_LSL1: case OPRND_TYPE_IMM_OFF18b: case OPRND_TYPE_OFF26b:
    case OPRND_TYPE_UNCOND10b: case OPRND_TYPE_UNCOND16b: case OPRND_TYPE_COND10b: case OPRND_TYPE_COND16b:
        if (v & ((max >> 1) + 1)) v |= ~max;
        r->k = K_ADDR; r->v = c->pc + (v << o->shift); break;
    case OPRND_TYPE_CONSTANT: case OPRND_TYPE_FCONSTANT:
        r->k = K_LIT; r->v = (c->pc + (v << o->shift)) & 0xfffffffc; break;
    case OPRND_TYPE_ELRW_CONSTANT:
        v = 0x80 + ((~v) & 0x7f); v <<= o->shift;
        r->k = K_LIT; r->v = (c->pc + v) & 0xfffffffc; break;
    case OPRND_TYPE_SFLOAT: case OPRND_TYPE_DFLOAT: case OPRND_TYPE_HFLOAT_FMOVI:
    case OPRND_TYPE_SFLOAT_FMOVI: case OPRND_TYPE_DFLOAT_FMOVI:
        r->k = K_IMM; r->v = c->inst; break;
    case OPRND_TYPE_LABEL_WITH_BRACKET: r->k = K_LABEL; r->v = v << o->shift; break;
    case OPRND_TYPE_OIMM3b: case OPRND_TYPE_OIMM4b: case OPRND_TYPE_OIMM5b: case OPRND_TYPE_OIMM5b_IDLY:
    case OPRND_TYPE_OIMM8b: case OPRND_TYPE_OIMM12b: case OPRND_TYPE_OIMM16b: case OPRND_TYPE_OIMM18b:
        r->k = K_IMM; r->v = v + 1; break;
    case OPRND_TYPE_OIMM5b_BMASKI: if (v > 32 || v < 16) return -1; r->k = K_IMM; r->v = v + 1; break;
    case OPRND_TYPE_FREGLIST_DASH: r->k = K_IMM; r->v = v; break;
    case OPRND_TYPE_REGLIST_DASH:
        if ((v & 0x1f) + (v >> 5) > 31) return -1;
        r->k = K_RANGE; r->lo = v >> 5; r->hi = (v & 0x1f) + (v >> 5); break;
    case OPRND_TYPE_PSR_BITS_LIST: r->k = K_IMM; r->v = v; break;
    case OPRND_TYPE_REGbsp: case OPRND_TYPE_REGsp: r->k = K_REG; r->v = 14; break;
    case OPRND_TYPE_AREG_WITH_LSHIFT: {
        unsigned s = v & 0x1f, sh = s == 1 ? 0 : s == 2 ? 1 : s == 4 ? 2 : s == 8 ? 3 : 0;
        r->k = K_RSH; r->v = v >> 5; r->sh = sh; break; }
    case OPRND_TYPE_AREG_WITH_LSHIFT_FPU: r->k = K_RSH; r->v = v >> 2; r->sh = v & 3; break;
    case OPRND_TYPE_VREG_WITH_INDEX: case OPRND_TYPE_FREG_WITH_INDEX: r->k = K_CREG; r->v = v; r->sh = 0xff; break;
    case OPRND_TYPE_REGr4_r7: return 1;
    case OPRND_TYPE_CONST1: r->k = K_IMM; r->v = 1; break;
    case OPRND_TYPE_REG_r1a: case OPRND_TYPE_REG_r1b: r->k = K_REG; r->v = 1; break;
    case OPRND_TYPE_REG_r28: r->k = K_REG; r->v = 28; break;
    case OPRND_TYPE_REGLIST_DASH_COMMA: r->k = K_PLIST; r->v = v; break;
    default: return -1;
    }
    out->n++;
    return 0;
}

static int operand(Ctx *c, const struct operand *o, Ins *out)
{
    if (o->mask == HAS_SUB_OPERAND) {
        const struct soperand *s = (const struct soperand *)o;
        if (operand(c, &s->subs[0], out) < 0) return -1;
        return operand(c, &s->subs[1], out) < 0 ? -1 : 0;
    }
    return one(c, o, out) < 0 ? -1 : 0;
}

int csky_decode(uint32_t pc, uint16_t (*fetch16)(uint32_t), Ins *out)
{
    uint32_t inst = fetch16(pc);
    int len = 2;
    if ((inst & 0xc000) == 0xc000) { inst = (inst << 16) | fetch16(pc + 2); len = 4; }
    for (const struct csky_opcode *p = csky_v2_opcodes; p->mnemonic; p++) {
        for (int i = 0; i < OP_TABLE_NUM; i++) {
            const struct csky_opcode_info *pi = len == 2 ? &p->op16[i] : &p->op32[i];
            unsigned m = infomask(pi);
            if (m == 0 || (inst & m) != pi->opcode) continue;
            /* dopasowanie: próbujemy zdekodować operandy */
            Ctx c = { pc, inst, pi, 0 };
            memset(out, 0, sizeof *out);
            out->mn = p->mnemonic; out->len = len; out->word = inst;
            int bad = 0;
            if (pi->operand_num == -1) bad = operand(&c, &pi->oprnd.oprnds[0], out) < 0;
            else for (int k = 0; k < pi->operand_num && !bad; k++) bad = operand(&c, &pi->oprnd.oprnds[k], out) < 0;
            if (!bad) return 0;
            goto next;   /* dis: przy błędzie operandu przechodzi do kolejnego wpisu tablicy */
        }
    next:;
    }
    memset(out, 0, sizeof *out);
    out->mn = NULL; out->len = len; out->word = inst;
    return -1;
}
