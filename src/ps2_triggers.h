#ifndef AOE2DC_PS2_TRIGGERS_H
#define AOE2DC_PS2_TRIGGERS_H

#include <stddef.h>
#include <stdint.h>

struct ps2_live_world;

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PS2_TRIGGER_DISABLED = 0,
    PS2_TRIGGER_ACTIVE = 1,
    PS2_TRIGGER_COMPLETED = 2,
    PS2_TRIGGER_ERROR = 3
};

/* Initializes native trigger states and elapsed seconds from the scenario
 * without mutating its template. Failure leaves existing runtime unchanged. */
int ps2_triggers_init(struct ps2_live_world *w);

/* Original trigger block only, NOT a complete game save.
 * Save allocates caller-owned bytes; timers use original whole seconds.
 * Restore requires an identical trigger definition and consumes the entire
 * block. It replaces only trigger state/time, resets the evaluation fraction,
 * and leaves the runtime untouched on failure. */
int ps2_triggers_save(const struct ps2_live_world *w, uint8_t **data, size_t *size);
int ps2_triggers_restore(struct ps2_live_world *w, const uint8_t *data, size_t size);

/* DC: the index-th chat or instructions text of the scenario exactly as its
 * effect shows it, so saved games can refer to it. 0 past the last one. */
int ps2_triggers_text(const struct ps2_live_world *w, int index, char *out, size_t size);

/* DC: after loading a game, gives its messages on screen their time again. */
void ps2_triggers_restart_texts(struct ps2_live_world *w);

/* Releases trigger runtime buffers owned by w. */
void ps2_triggers_release(struct ps2_live_world *w);

/* Whether some objective is no longer as the scenario had it. */
int ps2_triggers_objective_touched(const struct ps2_live_world *w);

/* 1D988E0 with 3041B0: the objectives still to do, in their order and with a
 * blank line after each. Returns how many there are, done or not, that count. */
int ps2_triggers_objectives(const struct ps2_live_world *w, char *out, size_t size);

/* 23AD20: message 0 (instructions) or 1 (hints) of the scenario, "" without. */
void ps2_triggers_message(const struct ps2_live_world *w, int which, char *out, size_t size);

/* Advances trigger evaluation/effects for w (evaluated every ~250 ms).
 * Returns count of triggers fired in this tick, or -1 on error. */
int ps2_triggers_tick(struct ps2_live_world *w, uint32_t dt_ms);

#ifdef __cplusplus
}
#endif

#endif
