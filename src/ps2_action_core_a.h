#ifndef AOE2DC_PS2_ACTION_CORE_A_H
#define AOE2DC_PS2_ACTION_CORE_A_H

#include "ps2_action_dispatch.h"

/* Borrowed services of the pooled begin (vt+24), set_state (vt+64) and
 * cleanup (vt+68) bodies of kinds 0x3, 0x4, 0x5, 0x8 and 0x9. Every slot is
 * the actual original call target, never a fallback; a NULL slot needed on a
 * path is diagnosed (-1) at its original call position, preserving earlier
 * mutations. Existing sub-views on ps2_action_dispatch_view_t (queue, k3,
 * gather, missile, attack) supply the shared per-kind services. */
typedef struct ps2_action_core_a_view {
    void *game;                            /* live gp-7640 game object */
    const int32_t *game_f9C4;              /* live game+9C4 word */
    /* Game vt+48(game, message, player number): kind3 0xBF9/0xBFA notice. */
    int (*game_vt48)(void *game, int32_t message, int32_t number);
    /* Kind3: target vt+E0() (low byte used), target vt+17C(mode, 0, x, y, z, 0.0)
     * and 34B350(self, &x, &y) entry-point search (0/1/2 in *result). */
    int (*object_vtE0)(ps2_object_t *self, int32_t *result);
    int (*target_vt17C)(ps2_object_t *self, int32_t a1, int32_t a2, float x, float y,
                        float z, float f15);
    int (*func_34B350)(ps2_action_state_t *self, float *x, float *y, int32_t *result);
    /* Kind5: 3478D0(self) walking graphic and 347A10(self) standing graphic;
     * owner vt+158() (low byte), owner vt+150(master id) (low byte) and
     * target vt+58(player) ownership capture (built farm class 0x31). */
    int (*func_3478D0)(ps2_action_state_t *self, const struct ps2_graphic **graphic);
    int (*func_347A10)(ps2_action_state_t *self, const struct ps2_graphic **graphic);
    int (*owner_vt158)(ps2_object_t *self, int32_t *result);
    int (*owner_vt150)(ps2_object_t *self, int32_t master_id, int32_t *result);
    int (*target_vt58)(ps2_object_t *self, ps2_object_player_t *player);
    /* Kind8: 34E890(self, &x, &y, &z) target/spread aim point, half-sine[2048]
     * table for 33D530/33D560, target vt+10C() speed and target vt+110() angle. */
    int (*func_34E890)(ps2_action_state_t *self, float *x, float *y, float *z);
    const float *half_sine;
    int (*target_vt10C)(ps2_object_t *self, float *result);
    int (*target_vt110)(ps2_object_t *self, float *result);
} ps2_action_core_a_view_t;

/* Complete original bodies with the dispatcher view-table signatures.
 * Native status is 1, or -1 for a diagnosed error after any preceding
 * original mutations. */
int ps2_func_34A680(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 3 vt+24 */
int ps2_func_34A780(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 3 vt+64 */
int ps2_func_34A630(ps2_action_state_t *, const ps2_action_dispatch_view_t *);          /* 3 vt+68 */
int ps2_func_34B7D0(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 4 vt+24 */
int ps2_func_34B830(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 4 vt+64 */
int ps2_func_34BFA0(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 5 vt+24 */
int ps2_func_34C180(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 5 vt+64 */
int ps2_func_34E7F0(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 8 vt+24 */
int ps2_func_34EB20(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 8 vt+64 */
int ps2_func_34E7B0(ps2_action_state_t *, const ps2_action_dispatch_view_t *);          /* 8 vt+68 */
int ps2_func_348300(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 9 vt+24 */
int ps2_func_3484E0(ps2_action_state_t *, int32_t, const ps2_action_dispatch_view_t *); /* 9 vt+64 */
int ps2_func_348190(ps2_action_state_t *, const ps2_action_dispatch_view_t *);          /* 9 vt+68 */

#endif
