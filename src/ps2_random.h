#ifndef AOE2DC_PS2_RANDOM_H
#define AOE2DC_PS2_RANDOM_H

#include <stdint.h>

/* Original shared libc state; independent of the host/KOS rand stream. */
void ps2_func_119858(uint32_t seed);
/* Reads the original shared RNG state without advancing it. */
uint32_t ps2_random_get_state(void);
int ps2_func_119868(void);
int ps2_func_1AAB30(void);

#endif
