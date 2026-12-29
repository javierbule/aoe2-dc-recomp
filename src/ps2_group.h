#ifndef AOE2DC_PS2_GROUP_H
#define AOE2DC_PS2_GROUP_H

#include "ps2_object.h"

typedef struct ps2_group ps2_group_t;
typedef struct ps2_group_bucket ps2_group_bucket_t;

typedef struct {
    int32_t id;                      /* object in the place, -1 none */
    union {
        uint8_t data[52];            /* remaining bytes, original stride56 */
        struct {
            float offset[3];         /* +04, from the head of the formation */
            float position[3];       /* +10 */
            float goal[3];           /* +1C */
            int32_t time;            /* +28 */
            int32_t master;          /* +2C, -1 any */
            uint8_t used, assigned;  /* +30/+31 */
            int8_t state, line, kind; /* +32/+33/+34 */
            uint8_t valid;           /* +35 */
        };
    };
} ps2_group_task_t;

/* Line of a formation, original stride16. */
typedef struct {
    int32_t *ids;                    /* places of the line */
    float speed, distance;           /* +04/+08 */
    uint8_t count, index;            /* +0C/+0D */
} ps2_group_line_t;

typedef struct {
    int32_t count;                   /* original task list+00 */
    ps2_group_task_t *tasks;          /* +08 */
    size_t capacity;                 /* +04, extent of task records */
    int32_t placed;                  /* +0C */
    int32_t cols, rows;              /* +10/+14 */
    int32_t line_capacity, line_count; /* +18/+1C */
    ps2_group_line_t *lines;         /* +20 */
    float direction[3];              /* +24 */
    int8_t type;                     /* +30 */
    uint8_t backwards, mode;         /* +31/+32 */
} ps2_group_task_list_t;

typedef struct {
    uint32_t words[9];                /* original member+00..20 */
    uint8_t f24, f25;
    int16_t f26;                      /* original stride40 */
} ps2_group_member_t;

enum { PS2_GROUP_MASTER_SLOTS = 50 };

struct ps2_group_bucket {
    ps2_group_bucket_t *next, *prev;  /* original +00/+04 */
    int32_t kind;                    /* +08 */
    int16_t count;                   /* +0C */
    int32_t *ids;                    /* +10, borrowed */
    size_t capacity;                 /* native extent of ids */
    int32_t unique_count;            /* +20; original can reach51 */
    int32_t master_ids[PS2_GROUP_MASTER_SLOTS]; /* +24 */
    uint8_t master_counts[PS2_GROUP_MASTER_SLOTS]; /* +EC */
    int32_t f14;                     /* +14 */
    float range, spacing;            /* +18/+1C */
};

/* Path walked by the group, newest point first (original list +128). */
typedef struct ps2_group_trail_node {
    float point[3], forward[3], up[3], right[3];
    struct ps2_group_trail_node *next, *prev; /* +30/+34 */
} ps2_group_trail_node_t;

typedef struct {
    int32_t count;
    ps2_group_trail_node_t *head, *tail; /* +34/+38, NULL when empty */
    float length, limit;             /* +3C/+40 */
} ps2_group_trail_t;

/* Place around a target chosen by 1A18C0/1A2140, original stride40. */
typedef struct {
    int32_t id, target, f08;
    float position[3], offset[3];    /* +0C/+18 */
    int32_t line;                    /* +24 */
} ps2_group_attack_place_t;

typedef struct {
    int32_t count, capacity;
    ps2_group_attack_place_t *items;
} ps2_group_attack_layout_t;

enum {
    PS2_GROUP_MEMBERS_CHANGED = 2,   /* +F4 bits, table 4923B0 */
    PS2_GROUP_FLAG_4 = 4,
    PS2_GROUP_ARRIVED = 8,
    PS2_GROUP_LAYOUT_PENDING = 0x10,
    PS2_GROUP_DISBANDED = 0x20,
    PS2_GROUP_FINISHED = 0x40,
    PS2_GROUP_REFORM = 0x80,
    PS2_GROUP_NEW_DIRECTION = 0x100,
    PS2_GROUP_CATCHING_UP = 0x200,
    PS2_GROUP_PLACED = 0x400,
    PS2_GROUP_ENEMIES = 50
};

typedef struct {
    int32_t count;                   /* original list+00 */
    ps2_group_bucket_t sentinel;     /* original list+04 */
} ps2_group_buckets_t;

