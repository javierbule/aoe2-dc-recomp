#ifndef AOE2DC_PS2_OBJECT_UPDATE_H
#define AOE2DC_PS2_OBJECT_UPDATE_H

#include "ps2_object.h"
#include "ps2_action.h"
#include "ps2_sprite.h"
#include "ps2_tracker.h"
#include "ps2_terrain.h"

/* Borrowed services of the per-tick object update chain (generic vt+30,
 * 367CD0). Every slot is the actual original call target, never a
 * fallback; a NULL slot needed on a path is diagnosed at its original call
 * position. Callbacks return the original v0 (>=0, or written to *result
 * where present) or -1 for a diagnosed native error. */
typedef struct ps2_object_update_view ps2_object_update_view_t;
struct ps2_object_update_view {
    const ps2_action_queue_view_t *actions;  /* fCC list vt+14/18 bodies */
    /* Owner player's world (player+B98): 333EB0 step and the direct
     * world+AC reads of 151C80/2660C0. */
    const ps2_path_world_view_t *world;
    const struct ps2_object_graphic_view *graphics; /* object vt+4C */
    const struct ps2_object_damage_view *damage;    /* object vt+34 */
    ps2_sprite_node_pool_t *sprite_nodes;    /* sprite-list vt+10 (182890) */
    const ps2_sound_view_t *sound;           /* 25F6E0 playback */
    ps2_obstruction_view_t *obstructions;    /* gp-757C manager for 1EE040 */

    /* 1EE040(manager, object, 0x10 or 0): full-word result returned. */
    int (*func_1EE040)(ps2_obstruction_view_t *manager, ps2_object_t *object,
                       int32_t mode);
    /* Head action vt+28 (unified 3454A0); only the low byte is used. */
    int (*action_28)(ps2_action_state_t *action, const ps2_action_queue_view_t *view);
    /* Object vt+304 (RGE 13A870) with the signed master+CC word; ignored. */
    int (*object_304)(ps2_object_t *self, int32_t task);
    /* Object vt+C8 (368770: 266780 below type0x1E, else 1DCA30); ignored. */
    int (*object_C8)(ps2_object_t *self);
    int (*retire_object)(ps2_object_t *self);
    /* Object vt+264 (36A1A0) with speed*step; ignored. */
    int (*object_264)(ps2_object_t *self, float value);
    /* Sprite-list vt+20 (182D90) / vt+30 (182F90) on self+10 graphic. */
    int (*sprites_20)(ps2_sprite_list_t *list, const ps2_graphic_t *graphic,
                      int32_t *result);
    int (*sprites_30)(ps2_sprite_list_t *list, const ps2_graphic_t *graphic,
                      int32_t *result);
    /* Borrowed services for 196610, 2734F0, 26D010, and 270660. */
    ps2_tracker_t *tracker;                  /* gp-72B0 for 3278E0 */
    const ps2_object_registry_t *game_world; /* game+404 for 186010 */
    void *game;                              /* gp-7640 for game+38 */
    int (*object_58)(ps2_object_t *self, ps2_object_player_t *player);
    int (*game_38)(void *game, void **panel);
    int (*flare_31A160)(void *panel, int16_t id, int32_t a2, int32_t a3, int32_t t0);
    int (*behavior_1471F0)(ps2_behavior_state_t *state, uint32_t time);
    int (*object_32C)(ps2_object_t *self, ps2_object_t *source, ps2_object_t *skip,
                      ps2_object_t *target, float x, float y, float z);
    int (*gate_271640)(ps2_object_t *self);
    const ps2_building_terrain_view_t *building_terrain;
    int (*eject_26F590)(ps2_object_t *self, ps2_object_t *unit, float x, float y);
    int (*object_98)(ps2_object_t *self, float amount);
    const ps2_object_production_cancel_view_t *production;
    int (*building_work_state)(ps2_object_t *self, int16_t *kind, int16_t *a2,
                               int16_t *a3, int32_t a4, int32_t a5);
    /* Player +C2C/+C30: who else shows the player what each one sees. NULL: the
     * memories (type 25) are not updated, as in games of older rules. */
    int (*ghost_reach)(const ps2_object_player_t *player, uint32_t *mask,
                       const uint32_t **reach);
};

