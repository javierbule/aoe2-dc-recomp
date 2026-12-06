#ifndef AOE2DC_PS2_LIVE_VITALS_SAVE_H
#define AOE2DC_PS2_LIVE_VITALS_SAVE_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

/* Internal DC object vitality section, not object reconstruction. Only
 * unchanged object rosters/positions; changed health requires no damage
 * graphics, and changed construction must stay unfinished. */
int ps2_live_vitals_save(const struct ps2_live_world *world,
                         uint8_t **data, size_t *size);
int ps2_live_vitals_restore(struct ps2_live_world *world,
                            const uint8_t *data, size_t size);

#endif
