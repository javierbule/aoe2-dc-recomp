#ifndef AOE2DC_PS2_LIVE_AI_SAVE_H
#define AOE2DC_PS2_LIVE_AI_SAVE_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

/* Internal DC section: compiled-script identity and mutable AI state.
 * Version2 also stores the native production-building cache. Version1 restore
 * initializes its absent cache to the original constructor's -1 entries.
 * The returned buffer is caller-owned. Not a complete playable save. */
int ps2_live_ai_save(const struct ps2_live_world *world,
                     uint8_t **data, size_t *size);
int ps2_live_ai_restore(struct ps2_live_world *world,
                        const uint8_t *data, size_t size);

#endif
