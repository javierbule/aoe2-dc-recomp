#ifndef AOE2DC_PS2_LIVE_SELECTION_SAVE_H
#define AOE2DC_PS2_LIVE_SELECTION_SAVE_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

/* Internal live HUD selection and last-order state. Requires an identical
 * object roster; does not restore native player selections or actions. */
int ps2_live_selection_save(const struct ps2_live_world *world,
                            uint8_t **data, size_t *size);
int ps2_live_selection_restore(struct ps2_live_world *world,
                               const uint8_t *data, size_t size);

#endif
