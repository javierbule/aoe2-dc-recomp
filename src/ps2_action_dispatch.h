#ifndef AOE2DC_PS2_ACTION_DISPATCH_H
#define AOE2DC_PS2_ACTION_DISPATCH_H

#include "ps2_action.h"
#include "ps2_action_attack.h"
#include "ps2_action_make.h"

/* Kind switches of the unified pooled-action vtable 4DF5A0 (vt+1C, +24,
 * +34, +3C, +4C, +64, +68). vt+30 is ps2_func_346050 (ps2_action_move.h),
 * vt+38 ps2_func_3473D0 and vt+5C ps2_func_346830 (ps2_action.h). No pooled
 * class or vtable is installed: already-ported per-kind bodies are called
 * directly; the others are borrowed through the view tables below, indexed
 * by kind (original addresses in ps2_action_dispatch.c). A NULL selected
 * entry is diagnosed (-1). */

enum { PS2_ACTION_DISPATCH_KIND_COUNT = 0x96 }; /* highest dispatched kind is0x95 */

typedef struct ps2_action_dispatch_view ps2_action_dispatch_view_t;
typedef int (*ps2_action_save_fn)(ps2_action_state_t *, void *stream,
                                  const ps2_action_dispatch_view_t *);
typedef int (*ps2_action_mode_fn)(ps2_action_state_t *, int32_t,
                                  const ps2_action_dispatch_view_t *);
typedef int (*ps2_action_plain_fn)(ps2_action_state_t *, const ps2_action_dispatch_view_t *);
typedef int (*ps2_action_master_fn)(ps2_action_state_t *, const ps2_object_master_t *master,
                                    const void *a2, const void *a3,
                                    const ps2_action_dispatch_view_t *);

struct ps2_action_dispatch_view {
    const ps2_action_queue_view_t *queue;   /* 13B820/34FBD0/34FC50/34FD10/13BD80/... */
    const struct ps2_action_k3_view *k3;    /* kind3 34AF70 */
    const struct ps2_action_gather_view *gather; /* kind5 1EC080/sounds */
    const struct ps2_action_missile_view *missile; /* kind8 1ECFD0/atan/sprite_nodes */
    const ps2_action_attack_view_t *attack; /* kind9 348300/3484B0/3484E0/349800 */
    const ps2_action_make_view_t *make;     /* kind66 35E310, kindC 350CD0 */
    const struct ps2_action_k67_view *k67;  /* kind67 363810 */
    const struct ps2_action_k6A_view *k6A;  /* kind6A 360EB0 */
    const struct ps2_action_k7A_view *k7A;  /* kind7A 3592E0 */
    const struct ps2_action_k87_view *k87;  /* kind95 362BE0 */
    ps2_action_save_fn save_1C[PS2_ACTION_DISPATCH_KIND_COUNT];        /* 3454A0 */
    ps2_action_mode_fn begin_24[PS2_ACTION_DISPATCH_KIND_COUNT];       /* 345880 */
    ps2_action_master_fn master_4C[PS2_ACTION_DISPATCH_KIND_COUNT];    /* 346FF0 */
    ps2_action_mode_fn state_64[PS2_ACTION_DISPATCH_KIND_COUNT];       /* 346C10 */
    ps2_action_plain_fn cleanup_68[PS2_ACTION_DISPATCH_KIND_COUNT];    /* 3450C0 */
    /* kinds 3/4/5/8/9 (core_a) and C/D/15/65/66 (core_b) vt+24/64/68 bodies */
    const struct ps2_action_core_a_view *core_a;
    const struct ps2_action_core_b_view *core_b;
};

/* Genuine base defaults and direct vt+4C remappers: 13BD30 (vt+34) returns0;
 * 13C250 (vt+4C) is empty (native status1); 3504D0 (kind1) and 34A3B0 (kind9)
 * remap borrowed graphic pointers across master/task upgrades. */
int ps2_func_13BD30(ps2_action_state_t *self);
int ps2_func_13C250(ps2_action_state_t *self, const ps2_object_master_t *master,
                    const void *a2, const void *a3);
int ps2_func_3504D0(ps2_action_state_t *self, const ps2_object_master_t *master,
                    const ps2_object_task_t *old_task,
                    const ps2_object_task_t *new_task);
int ps2_func_34A3B0(ps2_action_state_t *self, const ps2_object_master_t *master,
                    const ps2_object_task_t *old_task,
                    const ps2_object_task_t *new_task);

/* Dispatchers. Kinds2/6/7/0A/0B/14 and unlisted kinds call nothing: the
 * value-returning vt+34/vt+3C return the original0; the others leave the
 * PS2 v0 untouched (void slots) and return native status1. Selected bodies'
 * results are returned unchanged. -1 = diagnosed NULL action/view/entry. */
int ps2_func_3454A0(ps2_action_state_t *self, void *stream,
                    const ps2_action_dispatch_view_t *view);
int ps2_func_345880(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view);
int ps2_func_345C60(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view);
int ps2_func_346440(ps2_action_state_t *self, ps2_object_t *target, float x, float y, float z,
                    const ps2_action_dispatch_view_t *view);
int ps2_func_346FF0(ps2_action_state_t *self, const ps2_object_master_t *master,
                    const void *a2, const void *a3, const ps2_action_dispatch_view_t *view);
int ps2_func_346C10(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view);
int ps2_func_3450C0(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view);

#endif
