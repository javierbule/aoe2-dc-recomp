#ifndef AOE2DC_PS2_LIVE_UI_SAVE_H
#define AOE2DC_PS2_LIVE_UI_SAVE_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

/* Internal DC texts/message history section. Caller owns *data. Requires
 * the separate clock/trigger sections for a consistent resumed scenario. */
int ps2_live_ui_save(const struct ps2_live_world *world,
                     uint8_t **data, size_t *size);
int ps2_live_ui_restore(struct ps2_live_world *world,
                        const uint8_t *data, size_t size);

#endif
