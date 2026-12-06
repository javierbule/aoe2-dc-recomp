#include "ps2_random.h"

/* Original libc environment +0x58 is initially 1. */
static uint32_t random_state = 1;

void ps2_func_119858(uint32_t seed) {
    random_state = seed;
}

uint32_t ps2_random_get_state(void) {
    return random_state;
}

int ps2_func_119868(void) {
    random_state = random_state * UINT32_C(0x41C64E6D) + UINT32_C(0x3039);
    return (int)(random_state & UINT32_C(0x7FFFFFFF));
}

int ps2_func_1AAB30(void) {
    return ps2_func_119868() % 0x8000;
}
