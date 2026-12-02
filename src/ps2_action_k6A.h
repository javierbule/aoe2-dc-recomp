#ifndef AOE2DC_PS2_ACTION_K6A_H
#define AOE2DC_PS2_ACTION_K6A_H

#include "ps2_action.h"

/* Borrowed services of the pooled kind0x6A (repair-style work on a target)
 * action bodies. Each slot is the actual original call target, never a
 * fallback; a NULL slot needed on a path is diagnosed at its call position.
 * Callbacks return status1 or -1 (diagnosed); original v0 goes to *result. */
typedef struct ps2_action_k6A_view {
    const ps2_action_queue_view_t *queue;    /* action vt+64 / child-list vt+18 */
    const ps2_object_registry_t *game_world; /* actual game+404, for347BD0 */
    const float *world_step;                 /* owner player's world+AC time step */
    /* Original global float at gp-71D8 (0x4E35E8); receives 2690D0-2.0. */
    float *distance_4E35E8;
    void *game;                              /* live gp-7640 game object */
    /* Game vt+44(message, number, value, a4, a5); result ignored. */
    int (*game_vt44)(void *game, int32_t message, int32_t number, int32_t value,
                     int32_t a4, int32_t a5);
    /* Owner vt+2E4(target, 0.0, 0.0); only a nonzero v0 matters. */
    int (*owner_vt2E4)(ps2_object_t *self, ps2_object_t *target, float a, float b,
                       int32_t *result);
    /* Target vt+98(amount) and vt+370(owner player, 1, amount) work bodies;
     * the original uses only the low byte of v0. */
    int (*target_vt98)(ps2_object_t *self, float amount, int32_t *result);
    int (*target_vt370)(ps2_object_t *self, ps2_object_player_t *player, int32_t mode,
                        float amount, int32_t *result);
    /* 360FA0: owner vt+1D4(&owner tile[2], &target tile[2], out[2], 2, 2, 1)
     * (out only read for v0==1) and target vt+17C(1, 0, x, y, z, f15=0.0),
     * whose result is ignored. */
    int (*owner_vt1D4)(ps2_object_t *self, const int32_t from[2], const int32_t to[2],
                       int32_t out[2], int32_t a4, int32_t a5, int32_t a6, int32_t *result);
    int (*target_vt17C)(ps2_object_t *self, int32_t a1, int32_t a2, float x, float y,
                        float z, float f15);
} ps2_action_k6A_view_t;

/* Complete original kind0x6A virtuals of the unified action class.
 * 360700 (vt+30) returns the original0/1/3, or -1 diagnosed. 360E20 (vt+34)
 * sets state2 and returns1. vt+38 is the existing ps2_func_360E50. 360EB0
 * (vt+3C) always returns1 (or -1). 360FA0 places x/y at a free tile next to
 * a class0x14/15/16/2/35 target (or copies another worker's work point);
 * it returns1 (no meaningful original value) or -1. No class is installed:
 * vt+5C/+60/+64 are the action's own borrowed methods. */
int ps2_func_360700(ps2_action_state_t *self, const ps2_action_k6A_view_t *view);
int ps2_func_360E20(ps2_action_state_t *self, const ps2_action_queue_view_t *view);
int ps2_func_360EB0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_k6A_view_t *view);
int ps2_func_360FA0(ps2_action_state_t *self, const ps2_action_k6A_view_t *view);

/* Borrowed services of the pooled kind0x6B (ownership capture) bodies. */
typedef struct ps2_action_k6B_view {
    const ps2_action_queue_view_t *queue;    /* vt+64, child-list vt+18, 138D10 */
    const float *world_step;                 /* owner player's world+AC time step */
    /* Owner vt+B8 (original a1 is a stale register, unused by the bodies)
     * and owner vt+58(new player); results ignored. */
    int (*owner_vtB8)(ps2_object_t *self);
    int (*owner_vt58)(ps2_object_t *self, ps2_object_player_t *player);
    /* 351C90 presentation services (results ignored by the original). The
     * panel getters are game vt+38/vt+3C; NULL is a genuine absence that
     * skips the flare/ping. 25D060 plays a sound key; 252D40 shows the
     * capture message for the player number. */
    const ps2_object_registry_t *game_world; /* game+404, for 186010 */
    void *game;                              /* live gp-7640 game object */
    void *(*game_panel_38)(void *game);
    void *(*game_panel_3C)(void *game);
    int (*flare_31A160)(void *panel, int16_t id, int32_t a2, int32_t a3, int32_t a4);
    int (*play_sound_25D060)(int32_t sound);
    int (*notify_3074B0)(void *panel, ps2_object_t *object, int32_t mode);
    int (*message_252D40)(void *game, int32_t a1, int32_t a2, int32_t player_number);
} ps2_action_k6B_view_t;

/* Complete original kind0x6B virtuals. 351530 (vt+30) returns the original
 * 0/1, or -1 diagnosed. 352000 (vt+34) clears nonempty children (138D10,
 * x/y/z=-1, vt+5C(NULL)), sets state6 and returns1. vt+38 is the existing
 * ps2_func_352080. 352110 (vt+3C) returns1. 351700 scans the owner's
 * 7x7 tiles and writes the capturing player (NULL for none); status1/-1.
 * 351C80 is the original wrapper 351C90(self, owner, player, 1). */
int ps2_func_351270(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_queue_view_t *queue);
int ps2_func_351310(ps2_action_state_t *self, int32_t state,
                    const ps2_action_queue_view_t *queue);
int ps2_func_351530(ps2_action_state_t *self, const ps2_action_k6B_view_t *view);
int ps2_func_351700(const ps2_action_state_t *self, ps2_object_player_t **player);
int ps2_func_351C80(ps2_action_state_t *self, ps2_object_player_t *player,
                    const ps2_action_k6B_view_t *view);
/* Original 351C90(action, object, new player, flag): ownership change of a
 * herdable (vt+B8, vt+58), presentation for the active player when flag!=0
 * (31A160, 25D060 key 0x4029, 3074B0, 252D40), sheep (master 0x252) sent to
 * the nearest town center/mill (1EC080 0x6D/0x44 state 2, vt+B0) and the
 * recursive capture of gaia sheep in state 2 on the visible (1378C0==0x0F)
 * 7x7 tiles around it with flag 0. AI-player bookkeeping 297390 is only
 * reachable with an AI exploration section and is diagnosed as unported. */
int ps2_func_351C90(ps2_action_state_t *self, ps2_object_t *object,
                    ps2_object_player_t *player, int32_t flag,
                    const ps2_action_k6B_view_t *view);
int ps2_func_352000(ps2_action_state_t *self, const ps2_action_queue_view_t *view);
int ps2_func_352110(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view);

#endif
