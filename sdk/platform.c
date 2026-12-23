/* Warstwa sprzętowa programów SPARKSOME (gość gry BIG EATER), zgodna ze śladem
   MMIO sterowników SDK gospodarza (opis w sdk/README.md). */
#include "platform.h"

#define AUD_HALF 512                                    /* próbek w połowie bufora */
#define AUD_N (AUD_HALF * 2)
#define FB_SRAM  0x20010000u                            /* bufor ramki czytany przez LCDC */
#define AUD_SRAM 0x20036000u                            /* bufor DMA dźwięku */

volatile uint32_t ms;
int aud_rate = 8000;
static audio_fn aud_cb;
static int lcd_busy;

void irq_off(void) { __asm__ volatile("psrclr ie" ::: "memory"); }
void irq_on(void) { __asm__ volatile("psrset ee, ie" ::: "memory"); }

/* ---------- dźwięk ---------- */
static uint32_t dac_thresholds(void)
{
    uint32_t bytes = AUD_N * 2;
    return ((bytes >> 8) - 1) << 16 | ((bytes >> 7) - 1) << 24;
}
static void audio_fill(int16_t *dst)
{
    if (aud_cb) aud_cb(dst, AUD_HALF);
    else for (int i = 0; i < AUD_HALF; i++) dst[i] = 0;
}

void irq_dispatch(uint32_t vec)
{
    if (vec == 32 + IRQ_CORET) { (void)CORET_CTRL; ms++; WDT_KEY = WDT_FEED; return; }  /* jak takt SDK */
    if (vec == 32 + IRQ_DAC) {
        int16_t *buf = (int16_t *)AUD_SRAM;
        uint32_t st = DAC_STATUS;
        if (st & 1) {                                   /* zagrana pierwsza połowa */
            DAC_STATUS = 1;
            DAC_DMA_CTRL = (DAC_DMA_CTRL & 0xffffu) | dac_thresholds();
            audio_fill(buf);
        }
        if (st & 2) {                                   /* zagrany cały bufor: następny przebieg */
            DAC_STATUS = 2;
            DAC_DMA_ADDR = AUD_SRAM;
            DAC_DMA_LEN = AUD_N - 1;
            audio_fill(buf + AUD_HALF);
        }
    }
}

int dac_rate(void)
{
    uint32_t v = DAC_CLOCK;
    static const int rates[16] = { 48000, 24000, 12000, 0, 44100, 22050, 11025, 0, 32000, 16000, 8000 };
    int r = rates[v & 15];
    return r ? r : 8000;
}

static void audio_start(void)
{
    int16_t *buf = (int16_t *)AUD_SRAM;
    aud_rate = dac_rate();                             /* częstotliwość zostaje taka, jak ustawił gospodarz */
    audio_fill(buf);
    audio_fill(buf + AUD_HALF);
    DAC_STATUS = 7;
    DAC_DMA_ADDR = AUD_SRAM;
    DAC_DMA_LEN = AUD_N - 1;
    uint32_t c = DAC_DMA_CTRL | 0x10u;
    c = (c & 0xffffu) | dac_thresholds();
    DAC_DMA_CTRL = c;
    DAC_DMA_CTRL = c | 1u;
    DAC_IRQ_MASK = DAC_IRQ_MASK | 3u;
    VIC_ISER0 = 1u << IRQ_DAC;
    DAC_EN = DAC_EN | 1u;
}

/* ---------- LCD ---------- */
static void lcd_wait(void)
{
    if (!lcd_busy) return;
    for (int n = 0; n < 4000000; n++) if (LCD_IFSTA & 1) break;
    LCD_IFSTA = 1;
    lcd_busy = 0;
}
static void lcd_command(uint32_t cmd)
{
    uint32_t v = LCD_CON1 & ~(1u << 17);
    LCD_CON1 = v;
    v &= ~(1u << 18); LCD_CON1 = v;
    v |= 1u << 19;    LCD_CON1 = v;
    LCD_CMD = cmd;
    for (int n = 0; n < 1000000 && (LCD_IFSTA & (1u << 17)); n++) ;
    LCD_CON1 = LCD_CON1 | (1u << 17);
}
static unsigned pad_raw;                       /* surowy odczyt pada dla podglądu diagnostycznego */
int menu_button(void);
void lcd_present(const uint16_t *frame)
{
    lcd_wait();
    const uint32_t *s = (const uint32_t *)frame;
    uint32_t *d = (uint32_t *)FB_SRAM;
    for (int i = 0; i < SCREEN_W * SCREEN_H / 2; i += 4) { d[i] = s[i]; d[i + 1] = s[i + 1]; d[i + 2] = s[i + 2]; d[i + 3] = s[i + 3]; }
    /* Diagnostyka pada (test na sprzęcie): 9 kwadratów 4x4 w lewym dolnym rogu,
       kolejno A B SELECT START UP DOWN LEFT RIGHT (surowe bity przed filtrem) i przycisk menu PC9.
       Biały = wciśnięty, ciemnoszary = puszczony. Bez wciśniętych przycisków nic nie rysuje. */
    {
        uint16_t *fb = (uint16_t *)FB_SRAM;
        unsigned bits = pad_raw | (unsigned)menu_button() << 8;
        for (int k = 0; bits && k < 9; k++)
            for (int y = 232; y < 236; y++)
                for (int x = 2 + 6 * k; x < 6 + 6 * k; x++)
                    fb[y * SCREEN_W + x] = (bits >> k) & 1 ? 0xffff : 0x2104;
    }
    lcd_command(0x2c);                                  /* zapis pamięci obrazu panelu */
    LCD_OSD0_CFG = 0;
    LCD_OSD0_WIN = (uint32_t)(SCREEN_H - 1) << 16 | (SCREEN_W - 1);
    LCD_OSD0_ADR = FB_SRAM;
    LCD_OSD0_WLEN = SCREEN_W * SCREEN_H / 2;
    uint32_t c = LCDCON;
    LCDCON = c & ~0x40u;
    LCDCON = c | 0x40u;
    uint32_t v = LCD_CON1 & ~(1u << 17);
    LCD_CON1 = v;
    LCD_CON1 = v | (1u << 20);                          /* start transferu */
    lcd_busy = 1;
}

