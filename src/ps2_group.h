#ifndef AOE2DC_PS2_GROUP_H
#define AOE2DC_PS2_GROUP_H

#include "ps2_object.h"

typedef struct ps2_group ps2_group_t;
typedef struct ps2_group_bucket ps2_group_bucket_t;

typedef struct {
    int32_t id;
    uint8_t data[52];                /* opaque remaining bytes, original stride56 */
} ps2_group_task_t;

typedef struct {
    int32_t count;                   /* original task list+00 */
    const ps2_group_task_t *tasks;    /* +08, borrowed */
    size_t capacity;                 /* native extent of task records */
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
    const ps2_group_task_list_t *tasks; /* +E8, borrowed original task list */
    float f64, f68, f6C;             /* original vector used by vt+70 */
    float fB0;                      /* original group speed return */
    int (*motion_gate_70)(const ps2_group_t *self); /* actual current group method */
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
