#ifndef AOE2DC_PS2_LIVE_ECONOMY_H
#define AOE2DC_PS2_LIVE_ECONOMY_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

#ifdef __cplusplus
extern "C" {
#endif

/* DC-only economy section for a future whole-world save; NOT a game save.
 * The returned buffer is owned by the caller. A failed operation does not
 * alter outputs or the running world's resource balances. The session's
 * campaign/scenario identity and map shape must match on restore. */
int ps2_live_economy_save(const struct ps2_live_world *world,
                          uint8_t **data, size_t *size);
int ps2_live_economy_restore(struct ps2_live_world *world,
                             const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif
