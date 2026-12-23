/* Warstwa sprzętowa programów SPARKSOME uruchamianych jako gość gry BIG EATER
   (patrz start.S). Wszystkie procedury odtwarzają to, co robi SDK gospodarza. */
#ifndef PLATFORM_H
#define PLATFORM_H
#include <stdint.h>
#include "hw.h"

#define SCREEN_W 320
#define SCREEN_H 240

extern volatile uint32_t ms;     /* milisekundy od przejęcia (CORET) */
extern int aud_rate;             /* częstotliwość DAC ustawiona przez gospodarza (Hz) */

/* audio_cb(dst, n): wypełnia n próbek mono (wołane z przerwania DAC) */
typedef void (*audio_fn)(int16_t *dst, int n);

int dac_rate(void);                         /* częstotliwość DAC z rejestru gospodarza (Hz) */
void platform_tick_start(void);             /* z start.S: CORET + karmienie watchdoga */
void platform_init(audio_fn cb);            /* po przejęciu, przed pętlą programu */
void lcd_present(const uint16_t *frame);    /* kopiuje klatkę do bufora w SRAM i wysyła na panel */
unsigned pad_read(void);                    /* bity PAD_* */
int menu_button(void);                      /* przycisk menu (pin 41) */
void idle_until(uint32_t t);                /* czeka do ms == t (bez instrukcji wait) */
void irq_off(void);
void irq_on(void);
void exit_to_menu(void);

#endif
