#ifndef AOE2DC_PS2_LIVE_VISIBILITY_SAVE_H
#define AOE2DC_PS2_LIVE_VISIBILITY_SAVE_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

/* Internal DC section; requires unchanged live objects and diplomacy.
 * The returned buffer is caller-owned. Not a complete playable save. */
int ps2_live_visibility_save(const struct ps2_live_world *world,
                             uint8_t **data, size_t *size);
int ps2_live_visibility_restore(struct ps2_live_world *world,
                                const uint8_t *data, size_t size);

/* RLE-wrapped A2VS section; bounded decode still uses the same validated
 * restore path. This is not a full VMU game save. */
int ps2_live_visibility_save_compact(const struct ps2_live_world *world,
                                     uint8_t **data, size_t *size);
int ps2_live_visibility_restore_compact(struct ps2_live_world *world,
                                        const uint8_t *data, size_t size);

#endif
