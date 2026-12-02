#ifndef AOE2DC_PS2_ACTION_K7A_H
#define AOE2DC_PS2_ACTION_K7A_H

#include "ps2_action.h"
#include "ps2_sound.h"

/* Borrowed services of the pooled kinds 0x78/0x79/0x7A/0x7B bodies that are
 * not yet ported as native virtuals. Each callback is the ACTUAL original
 * method at the named slot/address, never a substitute; a NULL callback is
 * diagnosed only when its original branch is reached. Callbacks return >=0
 * on completion or <0 for a diagnosed failure. */
typedef struct ps2_action_k7A_view {
    const ps2_action_queue_view_t *queue; /* action vt+64, children vt+18 */
    float step;                          /* actual owner's world+AC */
    void *game;                          /* actual gp-7640 game object */
    int32_t game_f9C4;                   /* actual game+9C4 */
    int32_t game_world_9DA0;             /* actual game+404 -> world+9DA0 */
    uint8_t *game_world_f32;             /* actual game+404 -> world+32 byte */
    int (*game_44)(void *game, int32_t a1, int32_t a2, int32_t a3,
                   int32_t a4, int32_t a5); /* game vt+44 */
    int (*game_1888B0)(void *game, int32_t player, int32_t value); /* 1888B0 */
    int (*player_204AF0)(ps2_object_player_t *player);            /* 204AF0 */
    const ps2_sound_view_t *sounds;      /* 25F6E0 and 25D060 playback view */
    int (*object_94)(ps2_object_t *self, int32_t a1, int32_t a2,
                     float amount);       /* object vt+94 */
    int (*object_A0)(ps2_object_t *self, int32_t *result); /* vt+A0, full word */
    int (*object_150)(ps2_object_t *self, int32_t master_id,
                      int32_t *result);   /* object vt+150, low byte used */
    int (*object_2E4)(ps2_object_t *self, ps2_object_t *target, float a, float b,
                      int32_t *result);   /* object vt+2E4, full word used */
    int (*object_330)(ps2_object_t *self, ps2_object_t *target,
                      ps2_object_t *a2);  /* object vt+330 */
    int (*object_360)(ps2_object_t *self); /* object vt+360 */
    int (*player_60)(ps2_object_player_t *self, int32_t object_id,
                     int32_t resource, int32_t amount); /* player vt+60 */
    /* ps2_func_1962D0 / ps2_func_270A20 bound with their own native views. */
    int (*attack_1962D0)(ps2_object_t *self);
    int (*terrain_270A20)(ps2_object_t *self, int32_t terrain);
    int (*action_362DF0)(ps2_action_state_t *self, int32_t a1); /* kind0x95 */
} ps2_action_k7A_view_t;

/* Original 2784D0 resource -> object+100 slot (0->4,3->3,0x38->2,1->1,2->0,
 * else -1) and its inverse 278530 (4->0,3->3,2->0x38,1->1,0->2, else -1).
 * The object argument is unused by both originals. */
int ps2_func_2784D0(const ps2_object_t *self, int32_t resource);
int ps2_func_278530(const ps2_object_t *self, int32_t slot);

/* Kind0x78 vt+30 366510: f0C 2/6/7 countdown. Always 0 (or diagnosed -1). */
int ps2_func_366510(ps2_action_state_t *self, const ps2_action_k7A_view_t *view);
/* Kind0x79 vt+30 357330: f0C 0x64..0x67 timer/terrain cycle. 1 in state1,
 * else 0 (or diagnosed -1). */
int ps2_func_357330(ps2_action_state_t *self, const ps2_action_k7A_view_t *view);
/* Kind0x7A vt+30 357EE0: releases dead/stale/attached target and dead
 * secondary, then runs the f0C machine (3 notify, 4/0xB/0xF child moves,
 * 6 approach, 7 take, 8 deposit, 0xD finish). Returns 0/1/3 or -1. */
int ps2_func_357EE0(ps2_action_state_t *self, const ps2_action_k7A_view_t *view);
/* Kind0x7A vt+34: vt+64(2), returns1 (or diagnosed -1). vt+38 is the
 * existing ps2_func_3590E0 (ps2_action.h). */
int ps2_func_3590B0(ps2_action_state_t *self, const ps2_action_queue_view_t *view);
/* Kind0x7A vt+3C retarget 3592E0: always1 unless diagnosed -1. */
int ps2_func_3592E0(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_k7A_view_t *view);
/* 347C30: kind0x95 -> 362DF0 (view), kind0x7A -> 359540, else nothing. */
int ps2_func_347C30(ps2_action_state_t *self, int32_t a1, const ps2_action_k7A_view_t *view);
/* 359540: drops the owner's carried resource (vt+90(-1,0)) unless it still
 * matches the current target. Returns1 or diagnosed -1. */
int ps2_func_359540(ps2_action_state_t *self, int32_t a1);
/* Kind0x7B vt+30 35CC10 and vt+34 35CDE0. Return 0/1/3 or -1. */
int ps2_func_35CC10(ps2_action_state_t *self, const ps2_action_k7A_view_t *view);
int ps2_func_35CDE0(ps2_action_state_t *self, const ps2_action_queue_view_t *view);

#endif
