#ifndef AOE2DC_PS2_ACTION_K6E_H
#define AOE2DC_PS2_ACTION_K6E_H

#include "ps2_action.h"
#include "ps2_sound.h"

/* Borrowed services of the pooled kinds 0x6C/0x6E/0x6F bodies that are not
 * yet ported as native virtuals. Each callback is the ACTUAL original method
 * at the named slot, never a substitute; NULL is diagnosed when reached.
 * Callbacks return >=0 on completion or <0 for a diagnosed failure. */
typedef struct ps2_action_k6E_view {
    const ps2_action_queue_view_t *queue; /* action vt+64, children vt+18 */
    float step;                          /* actual owner's world+AC */
    int32_t game_f9C4;                   /* actual gp-7640 game+9C4 */
    const ps2_sound_view_t *sounds;      /* 25F6E0 global sound view */
    /* 1EC080: nearest object in a player list with master id a or b. */
    int (*find_1EC080)(const ps2_object_list_t *list, int32_t id_a, int32_t id_b,
                       uint8_t filter_state, int32_t state, ps2_object_t *reference,
                       float x, float y, ps2_object_t **result);
    int (*object_94)(ps2_object_t *self, int32_t a1, int32_t a2,
                     float amount);       /* object vt+94 */
    int (*object_2E4)(ps2_object_t *self, ps2_object_t *target, float a, float b,
                      int32_t *result);   /* object vt+2E4, full word used */
    int (*object_138)(ps2_object_t *self, float *result); /* object vt+138, FPR result */
    int (*player_60)(ps2_object_player_t *self, int32_t object_id,
                     int32_t resource, int32_t amount); /* player vt+60 */
    /* Order head returned by object vt+164: vt+168 through the head's +04
     * vtable, vt+4C through its +00 state's own vtable. Full-word results. */
    int (*head_168)(ps2_behavior_slot_t *head, int32_t value, int32_t *result);
    int (*state_4C)(ps2_behavior_state_t *state, int32_t a1, int32_t a2, int32_t a3,
                    int32_t a4, int32_t *result);
} ps2_action_k6E_view_t;

/* Pooled kind0x6C vt+30 356ED0: state1 returns1; state6 runs 356F80 then
 * vt+64(0xA); state0xA subtracts the step from the f2C float timer and
 * selects state6 once it is <=0. Others return0. Only queue/step are used.
 * Returns 0/1 or diagnosed -1, preserving every preceding mutation. */
int ps2_func_356ED0(ps2_action_state_t *self, const ps2_action_k6E_view_t *view);
/* 356F80: scans the map tiles around the owner (owner position -/+1 plus its
 * master size, signed16 bounds clamped to the map) and, for each foreign
 * player's object whose per-player byte action+64[player+BA0] is still0,
 * sets the byte and creates that player's master 0xA2 (master+A0 vt+34) at
 * the object's position. Returns1 or diagnosed -1 (earlier flags/creations
 * are kept). The created object is not inspected, as in the original. */
int ps2_func_356F80(ps2_action_state_t *self);

int ps2_func_35A400(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_k6E_view_t *view);
int ps2_func_35A580(ps2_action_state_t *self, int32_t state,
                    const ps2_action_k6E_view_t *view);

/* Pooled kind0x6E vt+30 35B0E0: releases dead/stale target and secondary,
 * then runs the f0C state machine (3 search/notify, 4 approach, 6 arrive,
 * 7 work/transfer, 8 return/deposit, 0xA follow, 0xB/0xF/0xC child moves,
 * 0xD notify). Returns the original 0/1/3 or diagnosed -1. */
int ps2_func_35B0E0(ps2_action_state_t *self, const ps2_action_k6E_view_t *view);
/* Kind0x6E vt+34: vt+64(player+00 ? 1 : 2), returns1 (or diagnosed -1). */
int ps2_func_35C3A0(ps2_action_state_t *self, const ps2_action_queue_view_t *view);
/* Kind0x6E vt+3C retarget 35C580: always1 unless diagnosed -1. No type80
 * redirect. Kind0x6E vt+38 is ps2_func_35C410 (ps2_action.h). */
int ps2_func_35C580(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view);

/* Pooled kind0x6F vt+30 364490: releases dead/stale target and secondary;
 * a target of the owner's own player number stops (notify 0x1FB when f3C is
 * 0, returns4). Otherwise runs states 0xD/1/2/0x65/8/6/4/0xB. Uses queue,
 * step and object_2E4 only. Returns 0/1/3/4 or diagnosed -1. */
int ps2_func_364490(ps2_action_state_t *self, const ps2_action_k6E_view_t *view);
/* Kind0x6F vt+24 363C00: state 4 with a target, 8 with a home, else 2; 3 for
 * mode 0. vt+64 363C90: 4 goes to the target, 6 arrives, 0x64 takes the goods,
 * 8 brings them home (271A30 says what they are worth), 0x65 sells them to
 * resources 3 and 0x65. vt+68 363B60 drops the goods. */
int ps2_func_363C00(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_k6E_view_t *view);
int ps2_func_363C90(ps2_action_state_t *self, int32_t state,
                    const ps2_action_k6E_view_t *view);
int ps2_func_363B60(ps2_action_state_t *self);
/* Building vt+21C 271A30: gold for goods brought from x, y. */
float ps2_func_271A30(const ps2_object_t *self, float x, float y, float rate, float speed);
/* Kind0x6F vt+34: vt+64(2), returns1 (or diagnosed -1). */
int ps2_func_364B30(ps2_action_state_t *self, const ps2_action_queue_view_t *view);
/* Kind0x6F vt+3C retarget 364C40: always1 unless diagnosed -1. Kind0x6F
 * vt+38 is ps2_func_364B60 (ps2_action.h). */
int ps2_func_364C40(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view);

#endif
