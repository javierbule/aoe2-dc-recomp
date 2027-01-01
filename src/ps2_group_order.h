#ifndef AOE2DC_PS2_GROUP_ORDER_H
#define AOE2DC_PS2_GROUP_ORDER_H

#include "ps2_group_move.h"

/* Groups of units: members, choice of formation, orders and turn of each one,
 * original 1AFB70..1C0A00 of AGE2.ELF, and the commands that make them.
 *
 * Groups with +EC == 1 ("permanent") are never made by the PS2 game: nothing
 * stores 1 there. Their branches (1BAA20, 1BCE20, 1BD140, 1BEB30, 1BF870,
 * 1BF960, 1A2140 and the list of enemies +2E8) are not ported.
 *
 * Functions return 1/0 as the original ones and -1 on a native error. */

enum {
    PS2_GROUP_LIMIT = 0x60,          /* groups in the world */
    PS2_GROUP_SPLIT = 40             /* units and groups of one command */
};

/* Methods of a unit that belong to the running game. */
typedef struct ps2_group_ops {
    void *context;
    ps2_behavior_vt5C_t behavior_vt5C;
    /* vt+AC: task of an order, -1 none, and its range. */
    int (*command)(void *context, ps2_object_t *self, ps2_object_t *target, float x, float y,
                   int32_t *kind, float *range);
    /* vt+300 with the kind of task, vt+A8 when kind is -1. */
    int (*order)(void *context, ps2_object_t *self, ps2_object_t *target, int32_t kind, float x,
                 float y, float z);
    int (*stop)(void *context, ps2_object_t *self);           /* vt+B8 */
    int (*stand)(void *context, ps2_object_t *self);          /* vt+2B4 */
    int (*walk)(void *context, ps2_object_t *self, int run);  /* vt+2B0, vt+2AC: 0 no graphic */
    int (*tick)(void *context, ps2_object_t *self, int32_t *status); /* vt+288 */
    int (*place)(void *context, ps2_object_t *self, const float point[3]); /* vt+44 */
} ps2_group_ops_t;

/* Units of a command split by 1A0660. */
typedef struct {
    int32_t player;
    int32_t single_count, singles[PS2_GROUP_SPLIT];
    int32_t cluster_count, cluster_size[PS2_GROUP_SPLIT];
    int32_t clusters[PS2_GROUP_SPLIT][PS2_GROUP_SPLIT];
} ps2_group_split_t;

ps2_group_t *ps2_group_create(ps2_group_view_t *view);                       /* 333B90, 1AFB70 */
int ps2_group_destroy(ps2_group_t *self, const ps2_group_view_t *view);      /* 1B0160 */
void ps2_group_release(ps2_group_t *self, const ps2_group_view_t *view);     /* storage only */
int ps2_func_1C0490(ps2_group_t *self, int32_t count);
int ps2_func_1B6710(ps2_group_buckets_t *self, const ps2_group_view_t *view, int32_t id,
                    int32_t target);
int ps2_func_1B86F0(ps2_group_t *self, const ps2_group_view_t *view, int32_t id, int32_t target);
int ps2_func_1B8AB0(ps2_group_t *self, const ps2_group_view_t *view);
int ps2_func_1B8D20(const ps2_group_t *self, const ps2_group_view_t *view);
int ps2_func_1B9220(const ps2_group_view_t *view, int32_t id);
int ps2_func_1B7690(ps2_group_t *self, const ps2_group_view_t *view);
int ps2_func_1B7860(ps2_group_t *self, const int32_t *ids, int32_t count);
int ps2_func_1B9890(ps2_group_t *self, const ps2_group_view_t *view, int32_t type);
int ps2_func_1B9930(ps2_group_t *self, const ps2_group_view_t *view, int32_t type);
int ps2_func_1B9F40(ps2_group_t *self, const ps2_group_view_t *view, int far);
int ps2_func_1BA6D0(ps2_group_t *self, const ps2_group_view_t *view);
int ps2_func_1BAC00(ps2_group_t *self, const ps2_group_view_t *view, float distance);
int ps2_func_1BBE40(const ps2_group_t *self, const ps2_group_view_t *view, int attacking);

