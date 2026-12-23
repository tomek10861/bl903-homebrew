#ifndef STATE_H
#define STATE_H

#include <stddef.h>
#include <stdint.h>

typedef struct { void *data; size_t size; } StateRegion;
#define REGION(obj) (StateRegion){ &(obj), sizeof(obj) }

int state_save(const char *file, uint64_t image, const StateRegion *regions, size_t count);
int state_load(const char *file, uint64_t image, const StateRegion *regions, size_t count);
uint64_t state_hash(const void *data, size_t size, uint64_t hash);

#endif
