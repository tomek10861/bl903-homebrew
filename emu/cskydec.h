/* Dekoder C-SKY ABIv2 oparty na oryginalnej tablicy csky_v2_opcodes z binutils.
   Algorytm dopasowania i reguły wartości operandów odwzorowują opcodes/csky-dis.c. */
#ifndef CSKYDEC_H
#define CSKYDEC_H
#include <stdint.h>

enum okind { K_NONE, K_REG, K_IMM, K_LIT, K_ADDR, K_CREG, K_RSH, K_RANGE, K_PLIST, K_LABEL };

typedef struct {
    uint8_t k;      /* okind */
    uint8_t sh;     /* dla K_RSH: przesunięcie; dla K_CREG: sel */
    uint8_t lo, hi; /* dla K_RANGE */
    uint32_t v;     /* rejestr / wartość / adres */
} Opnd;

typedef struct {
    const char *mn;
    int len;        /* 2 lub 4 */
    int n;          /* liczba spłaszczonych operandów */
    uint32_t word;
    Opnd o[6];
} Ins;

/* Zwraca 0 gdy OK, -1 gdy nie rozpoznano. fetch16(addr) czyta półsłowo LE. */
int csky_decode(uint32_t pc, uint16_t (*fetch16)(uint32_t), Ins *out);
#endif
