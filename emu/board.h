#ifndef BOARD_H
#define BOARD_H

#include <stdint.h>
#include "state.h"

#define DFPA_ADDR 0x20043800u
#define DFPA_SIZE 0x400u
extern int irq_dirty, board_reset_requested;
extern uint64_t board_cycles, input_cycles;

void board_init(void);
void board_boot(uint32_t idle_loop);     /* adres pętli oczekiwania SDK albo 0 */
int board_hook(uint32_t pc);
void board_tick(void);
int board_irq(void);
void board_advance(uint32_t n);
uint32_t board_next_event(void);
void board_finish(void);
void board_prepare_hooks(void);
size_t board_state(StateRegion *regions);
void board_pacing_reset(void);
void board_redraw(void);
void board_screenshot(void);

#endif
