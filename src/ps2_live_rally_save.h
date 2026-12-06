#ifndef AOE2DC_PS2_LIVE_RALLY_SAVE_H
#define AOE2DC_PS2_LIVE_RALLY_SAVE_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

/* Internal building rally settings. Requires identical live objects and does
 * not reconstruct production or make a playable VMU save. */
int ps2_live_rally_save(const struct ps2_live_world *world,
                        uint8_t **data, size_t *size);
int ps2_live_rally_restore(struct ps2_live_world *world,
                           const uint8_t *data, size_t size);

#endif