struct ps2_group {
    ps2_group_t *next, *prev;         /* original +BC/+C0 */
    int32_t id;                      /* +C4 */
    int16_t count;                   /* +CC */
    int32_t *ids;                    /* +D0, borrowed */
    ps2_group_member_t *members;     /* +D4, borrowed */
    size_t capacity;                 /* native extent of both arrays */
    uint32_t flags;                  /* +F4 */
    ps2_group_buckets_t buckets;     /* +16C */
    ps2_group_task_list_t *tasks;     /* +E8, current formation */
    float f64, f68, f6C;             /* original vector used by vt+70 */
    float fB0;                      /* original group speed return */
    int (*motion_gate_70)(const ps2_group_t *self); /* actual current group method */
    /* Moving base object 4D9610: position, forward, up and right, and the
     * same four pending ones that 1D92F0 commits at the end of its turn. */
    float position[3], forward[3], up[3], right[3]; /* +04..+2C */
    float next_position[3], next_forward[3], next_up[3], next_right[3]; /* +34..+58 */
    float f78, f98, f9C, fA0, fA4;
    ps2_path_chain_t *fA8;
    uint32_t fAC;
    int32_t fB4;
    int32_t leader;                  /* +B8, object id: the original keeps a pointer */
    int16_t player, stance;          /* +C8/+CA */
    int32_t order;                   /* +D8 */
    int32_t *siblings, sibling_count; /* +DC/+E0 */
    ps2_group_task_list_t *previous; /* +E4 */
    int32_t permanent;               /* +EC */
    int32_t type;                    /* +F0 */
    float centre[3], height, radius, inner_radius; /* +F8/+104/+108/+10C */
    float spacing, min_range, min_ranged, max_range; /* +110/+114/+118/+11C */
    float f120, length;              /* +120/+124 */
    ps2_group_trail_t trail;         /* +128 */
    float (*waypoints)[3];           /* +290 */
    int16_t waypoint_count, waypoint_capacity; /* +294/+296 */
    int32_t command;                 /* +298 */
    ps2_group_attack_layout_t layout; /* +29C */
    int32_t target, target_kind;     /* +2A8/+2AC */
    float target_position[3], target_range, target_radius; /* +2B0/+2BC/+2C0 */
    int32_t ranged;                  /* +2C4 */
    int32_t idle_ms;                 /* +2C8 */
    float calm;                      /* +2CC, seconds since it was attacked */
    float *away;                     /* +2D0, per member */
    int32_t breaker_count, breakers[4]; /* +2D4/+2D8 */
    int32_t enemies[PS2_GROUP_ENEMIES], enemy_count; /* +2E8/+3B0 */
    uint8_t visible;                 /* +3B4 */
};

typedef struct {
    int32_t ids[52];                 /* actual globals5E8B90..5E8C5F */
    uint8_t counts[51];              /* globals5E8C60; copied/cleared only50 */
} ps2_group_workspace_t;

typedef struct ps2_group_view {
    const ps2_object_registry_t *registry; /* actual global game+404 world */
    ps2_group_t *sentinel;           /* actual world+9D80, not a head node */
    ps2_group_workspace_t *workspace; /* borrowed shared original scratch */
    int (*leave_group)(ps2_object_t *self); /* borrowed actual object vt+23C */
    /* The rest is only needed by groups that move (ps2_group_move.c). */
    const ps2_object_motion_tick_view_t *motion;
    int (*range_124)(ps2_object_t *self, float *range); /* object vt+124 */
    int32_t next_id;                 /* world+9D88 */
    int32_t order_number;            /* 4E3214 */
    const struct ps2_group_ops *ops; /* ps2_group_order.h */
} ps2_group_view_t;

/* Borrowed native views of the original lists, not complete classes or
 * installed vtables. Callers must supply live sentinel-terminated lists and
 * actual storage; these routines allocate/free nothing. The vt+23C binding
 * must be the current object's actual original method, never a placeholder.
 * No callback is required on a missing object or nonmatching object+64.
 *
 * Checked pointer/classification queries return1 and write their result
 * (including genuine NULL/-1 misses); -1 diagnoses a native input error.
 * Index queries return index/-1 miss, or-2 diagnosed invalid storage.
 * Mutators return1 removed/completed,0 genuine miss,-1 diagnosed error.
 * Earlier mutations survive later errors, in original execution order. */
int ps2_func_333B30(const ps2_group_view_t *view, int32_t id, ps2_group_t **result);
int32_t ps2_func_1C0440(const ps2_group_t *self, int32_t id);
/* Complete task lookup/gate and member state queries. Task counts<=0 miss
 * without touching records; positive counts need their real backing.
 * Task lookup returns index/-1 miss/-2 error. Gate returns original0/1 or
 * diagnosed-1, true exactly for matching task's signed byte+32==3.
 * Member state returns its signed byte+25 or genuine-1 miss separately
 * from status1/-1; a miss never requires member-record backing. */
int32_t ps2_func_1B12B0(const ps2_group_task_list_t *self, int32_t id);
int ps2_func_1B8C80(const ps2_group_t *self, int32_t id);
int ps2_func_1B94D0(const ps2_group_t *self, int32_t id, int32_t *state);
/* Complete real4D8E50+70 vector predicate, original0/1 or diagnosed-1.
 * Unordered length<=0 is false, so NaN vectors return1. No class installed. */
int ps2_func_1D8FD0(const ps2_group_t *self);
int32_t ps2_func_1B5EE0(const ps2_group_bucket_t *self, int32_t id);
int ps2_func_1B6A10(const ps2_group_buckets_t *self, int32_t kind,
                    ps2_group_bucket_t **result);
int ps2_func_1B0AE0(const ps2_object_t *self, const ps2_object_t *other,
                    int32_t *kind);
int ps2_func_1B64E0(ps2_group_bucket_t *self, const ps2_group_view_t *view);
int ps2_func_1B5E50(ps2_group_bucket_t *self, const ps2_group_view_t *view, int32_t id);
int ps2_func_1B6830(ps2_group_buckets_t *self, const ps2_group_view_t *view, int32_t id);
int ps2_func_1B8910(ps2_group_t *self, const ps2_group_view_t *view, int32_t id);

/* Explicit view adapter: re-reads the object's current borrowed vt+23C.
 * Missing object/table/method or a negative method result returns-1.
 * No method or default vtable is installed. */
int ps2_group_leave_object(ps2_object_t *self);

/* Verified base-object vt+23C target at original vtable4DBFF0+23C.
 * 1520A0 really is jr ra/nop. This is NOT a fallback for derived classes. */
int ps2_func_1520A0(ps2_object_t *self);

#endif
