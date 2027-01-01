#ifndef AOE2DC_PS2_ACTION_GATHER_H
#define AOE2DC_PS2_ACTION_GATHER_H

#include "ps2_action.h"
#include "ps2_sound.h"

/* Borrowed services of the pooled kind5 (gather) bodies that are not yet
 * ported as native virtuals. Each callback is the ACTUAL original method at
 * the named slot, never a substitute; NULL is diagnosed when reached.
 * Callbacks return >=0 on completion or <0 for a diagnosed failure. */
typedef struct ps2_action_gather_view {
    const ps2_action_queue_view_t *queue; /* action vt+64, children vt+18 */
    float step;                          /* actual owner's world+AC */
    int32_t game_f9C4;                   /* actual gp-7640 game+9C4 */
    int32_t built_only; /* 34C2F0 as in the original; 0 for the older rules */
    void *game;                          /* actual gp-7640 game object */
    int (*game_44)(void *game, int32_t a1, int32_t a2, int32_t a3,
                   int32_t a4, int32_t a5); /* game vt+44 */
    const ps2_sound_view_t *sounds;      /* 25F6E0 global sound view */
    /* 1EC080: nearest object in a player list with master id a or b. */
    int (*find_1EC080)(const ps2_object_list_t *list, int32_t id_a, int32_t id_b,
                       uint8_t filter_state, int32_t state, ps2_object_t *reference,
                       float x, float y, ps2_object_t **result);
    int (*object_94)(ps2_object_t *self, int32_t a1, int32_t a2,
                     float amount);       /* object vt+94 */
    int (*object_150)(ps2_object_t *self, int32_t master_id,
                      int32_t *result);   /* object vt+150, low byte used */
    int (*object_2E4)(ps2_object_t *self, ps2_object_t *target, float a, float b,
                      int32_t *result);   /* object vt+2E4, full word used */
    int (*player_60)(ps2_object_player_t *self, int32_t object_id,
                     int32_t resource, int32_t amount); /* player vt+60 */
    /* Order head returned by object vt+164: vt+168 through the head's +04
     * vtable, vt+4C through its +00 state's own vtable. Full-word results. */
    int (*head_168)(ps2_behavior_slot_t *head, int32_t value, int32_t *result);
    int (*state_4C)(ps2_behavior_state_t *state, int32_t a1, int32_t a2, int32_t a3,
                    int32_t a4, int32_t *result);
} ps2_action_gather_view_t;

/* Pooled kind5 vt+30 update 34CA90: releases dead/stale target and
 * secondary, then runs the f0C state machine (3 search/notify, 4 move,
 * 6 approach, 7 work/transfer, 8 return/deposit, 0xB/0xF/0xF2 child moves,
 * 0xD notify). Returns the original 0/1/3 or diagnosed -1, preserving
 * every preceding mutation. f2C is the float timer, held as raw bits. */
int ps2_func_34CA90(ps2_action_state_t *self, const ps2_action_gather_view_t *view);
/* Kind5 vt+34: vt+64(2), returns1 (or diagnosed -1). */
int ps2_func_34DDD0(ps2_action_state_t *self, const ps2_action_queue_view_t *view);
/* Kind5 vt+3C retarget 34DF70: always1 unless diagnosed -1. Type80
 * redirects only the rule master lookup, never the stored target. */
int ps2_func_34DF70(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view);
/* Kind5 vt+38 is ps2_func_34DE00 (ps2_action.h). */

#endif
int ps2_action_gather_graphic(const ps2_action_state_t *action, int walking,
                             const struct ps2_graphic **out);

