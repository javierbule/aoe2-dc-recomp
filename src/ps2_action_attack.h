#ifndef AOE2DC_PS2_ACTION_ATTACK_H
#define AOE2DC_PS2_ACTION_ATTACK_H

#include "ps2_action.h"
#include "ps2_behavior.h"
#include "ps2_group.h"
#include "ps2_technology.h"

typedef struct ps2_action_attack_view ps2_action_attack_view_t;

/* Borrowed actual services of the kind9 attack bodies. Every callback is the
 * live original virtual/body named below, never a fallback; a missing one
 * is diagnosed (-1) only when its call position is reached. Callbacks return
 * native status 1/-1 and write the original return value to *result. */
struct ps2_action_attack_view {
    const ps2_action_queue_view_t *queue; /* action vt+5C/60/64 and child list vt+18 */
    float step;                            /* actual owner's world+AC */
    /* Live combat master fields (fFC/f100/f104) of the given master. */
    const ps2_technology_combat_attributes_t *(*combat_master)(const ps2_object_master_t *);
    int (*group_fEC)(const ps2_group_t *, uint32_t *result);         /* group+EC word */
    int (*relation_100)(ps2_object_t *target, ps2_object_player_t *player,
                        int32_t *result);                            /* object vt+100 */
    int (*query_A0)(ps2_object_t *self, int32_t *result);            /* object vt+A0 */
    int (*query_124)(ps2_object_t *self, float *result);             /* object vt+124 */
    int (*attack_330)(ps2_object_t *self, ps2_object_t *target,
                      ps2_object_t *source, int32_t *result);         /* object vt+330 */
    int (*attack_334)(ps2_object_t *self, ps2_object_t *source,
                      float x, float y, float z, int32_t *result);   /* object vt+334 */
    int (*sprites_30)(struct ps2_sprite_list *, const struct ps2_graphic *,
                      int32_t *result);                              /* sprite list vt+30 */
    int (*sprites_2C)(struct ps2_sprite_list *, const struct ps2_graphic *,
                      int32_t frame, int32_t *result);               /* sprite list vt+2C */
    int (*behavior_D0)(ps2_behavior_state_t *, int32_t id,
                       int32_t *result);                             /* behavior vt+D0 */
    /* Original kind9 helper3499D0(action, &word); the word starts at -1. */
    int (*func_3499D0)(ps2_action_state_t *, int32_t *word,
                       const ps2_action_attack_view_t *, int32_t *result);
    int32_t start_by_result; /* 348398 as in the original; 0 for the older rules */
};

/* Complete kind9 (attack) pooled-action bodies. 348930 is vt+30 (update):
 * it returns the original0..5, 3484B0 is vt+34 (set state1, returns1) and
 * 349800 is vt+3C (accept a new target: 0/1). Action vt+5C/60/64 are the
 * actual borrowed methods; f2C holds the float timer bits. Earlier mutations
 * survive a later diagnosed -1. 1962D0 copies combat master+100 into the
 * owner's fFC word; 34A340 issues owner vt+330/334 and clears f84. */
int ps2_func_348930(ps2_action_state_t *self, const ps2_action_attack_view_t *view);
int ps2_func_3484B0(ps2_action_state_t *self, const ps2_action_attack_view_t *view);
int ps2_func_349800(ps2_action_state_t *self, ps2_object_t *target, float x, float y, float z,
                    const ps2_action_attack_view_t *view);
int ps2_func_34A340(ps2_action_state_t *self, const ps2_action_attack_view_t *view);
int ps2_func_1962D0(ps2_object_t *self, const ps2_action_attack_view_t *view);

#endif
