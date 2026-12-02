#ifndef AOE2DC_PS2_ACTION_MAKE_H
#define AOE2DC_PS2_ACTION_MAKE_H

#include "ps2_action.h"
#include "ps2_scenario.h"

/* Borrowed services of the pooled kind0xC (unload/disembark at a point) and
 * kind0x66 (train/make object) action bodies. Each slot is the actual
 * original call target, never a fallback; a NULL slot needed on a path is
 * diagnosed at its original call position. Callbacks return the original
 * value (>=0) or -1 for a diagnosed native error. */
typedef struct ps2_action_make_view {
    const ps2_action_queue_view_t *queue;  /* action vt+64 / child-list vt+18 */
    /* 269E50 (owner's region at tile x/y, 0..255), bound with the owner's
     * actual ps2_object_region_view_t. */
    int (*func_269E50)(ps2_object_t *owner, int32_t x, int32_t y);
    /* 26A0C0(owner, region byte, range): original 0/1 region-range test. */
    int (*func_26A0C0)(ps2_object_t *owner, int32_t region, float range);
    /* 2697C0 member placement (ps2_func_2697C0 with its placement view);
     * the original uses only the returned low byte. */
    int (*func_2697C0)(ps2_object_t *owner, int32_t region);
    /* 1CF350 terrain query on the owner's world+3C map (ps2_func_1CF350). */
    int (*func_1CF350)(const ps2_scn_map_t *map, int32_t x, int32_t y);

    void *game;                            /* live gp-7640 game object */
    const int32_t *game_f9C4;              /* live game+9C4 word (1000-work gate) */
    const float *world_step;               /* owner player's world+AC time step */
    /* Game vt+44(message, player number, value, a4, a5). */
    int (*game_vt44)(void *game, int32_t message, int32_t number, int32_t value,
                     int32_t a4, int32_t a5);
    int (*func_332DA0)(ps2_object_registry_t *world); /* cached world+9D4C selector */
    int32_t (*func_1AAB30)(void);                      /* shared original RNG */
    /* 271B40 exit search with the produced master's spawn view. */
    int (*func_271B40)(ps2_object_t *owner, const ps2_object_master_t *master,
                       float *x, float *y);
    int (*func_207AB0)(ps2_object_player_t *player, int32_t id, int32_t amount);
    int (*func_2E6C60)(const ps2_object_player_t *player, int32_t id, float *out);
    int (*func_2E04D0)(ps2_object_player_t *player, int16_t id);
    /* 1EC080(list, id, -1, 0, 0, 0, x, y): object of a gaia list near x/y. */
    int (*func_1EC080)(ps2_object_list_t *list, int32_t id, int32_t a2, int32_t a3,
                       int32_t a4, int32_t a5, float x, float y, ps2_object_t **out);
    /* Player vt+168 (player+1B30): (trained id, building id, action+48, new id). */
    int (*player_vt168)(ps2_object_player_t *player, int32_t id, int32_t building,
                        int32_t value, int32_t object);
    /* Building vt+20C: original signed count compared with 10 and master+01. */
    int (*object_vt20C)(ps2_object_t *self);
    /* New object vt+E4(building, 1), vt+300(target, 0, 3, x, y, 0.0) and
     * vt+A8(target, x, y, 0.0); original results ignored, native -1 propagates. */
    int (*object_vtE4)(ps2_object_t *self, ps2_object_t *building, int32_t mode);
    int (*object_vt300)(ps2_object_t *self, ps2_object_t *target, int32_t a2, int32_t a3,
                        float x, float y, float z);
    int (*object_vtA8)(ps2_object_t *self, ps2_object_t *target, float x, float y, float z);
    /* Terrain view passed to the new master's task-list vt+0C select. */
    const ps2_terrain_map_view_t *terrain;
} ps2_action_make_view_t;

/* Complete original kind0xC virtuals of the unified action class.
 * 350890 (vt+30) returns the original0/1/3; 350C60 (vt+34) sets state2 and
 * returns1; vt+38 is the existing ps2_func_350C90; 350CD0 (vt+3C) always
 * returns1. 3510E0 stores the target-point region byte (or -1 for x==-1);
 * 350E70 is the original0/1 shore/region scan around the owner footprint.
 * Native status -1 marks a diagnosed error after earlier mutations. */
int ps2_func_350890(ps2_action_state_t *self, const ps2_action_make_view_t *view);
int ps2_func_350C60(ps2_action_state_t *self, const ps2_action_queue_view_t *view);
int ps2_func_350CD0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_make_view_t *view);
int ps2_func_3510E0(const ps2_action_state_t *self, const ps2_action_make_view_t *view,
                    int32_t *region);
int ps2_func_350E70(const ps2_action_state_t *self, const ps2_action_make_view_t *view);

/* Complete original kind0x66 virtuals. 35DC40 (vt+30) accumulates work in
 * state6 (1000 with game+9C4, else master+D4*world+AC, scaled 0.75/0.5 by
 * 332DA0 results3/4 when player+00 is set) or counts f2C down in stateA,
 * then completes through 35DDD0. 35DDD0 spawns via 35E220 (master0x53
 * becomes0x125 on RNG%100>=50) and on success books the unit, chooses a
 * rally object and orders the new object; on failure sets stateA.
 * 35E310 (vt+34) is the cancel/refund body. Status0/1, or -1 diagnosed. */
int ps2_func_35DC40(ps2_action_state_t *self, const ps2_action_make_view_t *view);
int ps2_func_35DDD0(ps2_action_state_t *self, const ps2_action_make_view_t *view);
int ps2_func_35E220(ps2_action_state_t *self, const ps2_action_make_view_t *view,
                    ps2_object_t **created);
int ps2_func_35E310(ps2_action_state_t *self, const ps2_action_make_view_t *view);

#endif
