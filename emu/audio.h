#ifndef AUDIO_H
#define AUDIO_H

#include <stdint.h>
#include "state.h"

#define AUDIO_BASE 0x40008000u
int audio_handles(uint32_t address);
uint32_t audio_read(uint32_t address, int size);
void audio_write(uint32_t address, uint32_t value, int size);
void audio_reset(void);
void audio_advance(uint32_t cycles);
uint32_t audio_next_event(void);
void audio_finish(void);
void audio_flush(void);
void audio_pause(int paused);
size_t audio_state(StateRegion *regions);

#endif