/* Complete object update hierarchy (367CD0) and world+B0 object loop.
 * Returns original status (low byte, 0/1) or -1 on diagnosed missing
 * borrowed service after preceding mutations. */
int ps2_func_331990(const ps2_object_registry_t *registry, int32_t player);
int ps2_func_3319B0(const ps2_object_registry_t *registry, int32_t player,
                    uint32_t *time);
int ps2_object_refresh_sight_mask(ps2_object_t *self);
int ps2_func_196610(ps2_object_t *self, const ps2_object_update_view_t *view);
int ps2_func_2734F0(ps2_object_t *self, const ps2_object_update_view_t *view);
int ps2_func_280680(ps2_object_action_list_t *list, const ps2_action_queue_view_t *view);
int ps2_func_270450(ps2_object_t *self,
                    const ps2_object_production_cancel_view_t *view);
int ps2_func_35D7C0(ps2_action_state_t *action, ps2_object_t *owner,
                    int16_t trained_id, int32_t f48_word, uint8_t flag,
                    const ps2_action_queue_view_t *view);
int ps2_func_270660(ps2_object_t *self, const ps2_object_update_view_t *view);
int ps2_func_26D010(ps2_object_t *self, const ps2_object_update_view_t *view);
int ps2_func_367CD0(ps2_object_t *self, const ps2_object_update_view_t *view);
/* The turn of the objects of a player: those of one of the player's lists. */
int ps2_func_1EBFD0(ps2_object_list_t *list, const ps2_object_update_view_t *view);
/* Native tick bridge, before PS2_RULES_WAYS: visit registered objects in ascending registry-slot
 * order and run their existing 367CD0 update bodies. This dispatches directly
 * and does not install or synthesize object vtables. Stops on the first
 * diagnosed missing original callback; returns 1 on success, -1 on error. */
int ps2_object_update_registry_tick(ps2_object_registry_t *registry,
                                    const ps2_object_update_view_t *view);
/* RGE unit update (type0x28): 1DD700, fCC list handling by state, 1DD780.
 * Returns the low byte of 1DD700. The list vt+14/18 bodies are the shared
 * 1392C0/139370 of both list classes; 139370 results 1 and 3 call 139580
 * (again for 1, as originally). */
int ps2_func_13AA80(ps2_object_t *self, const ps2_object_update_view_t *view);
/* Type0x1E update: fBC motion step (333EB0 + 1FCC40), f68 = |fBC[0]|
 * (product-rounded, no fusion) or 0, then 151C80's result. */
int ps2_func_1DD700(ps2_object_t *self, const ps2_object_update_view_t *view);
/* 1EE040(gp-757C, self, vt+270 ? 0x10 : 0): returns its result. */
int ps2_func_1DD780(ps2_object_t *self, const ps2_object_update_view_t *view);
/* Type0x0A update: deferred flag-2 owner re-registration, attached-object
 * state follow, else the state jump table (damage/dying graphic/heading/
 * sound with RNG restore, carried-resource decay, state7/8). 0/1 or -1. */
int ps2_func_2660C0(ps2_object_t *self, const ps2_object_update_view_t *view);
/* Type0x14 update: 2660C0's low byte, state3/4 dying transitions, sprite
 * advance (182890) and standing/secondary graphic alternation. */
int ps2_func_151C80(ps2_object_t *self, const ps2_object_update_view_t *view);
int ps2_func_1AA560(ps2_object_t *self, const ps2_object_update_view_t *view);
/* Action-list vt+14: head vt+28 (low byte), following vt+2C, 139580 on 1.
 * An empty list returns 1 without calls. */
int ps2_func_1392C0(ps2_object_action_list_t *self, const ps2_object_update_view_t *view);
/* fBC step: NULL object returns 0; else vt+220, vt+278(pair[0].z, pair[1].z,
 * step) stored to pair[0].z, vt+264(speed*step); returns 1. */
int ps2_func_1FCC40(ps2_path_pair_t *pair, float step, ps2_object_t *object,
                    const ps2_object_update_view_t *view);

#endif
