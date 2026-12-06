#ifndef AOE2DC_PS2_LIVE_OBJECT_MANIFEST_H
#define AOE2DC_PS2_LIVE_OBJECT_MANIFEST_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

/* DC-only guard for restoring object-dependent sections, not an object save.
 * The caller owns *data. Verification never modifies the world. */
int ps2_live_object_manifest_save(const struct ps2_live_world *world,
                                  uint8_t **data, size_t *size);
int ps2_live_object_manifest_verify(const struct ps2_live_world *world,
                                    const uint8_t *data, size_t size);

#endif
