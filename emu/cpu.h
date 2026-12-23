#ifndef CPU_H
#define CPU_H
#include <stdint.h>
#include "cskydec.h"

typedef struct {
    uint32_t r[32], pc, psr, c, hi, lo;
    uint32_t cr[64];
    uint64_t icount;
    int halt, waiting, trace, trace_exc;
    uint32_t code_lo, code_hi;
    int (*hook)(uint32_t pc);
} Cpu;
extern Cpu cpu;

void mem_map(uint32_t base, uint32_t size);
uint8_t *mem_ptr(uint32_t a);
uint32_t rd(uint32_t a, int sz);
void wr(uint32_t a, uint32_t v, int sz);
void icache_inval(uint32_t a);
void icache_flush(void);
uint32_t get_psr(void);
void set_psr(uint32_t v);
void raise_exc(int vec, uint32_t ret_pc);
int step(void);

/* dostarczane przez maszynę */
uint32_t mmio_read(uint32_t a, int sz);
void mmio_write(uint32_t a, uint32_t v, int sz);
#endif
