#ifndef AOE2DC_PS2_ACTION_BUILD_H
#define AOE2DC_PS2_ACTION_BUILD_H

#include "ps2_action.h"

/* Borrowed services of the pooled kind0x65 (build) action bodies. These are
 * the actual original call targets, never fallbacks; a NULL entry needed on
 * a path is diagnosed at its original call position. */
typedef struct ps2_action_build_view {
    const ps2_action_queue_view_t *queue;    /* action vt+64 / child-list vt+18 */
    const ps2_object_registry_t *game_world; /* actual game+404, for347BD0 */
    const int32_t *game_f9C4;                /* live gp-7640 +9C4 word (1000-work gate) */
    const float *world_step;                 /* owner player's world+AC time step */
    /* Owner player's vt+3C (player+1B30). The original passes player+BA0,
     * owner id, 0x2CE, target id, target player+BA0, 1, the target's x/y/z,
     * 1.0 and the stack word100; t3 is left uninitialized by the caller. */
    int (*player_vt3C)(ps2_object_player_t *self, int32_t number, int32_t object_id,
                       int32_t event, int32_t target_id, int32_t target_number,
                       int32_t a6, float x, float y, float z, float scale,
                       int32_t stack0);
    /* Owner vt+A8(target, x, y, 0.0); result ignored. */
    int (*owner_vtA8)(ps2_object_t *self, ps2_object_t *target, float x, float y, float z);
    /* Owner vt+2E4(target, 0.0, 0.0): status1/-1; *result receives the
     * original v0, of which only nonzero matters. */
    int (*owner_vt2E4)(ps2_object_t *self, ps2_object_t *target, float a, float b,
                       int32_t *result);
    /* The part of 26EAB0 for flag 0x800 (26E9C0, 271220), target and annexes:
     * the first blow puts the foundation on the map. NULL when none has it. */
    int (*start)(ps2_object_t *target);
} ps2_action_build_view_t;

/* Complete original kind0x65 virtuals of the unified action class.
 * 352DA0 (vt+30 update) returns the original0/1/3, or -1 diagnosed.
 * 353440 (vt+34) sets state2 and returns1. vt+38 is the existing
 * ps2_func_353470 (tail call to the base13BD40). 353480 (vt+3C) always
 * returns the original1, or -1 diagnosed. Action virtuals (vt+5C/+60/+64)
 * are the action's own borrowed methods; no class is installed. */
int ps2_func_352DA0(ps2_action_state_t *self, const ps2_action_build_view_t *view);
int ps2_func_353440(ps2_action_state_t *self, const ps2_action_queue_view_t *view);
int ps2_func_353480(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view);

#endif
