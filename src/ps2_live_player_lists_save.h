#ifndef AOE2DC_PS2_LIVE_PLAYER_LISTS_SAVE_H
#define AOE2DC_PS2_LIVE_PLAYER_LISTS_SAVE_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

/* Internal ordered player object lists; requires identical live objects and
 * does not reconstruct units, actions, or a playable VMU save. */
int ps2_live_player_lists_save(const struct ps2_live_world *world,
                               uint8_t **data, size_t *size);
int ps2_live_player_lists_restore(struct ps2_live_world *world,
                                  const uint8_t *data, size_t size);

#endif