int ps2_func_1BB260(ps2_group_t *self, const ps2_group_view_t *view, float x, float y,
                    ps2_object_t *target);
int ps2_func_1BB540(ps2_group_t *self, const ps2_group_view_t *view, float x, float y,
                    float range, ps2_object_t *target, int patrol);
int ps2_func_1BB940(ps2_group_t *self, const ps2_group_view_t *view, float x, float y);
int ps2_group_add_waypoint(ps2_group_t *self, const float point[3]);
int ps2_func_1BBA70(ps2_group_t *self, const ps2_group_view_t *view);
int ps2_func_1BBAD0(ps2_group_t *self, const ps2_group_view_t *view, float x, float y,
                    ps2_object_t *target);
int ps2_func_1BBCE0(ps2_group_t *self, const ps2_group_view_t *view, float x, float y,
                    float range, int32_t command, ps2_object_t *target);

/* Places around a target; *layout belongs to the group. */
int ps2_func_1A18C0(const ps2_group_t *self, const ps2_group_view_t *view, float range,
                    const int32_t *ids, int32_t count, ps2_object_t *target,
                    ps2_group_attack_layout_t *layout, const ps2_path_node_t *node);

/* Turn of a group: 1 while it lives, 0 when it has to be destroyed. */
int ps2_func_1B7950(ps2_group_t *self, const ps2_group_view_t *view);
int ps2_group_player_turn(ps2_group_view_t *view, int32_t player);           /* 331270 */
int ps2_func_333930(ps2_group_view_t *view);                                 /* joins groups */

int32_t ps2_func_333D10(const ps2_group_view_t *view, const int32_t *ids, int32_t count);
int ps2_func_1A0660(const ps2_group_view_t *view, float x, float y, const int32_t *ids,
                    int32_t count, const ps2_object_t *target, int anywhere,
                    ps2_group_split_t *split);

/* The part common to all commands: makes or reuses a group for each cluster,
 * gives it the order and leaves the single units to the caller. */
typedef int (*ps2_group_order_t)(ps2_group_t *self, const ps2_group_view_t *view, void *context);
int ps2_group_order_clusters(ps2_group_view_t *view, const ps2_group_split_t *split,
                             ps2_group_order_t order, void *context);
/* Takes a unit out of its group, as every order to a single unit does. */
int ps2_group_leave(const ps2_group_view_t *view, ps2_object_t *object);

/* What a saved game keeps of a group. The path it has walked and the places of
 * its members are not there: the first starts again, as after a turn, and the
 * second are given out again when it is loaded. */
enum { PS2_GROUP_SAVED_POINTS = 32 };
typedef struct {
    ps2_group_t state;               /* without its pointers */
    int32_t ids[PS2_GROUP_MAX_MEMBERS], retries[PS2_GROUP_MAX_MEMBERS];
    int32_t siblings[PS2_GROUP_SPLIT];
    int32_t formation;               /* type of the current one, -1 none */
    int32_t point_count, point, target; /* its main route */
    uint32_t route_flags;
    float range, points[PS2_GROUP_SAVED_POINTS][3];
} ps2_group_saved_t;
int ps2_group_save(const ps2_group_t *self, const ps2_group_view_t *view, ps2_group_saved_t *out);
int ps2_group_load(ps2_group_view_t *view, const ps2_group_saved_t *saved);

/* 1DF970 and 1DFA60: a temporary route, and a route for the next action. */
int ps2_func_1DF970(ps2_object_t *self, ps2_path_world_view_t *world, float range,
                    ps2_path_node_t *node, int32_t target, int32_t type);
int ps2_func_1DFA60(ps2_object_t *self, ps2_path_world_view_t *world, float range,
                    ps2_path_node_t *node, int32_t target, int32_t type);
int ps2_func_1DFC00(ps2_object_t *self, ps2_path_world_view_t *world);

#endif
