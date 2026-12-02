#ifndef AOE2DC_PS2_ACTION_MOVE_H
#define AOE2DC_PS2_ACTION_MOVE_H

#include "ps2_action.h"

/* Pooled-action vt+30 (346050) update dispatch and the kind1/0D/15 bodies.
 * All 32 active kinds are now ported and routed directly to their per-kind
 * bodies using the borrowed sub-views below; no pooled class is installed. */

typedef struct ps2_action_update_view ps2_action_update_view_t;

struct ps2_action_update_view {
    const ps2_action_queue_view_t *queue; /* forwarded to action virtuals/13BE90/k4 */
    /* Actual owner virtuals absent from ps2_object_vtable_t. Status1/-1;
     * the original v0 is written to *result. */
    int (*owner_path_2F4)(ps2_object_t *owner, int32_t target_id, float x, float y,
                          float z, float range, int32_t a2, int32_t a3, int32_t t0,
                          int32_t *result);         /* owner vt+2F4 */
    int (*owner_path_288)(ps2_object_t *owner, int32_t *result); /* owner vt+288 */
    int (*owner_vt94)(ps2_object_t *owner, int32_t a1, int32_t a2,
                      float amount);                 /* owner vt+94, result unused */
    /* Borrowed actual world+AC time step of the owner's player world. */
    const float *world_step;
    /* Borrowed sub-views of the remaining ported per-kind vt+30 bodies. */
    const struct ps2_action_k3_view *k3;
    const struct ps2_action_gather_view *gather;
    const struct ps2_action_missile_view *missile;
    const struct ps2_action_attack_view *attack;
    const struct ps2_action_make_view *make;
    const struct ps2_action_build_view *build;
    const struct ps2_action_k67_view *k67;
    const struct ps2_action_k6A_view *k6A;
    const struct ps2_action_k6B_view *k6B;
    const struct ps2_action_k6E_view *k6E;
    const struct ps2_action_k7A_view *k7A;
    const struct ps2_action_k7C_view *k7C;
    const struct ps2_action_k87_view *k87;
};

/* Original346050: kinds2/6/7/0A/0B/14 and unlisted kinds return0; kind1,
 * 0D and15 run the native bodies below; other listed kinds call the view's
 * borrowed body (missing -> diagnosed -1). Returns the body's result. */
int ps2_func_346050(ps2_action_state_t *self, const ps2_action_update_view_t *view);
/* Original kind1 movement update 34FDC0. Retires dead/stale targets (vt+5C,
 * returning5 for f3C==1, else notifying vt+168 0x1FB and returning4) and
 * stale secondaries (vt+60), then by state f0C: 0D->3 and 1->1 (vt+168
 * 0x1F9/0x1FA unless f3C), 3 requests a path via owner vt+2F4 (state4 or
 * 0D through vt+64), 4 checks arrival/vt+288; other states return0. */
int ps2_func_34FDC0(ps2_action_state_t *self, const ps2_action_update_view_t *view);
/* Original kind15 update 34E4E0: state1 returns1; state6 either produces
 * (player vt+7C for command f30!=0, else owner vt+94) and decreases f2C by
 * the carried-amount gain, or calls owner vt+80 when nothing is carried;
 * returns0 otherwise. f2C/f64 are the action's float words. */
int ps2_func_34E4E0(ps2_action_state_t *self, const ps2_action_update_view_t *view);

#endif
