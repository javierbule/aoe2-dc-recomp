#ifndef AOE2DC_PS2_ACTION_K3_H
#define AOE2DC_PS2_ACTION_K3_H

#include "ps2_action.h"

/* Borrowed services of the pooled kind3/kind4 action bodies. These are the
 * actual original call targets, never fallbacks; a NULL entry needed on a
 * path is diagnosed at its original call position. */
typedef struct ps2_action_k3_view {
    const ps2_action_queue_view_t *queue; /* action vt+5C/+60/+64, child-list vt+18 */
    const float *world_step;              /* owner player's world+AC time step */
    /* Original 34AF70(self), not yet ported. Status 1/-1; the original v0 is
     * written to *result, of which only nonzero matters. */
    int (*func_34AF70)(ps2_action_state_t *self, const ps2_action_queue_view_t *queue,
                       int32_t *result);
} ps2_action_k3_view_t;

/* Complete original kind3 vt+30 update 34AB60: retires stale/dead/unallied
 * or full targets (vt+5C NULL, state 0x0B) and stale secondaries (vt+60),
 * then by state: 0D notifies owner vt+168 (0x1F9, 0x269) and returns3, 1
 * returns1, 2 counts f2C (float bits) down by the world step to state4, 4
 * and 0B follow the child list; other states return0. -1 is diagnosed. */
int ps2_func_34AB60(ps2_action_state_t *self, const ps2_action_k3_view_t *view);
/* Complete original kind4 vt+30 update 34BA30: 0D notifies owner vt+168
 * with the behavior's 1471A0 word, sets state2 and returns3; 1 returns1;
 * 0B follows the child list; other states return0. -1 is diagnosed. */
int ps2_func_34BA30(ps2_action_state_t *self, const ps2_action_queue_view_t *queue);
/* Complete original kind4 vt+3C 34BBA0: the target argument is ignored;
 * negative x or y selects state3, otherwise x/y/z are stored and state0B
 * is selected. Returns the original1, or -1 diagnosed. */
int ps2_func_34BBA0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *queue);

#endif
