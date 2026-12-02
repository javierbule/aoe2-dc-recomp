#ifndef AOE2DC_PS2_ACTION_MISSILE_H
#define AOE2DC_PS2_ACTION_MISSILE_H

#include "ps2_action.h"
#include "ps2_sprite.h"

/* Original 1D8900 result: node+00 object, node+04 next; list+00 head. */
typedef struct ps2_missile_hit_node {
    ps2_object_t *object;
    struct ps2_missile_hit_node *next;
} ps2_missile_hit_node_t;

typedef struct ps2_missile_hit_list {
    ps2_missile_hit_node_t *head;
} ps2_missile_hit_list_t;

typedef struct ps2_action_missile_view ps2_action_missile_view_t;
struct ps2_action_missile_view {
    const ps2_action_queue_view_t *queue;        /* passed to action vt+64 */
    float world_fAC;                             /* actual owner world+AC */
    const float *atan_table;                     /* actual 4D2310, 1025 floats */
    const ps2_sprite_node_pool_t *sprite_nodes;   /* actual global 514E30 */
    const ps2_object_derived_motion_view_t *motion; /* owner vt+44 */
    ps2_effect_manager_t *effects;               /* actual owner world+78 */
    const ps2_effect_emission_view_t *emission;
    /* Real services not ported here: 260AB0 (bind ps2_func_260AB0; NULL is a
     * diagnosed failure), 1D8900 (hit collection, NULL list = none) and
     * 1ECFD0 (list release with the original mode word). Missing bindings
     * are diagnosed at their call positions. */
    ps2_effect_t *(*emit_effect)(ps2_effect_manager_t *, const ps2_graphic_t *,
                                 int32_t direction, uint32_t flags, int32_t lifetime,
                                 float x, float y, float z,
                                 const ps2_effect_emission_view_t *);
    int (*collect_hits)(const ps2_action_missile_view_t *, ps2_object_t *self,
                        float x, float y, float z, ps2_missile_hit_list_t **out);
    int (*release_hits)(const ps2_action_missile_view_t *, ps2_missile_hit_list_t *,
                        int32_t mode);
};

/* Original kind8 missile update (unified action vt+30 via 346050). Releases
 * dead/stale targets through vt+5C/vt+60, returns 1 in state 1 and 0 for
 * states other than 4. State 4 advances distance (f2C) and remaining range
 * (f78), applies optional gravity (master+130), moves via1DD6D0/1D8800,
 * orients multi-frame graphics through 33D590/123350 and sprite vt+24
 * (182E00), then dispatches hits from1D8900 by mode f80 and the landing
 * area/target checks. Returns original 0/1 or diagnosed -1, preserving
 * every preceding mutation. No class/vtable is installed. */
int ps2_func_34EF30(ps2_action_state_t *self, const ps2_action_missile_view_t *view);
int ps2_func_34E890(ps2_action_state_t *self, float *x, float *y, float *z);
/* Small original helpers used by 34EF30. 2683F0: state>=3. 1DD6D0 stores
 * the object's f70/f74/f78 velocity. 1D8800 moves by it (vt+80 when off
 * the live map, then vt+44) and returns 1 when the returned height equals
 * the new z. 33D590: table atan2 (out angle); 367560: master f73 unless a
 * type 0x50 object with flag 0x800 (0 for no master). Status 1/-1 unless
 * stated; predicates return 0/1 or -1. */
int ps2_func_2683F0(const ps2_object_t *self);
int ps2_func_1DD6D0(ps2_object_t *self, float x, float y, float z);
int ps2_func_1D8800(ps2_object_t *self, const ps2_object_derived_motion_view_t *motion);
int ps2_func_33D590(float a, float b, const float *table, float *out);
int ps2_func_367560(const ps2_object_t *self);

#endif
