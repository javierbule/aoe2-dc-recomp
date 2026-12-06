#ifndef AOE2DC_PS2_LIVE_INDEX_SAVE_H
#define AOE2DC_PS2_LIVE_INDEX_SAVE_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

/* Internal explored-object search index; requires the same live object roster.
 * Does not recreate objects or their actions and is not a VMU game save. */
int ps2_live_index_save(const struct ps2_live_world *world,
                        uint8_t **data, size_t *size);
int ps2_live_index_restore(struct ps2_live_world *world,
                           const uint8_t *data, size_t size);

#endif
