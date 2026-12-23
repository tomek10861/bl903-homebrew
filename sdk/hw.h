/* Rejestry TXW81x używane przez programy SPARKSOME (adresy ustalone ze śladu MMIO gry BIG EATER). */
#ifndef HW_H
#define HW_H
#include <stdint.h>

#define REG(a) (*(volatile uint32_t *)(a))

/* LCDC 0x40007000. Klatka jak w sterowniku SDK (ślad BIG EATER):
   komenda 0x2C do panelu, okno, adres, LCDCON bit 6 0→1, start bitem 20 w CON1. */
#define LCDCON          REG(0x40007000)
#define LCD_CON1        REG(0x40007004)   /* 17: tryb danych, 18/19: tryb komendy, 20: start transferu */
#define LCD_CMD         REG(0x4000700c)
#define LCD_IFSTA       REG(0x40007018)   /* 0: koniec transferu (zapis 1 kasuje), 17: zajęty */
#define LCD_OSD0_ADR    REG(0x40007038)
#define LCD_OSD0_WLEN   REG(0x40007040)
#define LCD_OSD0_WIN    REG(0x40007044)
#define LCD_OSD0_CFG    REG(0x40007048)

/* DAC + DMA 0x40008000. Progi przerwań jak w SDK: pole 16..23 = bajty/256 − 1 (połowa),
   pole 24..31 = bajty/128 − 1 (koniec bufora). */
#define DAC_EN          REG(0x40008000)
#define DAC_DMA_CTRL    REG(0x40008004)
#define DAC_DMA_ADDR    REG(0x4000800c)
#define DAC_DMA_LEN     REG(0x40008014)
#define DAC_STATUS      REG(0x40008024)
#define DAC_IRQ_MASK    REG(0x40008028)
#define DAC_CLOCK       REG(0x4000802c)

/* GPIO: pad NES — latch PA11, zegar PA10, dane 1P PA8 (aktywne 0); PC9 = przycisk menu */
#define GPIOA_IDAT      REG(0x40020a20)
#define GPIOA_ODAT      REG(0x40020a24)
#define GPIOC_IDAT      REG(0x40020c20)

/* blok DFPA (docs/HARDWARE.md) */
#define DFPA_BASE       0x20043800u
#define DFPA_MAGIC      0x44465041u

/* Watchdog (WDT_BASE = APB1 + 0x5000). Gospodarz uruchamia go przy starcie
   (BIG EATER 0x3800f740: klucze 0xDDDD, 0xAA55, 0x5555, dzielnik 4, 0xCCCC)
   i karmi kluczem 0xAAAA w przerwaniu taktu systemu co 1 ms (0x3801a5b2).
   Po przejęciu musimy karmić go sami, inaczej układ się zresetuje. */
#define WDT_KEY         REG(0x40015004)
#define WDT_FEED        0xaaaau

/* CORET i VIC */
#define CORET_CTRL      REG(0xe000e010)
#define CORET_LOAD      REG(0xe000e014)
#define CORET_VAL       REG(0xe000e018)
#define VIC_ISER0       REG(0xe000e100)
#define IRQ_DAC         17
#define IRQ_CORET       25

/* bity pada w kolejności rejestru przesuwnego NES */
enum { PAD_A = 1, PAD_B = 2, PAD_SELECT = 4, PAD_START = 8,
       PAD_UP = 16, PAD_DOWN = 32, PAD_LEFT = 64, PAD_RIGHT = 128 };

#endif
