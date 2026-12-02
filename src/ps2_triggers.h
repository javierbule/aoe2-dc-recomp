#ifndef AOE2DC_PS2_TRIGGERS_H
#define AOE2DC_PS2_TRIGGERS_H

#include <stdint.h>

struct ps2_live_world;

#ifdef __cplusplus
extern "C" {
#endif

/* Initializes runtime trigger enable state and objective text from
 * w->session->world->triggers without mutating the source template. */
int ps2_triggers_init(struct ps2_live_world *w);

/* Releases trigger runtime buffers owned by w. */
void ps2_triggers_release(struct ps2_live_world *w);

/* Advances trigger evaluation/effects for w (evaluated every ~250 ms).
 * Returns count of triggers fired in this tick, or -1 on error. */
int ps2_triggers_tick(struct ps2_live_world *w, uint32_t dt_ms);

#ifdef __cplusplus
}
#endif

#endif
