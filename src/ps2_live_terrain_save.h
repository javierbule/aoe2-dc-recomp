#ifndef AOE2DC_PS2_LIVE_TERRAIN_SAVE_H
#define AOE2DC_PS2_LIVE_TERRAIN_SAVE_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

#ifdef __cplusplus
extern "C" {
#endif

/* DC-only terrain section, not a complete save. Captures mutable terrain
 * types, not unit occupancy, elevation, visibility or object/action state.
 * The returned buffer is caller-owned. Restore requires the same campaign
 * scenario and reconstructs terrain classes and navigation caches. */
int ps2_live_terrain_save(const struct ps2_live_world *world,
                          uint8_t **data, size_t *size);
int ps2_live_terrain_restore(struct ps2_live_world *world,
                             const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif
