#ifndef AOE2DC_PS2_ACTION_K7C_H
#define AOE2DC_PS2_ACTION_K7C_H

#include "ps2_action.h"
#include "ps2_behavior.h"

/* Borrowed services of the pooled kind0x7C/0x7D (transform after work) and
 * kind0x83/0x84 bodies. Each slot is the actual original call target, never
 * a fallback; a NULL slot needed on a path is diagnosed (-1) at its original
 * call position, after any earlier mutations. Owner vt+4C/68/164/168 are the
 * live ps2_object_vtable_t methods. */
typedef struct ps2_action_k7C_view {
    /* action vt+5C/60/64, child-list vt+18 and the graphics of owner vt+4C */
    const ps2_action_queue_view_t *queue;
    const int32_t *game_f9C4;              /* live game+9C4 word (1000-work gate) */
    const float *world_step;               /* owner player's world+AC time step */
    void *game;                            /* live gp-7640 game object */
    /* Game vt+44(message, player number word, value, a4, a5). */
    int (*game_vt44)(void *game, int32_t message, int32_t number, int32_t value,
                     int32_t a4, int32_t a5);
    int (*object_vt7C)(ps2_object_t *self);                 /* target vt+7C */
    int (*object_vt124)(ps2_object_t *self, float *result);  /* owner vt+124 */
    /* Behavior-state vt+1C of the owner vt+164 slot's state (a1..t2, f12..f15). */
    int (*behavior_1C)(ps2_behavior_state_t *state, int32_t a1, int32_t a2, int32_t a3,
                       int32_t t0, int32_t t1, int32_t t2, float f12, float f13, float f14,
                       float f15);
} ps2_action_k7C_view_t;

/* Complete original kind0x7C virtuals. 35FE20 (vt+30): states0D/1 return1;
 * state6 adds 1000 (game+9C4) or master+D4*world+AC to the f2C work and, at
 * owner master+13E, sets state1 and, for a non-NULL player master[+1A2],
 * stores f58=2 and calls owner vt+68 with it (returns1); other states0.
 * 35FF60 (vt+34) sets state1 and returns1. */
int ps2_func_35FE20(ps2_action_state_t *self, const ps2_action_k7C_view_t *view);
int ps2_func_35FF60(ps2_action_state_t *self, const ps2_action_queue_view_t *queue);
/* 35FD50 begins the packing (state6). 35FD80 is its vt+64: the owner folds
 * and loses its parts. 35FB70, vt+68, tells the end to the owner (0x1FA of
 * 0x277) and, when it was interrupted, stands it up again. */
int ps2_func_35FD50(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_queue_view_t *queue);
int ps2_func_35FD80(ps2_action_state_t *self, int32_t state, const ps2_action_k7C_view_t *view);
int ps2_func_35FB70(ps2_action_state_t *self, const ps2_action_k7C_view_t *view);
/* The same three of kind0x7D: 365000 (state0B), 365030, that walks to the
 * place and changes the owner's master, and 364EF0, that gives it back. */
int ps2_func_365000(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_queue_view_t *queue);
int ps2_func_365030(ps2_action_state_t *self, int32_t state, const ps2_action_k7C_view_t *view);
int ps2_func_364EF0(ps2_action_state_t *self, const ps2_action_k7C_view_t *view);
/* Complete original kind0x7D virtuals. 365210 (vt+30) retires a stale or
 * dying (state>=3) target, then state0B follows the child list (2690D0 /
 * 269190 against f44), and state6 accumulates work like0x7C; on completion
 * calls owner vt+4C(master standing graphic), creates the master+178 parts at
 * +180/+190 offsets into owner+134 (each linked back through f130 with the
 * owner's hitpoints), sets f58=2 and state1, and notifies the owner's
 * behavior state vt+1C(0x2BC) about a target. 365650 (vt+34) sets state1. */
int ps2_func_365210(ps2_action_state_t *self, const ps2_action_k7C_view_t *view);
int ps2_func_365650(ps2_action_state_t *self, const ps2_action_queue_view_t *queue);
/* Complete original kind0x83 virtuals: 35F600 (vt+30) returns0, 35F700
 * (vt+34) sets state2 and returns1, 35F8B0 (vt+3C) re-targets (own-player
 * master fD8 -> secondary state8, other -> target state4, NULL -> point
 * state0B; an unchanged target in state4/6/7 is kept) and returns1.
 * vt+38 is the existing ps2_func_35F730. */
int ps2_func_35F600(ps2_action_state_t *self, const ps2_action_k7C_view_t *view);
int ps2_func_35F700(ps2_action_state_t *self, const ps2_action_queue_view_t *queue);
int ps2_func_35F8B0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *queue);
/* Complete original kind0x84 virtuals. 35E7C0 (vt+30) retires missing or
 * dead (state>=7) targets/secondaries; state0D notifies owner vt+168
 * (0x1F9/0x267), sets state2 and returns3; state4 waits on a unit-class0x2A
 * target (negative f2C counts up by world+AC) and follows the child list;
 * state6 calls target vt+7C, clears the target, posts game vt+44(0x8C) and
 * changes the owner master for target masters0x11D..0x12A (returns1).
 * 35ECE0 (vt+34) sets state2; 35EDA0 (vt+3C) is the 35ED10 body. */
struct ps2_action_dispatch_view;
/* Its vt+24 (state4), vt+64 (state4 walks to the relic) and vt+68. */
int ps2_func_35E680(ps2_action_state_t *self, int32_t mode,
                    const struct ps2_action_dispatch_view *view);
int ps2_func_35E6A0(ps2_action_state_t *self, int32_t state,
                    const struct ps2_action_dispatch_view *view);
/* 0x88, the relic to a monastery (master0x68): 35D090 and 35D010 are the
 * bodies of 35E680 and 35E600. */
int ps2_func_35D0B0(ps2_action_state_t *self, int32_t state,
                    const struct ps2_action_dispatch_view *view);
int ps2_func_35E600(ps2_action_state_t *self, const struct ps2_action_dispatch_view *view);
int ps2_func_35E7C0(ps2_action_state_t *self, const ps2_action_k7C_view_t *view);
int ps2_func_35ECE0(ps2_action_state_t *self, const ps2_action_queue_view_t *queue);
int ps2_func_35EDA0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *queue);

#endif