/* ---------- pad ---------- */
/* Opóźnienie mierzone licznikiem CORET (240 taktów = 1 us, LOAD = 239999). */
static void delay_us(unsigned us)
{
    uint32_t need = us * 240u, done = 0, prev = CORET_VAL;
    while (done < need) {
        uint32_t cur = CORET_VAL;
        done += prev >= cur ? prev - cur : prev + 240000u - cur;
        prev = cur;
    }
}

/* Pad NES (rejestr przesuwny): latch PA11, zegar PA10, dane 1P PA8 (aktywne 0).
   Sekwencja i czasy dokładnie jak w BIG EATER (0x380044b0): zatrzask 10 us, przerwa
   10 us, potem 8 razy: odczyt, zegar 1 na 10 us, zegar 0 na 10 us. Pierwsza wersja
   nie miała opóźnień i na konsoli każdy przycisk kończył się wyjściem do menu.
   Odczyt „wszystko wciśnięte” gra też traktuje jako brak pada. */
#define PAD_US 10
unsigned pad_read(void)
{
    unsigned v = 0, o = GPIOA_ODAT & ~(3u << 10);
    GPIOA_ODAT = o | 1u << 11;
    delay_us(PAD_US);
    GPIOA_ODAT = o;
    delay_us(PAD_US);
    for (int i = 0; i < 8; i++) {
        if (!(GPIOA_IDAT & (1u << 8))) v |= 1u << i;
        GPIOA_ODAT = o | 1u << 10;
        delay_us(PAD_US);
        GPIOA_ODAT = o;
        delay_us(PAD_US);
    }
    pad_raw = v;
    /* odczyt niemożliwy fizycznie (góra+dół albo lewo+prawo) = zakłócenie */
    if ((v & (PAD_UP | PAD_DOWN)) == (PAD_UP | PAD_DOWN) || (v & (PAD_LEFT | PAD_RIGHT)) == (PAD_LEFT | PAD_RIGHT)) return 0;
    return v;
}
int menu_button(void) { return !(GPIOC_IDAT & (1u << 9)); }

/* ---------- czas ---------- */
extern void spk_idle(void);
void idle_until(uint32_t t) { while ((int)(ms - t) < 0) spk_idle(); }

/* ---------- start po przejęciu ---------- */
/* Wołane z start.S przed main: takt 1 ms (i z nim karmienie watchdoga) działa,
   zanim program zacznie liczyć tablice. Bez tego długa inicjalizacja programu
   (np. make_theme w demie) mogłaby przekroczyć limit watchdoga gospodarza. */
void platform_tick_start(void)
{
    WDT_KEY = WDT_FEED;
    /* CORET jak w SDK: 1 ms przy 240 MHz */
    CORET_CTRL = 0;
    CORET_LOAD = 240000 - 1;
    CORET_VAL = 0;
    CORET_CTRL = 7;
    VIC_ISER0 = 1u << IRQ_CORET;
    irq_on();
}

void platform_init(audio_fn cb)
{
    aud_cb = cb;
    WDT_KEY = WDT_FEED;
    /* LCD: gospodarz czeka na koniec transferu przed kolejną klatką, więc panel jest wolny */
    LCD_IFSTA = 1;
    lcd_busy = 0;
    /* DAC gospodarza: zatrzymanie, nasz bufor i nasze przerwanie */
    DAC_EN = DAC_EN & ~1u;
    DAC_IRQ_MASK = 0;
    DAC_STATUS = 7;
    audio_start();
    irq_on();
}

/* ---------- powrót do menu: pusta ścieżka w DFPA i reset przez CHR ---------- */
void exit_to_menu(void)
{
    irq_off();
    DAC_EN = 0;
    volatile uint8_t *d = (volatile uint8_t *)DFPA_BASE;
    if (*(volatile uint32_t *)DFPA_BASE == DFPA_MAGIC) {
        d[7] = 0;
        uint8_t sum = 0;
        for (int i = 0; i < 0x3ff; i++) sum += d[i];
        d[0x3ff] = (uint8_t)-sum;
    }
    uint32_t chr;
    __asm__ volatile("mfcr %0, cr<31, 0>" : "=r"(chr));
    chr = (chr & 0xffffu) | 0xABCD0000u;
    __asm__ volatile("sync\n\tmtcr %0, cr<31, 0>\n\tsync" : : "r"(chr) : "memory");
    for (;;) ;
}
