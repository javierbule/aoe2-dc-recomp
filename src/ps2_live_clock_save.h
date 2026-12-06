#ifndef AOE2DC_PS2_LIVE_CLOCK_SAVE_H
#define AOE2DC_PS2_LIVE_CLOCK_SAVE_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

/* Internal DC clock/RNG section; not a full playable save. Returned data is
 * caller-owned. Restore synchronizes derived world timestamps. */
int ps2_live_clock_save(const struct ps2_live_world *world,
                        uint8_t **data, size_t *size);
int ps2_live_clock_restore(struct ps2_live_world *world,
                           const uint8_t *data, size_t size);

#endif
