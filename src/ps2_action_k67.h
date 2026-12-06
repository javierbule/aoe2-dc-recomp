#ifndef AOE2DC_PS2_ACTION_K67_H
#define AOE2DC_PS2_ACTION_K67_H

#include "ps2_action.h"
#include "ps2_behavior.h"

/* Borrowed services of the pooled kind0x67 (research), kind0x68 (convert)
 * and kind0x69 (heal) action bodies. Each slot is the actual original call
 * target, never a fallback; a NULL slot needed on a path is diagnosed at its
 * original call position. Callbacks return the original value (>=0) or -1
 * for a diagnosed native error. Existing object/player vtable slots used:
 * object vt+90/+164/+168, player vt+24/+7C. */
typedef struct ps2_action_k67_view {
    const ps2_action_queue_view_t *queue;  /* action vt+64 / child-list vt+18 */
    void *game;                            /* live gp-7640 game object */
    const int32_t *game_f9C4;              /* live game+9C4 word (1000-work gate) */
    const float *world_step;               /* owner player's world+AC time step */
    /* Game vt+44(message, number, value, a4, a5). */
    int (*game_vt44)(void *game, int32_t message, int32_t number, int32_t value,
                     int32_t a4, int32_t a5);
    int (*func_332DA0)(ps2_object_registry_t *world); /* cached world+9D4C selector */
    /* 2D3790(player+1B34, tech, work): original low byte, nonzero = still
     * researching. 2D4110(player+1B34, tech, 1): cancel. Bound with the
     * actual player+1B34 technology state of the given player. */
    int (*func_2D3790)(ps2_object_player_t *player, int16_t tech, float work);
    int (*func_2D4110)(ps2_object_player_t *player, int16_t tech, int32_t mode);
    /* Player vt+174(tech, building id, action+48) and
     * vt+170(tech, building id, -1, action+48). */
    int (*player_vt174)(ps2_object_player_t *self, int32_t tech, int32_t object,
                        int32_t value);
    int (*player_vt170)(ps2_object_player_t *self, int32_t tech, int32_t object,
                        int32_t a3, int32_t value);
    /* Object vt+2E4(target, 0.0, 0.0): status1/-1; *result receives v0. */
    int (*owner_vt2E4)(ps2_object_t *self, ps2_object_t *target, float a, float b,
                       int32_t *result);
    /* 14BDC0(slot state, player+B94, tile x, tile y): original low byte. */
    int (*func_14BDC0)(ps2_behavior_state_t *state, struct ps2_visibility *visibility,
                       int32_t x, int32_t y);
    int32_t (*func_1AAB30)(void);          /* shared original RNG */
    /* Live (game+1468)+1064 word and its 3074B0(manager, owner, 1) body. */
    void *const *game_1468_1064;
    int (*func_3074B0)(void *manager, ps2_object_t *owner, int32_t mode);
    /* Player vt+A4(0x70, 0, x, y, z) and vt+78(id, 0.0). */
    int (*player_vtA4)(ps2_object_player_t *self, int32_t id, int32_t a2,
                       float x, float y, float z);
    int (*player_vt78)(ps2_object_player_t *self, int32_t id, float value);
    /* Object vt+58(new player) owner change, vt+214 flag release and
     * vt+98(amount) heal step (original low byte 0/1/2...). */
    int (*object_vt58)(ps2_object_t *self, ps2_object_player_t *player);
    int (*object_vt214)(ps2_object_t *self);
    int (*object_vt98)(ps2_object_t *self, float amount);
    int (*func_2D3EA0)(ps2_object_player_t *player, int16_t tech, int32_t charge,
                        int16_t *failure, int16_t building);
    const uint8_t *world_f31; /* actual application world+31 lifecycle gate */
} ps2_action_k67_view_t;

/* Complete original kind0x67 virtuals. 363670 (vt+64) only stores low8 state.
 * 363680 (vt+30) returns1 in state1,
 * 0 outside state6; state6 feeds 2D3790 the work (1000 with game+9C4, else
 * master+D4*world+AC scaled 0.75/0.5 by 332DA0 results3/4 when player+00)
 * and on completion notifies game/player/owner and sets state1 (returns1).
 * 363810 (vt+34) is the cancel body (always1). -1 = diagnosed error. */
int ps2_func_363460(ps2_action_state_t *self, const ps2_action_k67_view_t *view);
int ps2_func_363590(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_k67_view_t *view);
int ps2_func_363670(ps2_action_state_t *self, int32_t state);
int ps2_func_363680(ps2_action_state_t *self, const ps2_action_k67_view_t *view);
int ps2_func_363810(ps2_action_state_t *self, const ps2_action_k67_view_t *view);

/* Complete original kind0x68 virtuals. 3558E0 (vt+30) returns 0/1/3/4;
 * 356380 is its tracking helper (0/1/3/4/5, result ignored by 3558E0) and
 * void 356680 (native 0) releases the +7C flag through target vt+214. 3562B0 (vt+3C)
 * returns0 for NULL, else1. The x/y/z arguments are unused originally. */
int ps2_func_3558E0(ps2_action_state_t *self, const ps2_action_k67_view_t *view);
int ps2_func_356380(ps2_action_state_t *self, const ps2_action_k67_view_t *view);
int ps2_func_356680(ps2_action_state_t *self, const ps2_action_k67_view_t *view);
int ps2_func_3562B0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view);

/* Complete original kind0x69 virtuals: 359AB0 (vt+30) returns 0/1/3/4 and
 * 35A080 (vt+3C) returns0 for NULL, else1. */
int ps2_func_359AB0(ps2_action_state_t *self, const ps2_action_k67_view_t *view);
int ps2_func_35A080(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view);

#endif
