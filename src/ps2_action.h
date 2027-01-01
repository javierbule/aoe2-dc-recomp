#ifndef AOE2DC_PS2_ACTION_H
#define AOE2DC_PS2_ACTION_H

#include "ps2_object.h"

typedef struct ps2_action_state ps2_action_state_t;
typedef struct ps2_action_queue_view ps2_action_queue_view_t;

/* Borrowed actual virtual boundaries, not a constructed action class or
 * replacement vtable. Derived actions must supply their own implementations. */
typedef struct {
    int (*set_target)(ps2_action_state_t *, ps2_object_t *); /* vt+5C */
    int (*set_secondary)(ps2_action_state_t *, ps2_object_t *); /* vt+60 */
    int (*cleanup)(ps2_action_state_t *, const ps2_action_queue_view_t *); /* vt+68 */
    int (*begin)(ps2_action_state_t *, int32_t,
                  const ps2_action_queue_view_t *); /* vt+24 */
    /* vt+14: list factory called by13BA60; the action's own owner field
     * is used by the shared original body13BAD0, not the passed object. */
    ps2_object_action_list_t *(*create_children)(ps2_action_state_t *, ps2_object_t *,
                                                  ps2_object_action_pool_t *);
    int (*query_38)(ps2_action_state_t *, ps2_object_t *, float, float, float,
                     const ps2_action_queue_view_t *); /* vt+38, reuse incoming order */
    int (*set_state)(ps2_action_state_t *, int32_t,
                      const ps2_action_queue_view_t *); /* vt+64 */
    int (*update_30)(ps2_action_state_t *, const ps2_action_queue_view_t *); /* vt+30 */
    int (*update_2C)(ps2_action_state_t *, const ps2_action_queue_view_t *); /* vt+2C */
    int (*query_34)(ps2_action_state_t *); /* vt+34, nonzero keeps the list */
    int (*kind_of)(const ps2_action_state_t *, int16_t *kind); /* vt+20 */
    int (*retarget)(ps2_action_state_t *, ps2_object_t *target,
                    float x, float y, float z); /* vt+3C, 0/1 or -1 */
    int (*target_object)(const ps2_action_state_t *, ps2_object_t **target); /* vt+54 */
    int (*upgrade_master)(ps2_action_state_t *, const ps2_object_master_t *,
                          const ps2_action_queue_view_t *); /* vt+48 */
    int (*upgrade_graphics)(ps2_action_state_t *, const ps2_object_master_t *,
                            const ps2_object_task_t *old_task,
                            const ps2_object_task_t *new_task); /* vt+4C */
} ps2_action_methods_t;

/* Live fields used by these bodies; unrelated action payload is not modeled.
 * owner is the actual action+08 object, not its player. */
struct ps2_action_state {
    const ps2_action_methods_t *methods;
    int16_t kind;                          /* +04 */
    ps2_object_t *owner;                   /* +08 */
    ps2_object_t *target, *secondary;       /* +10/+14 */
    int32_t target_id, secondary_id;        /* +18/+1C */
    uint8_t f0C;                           /* +0C */
    float x, y, z;                         /* +20/+24/+28 */
    uint32_t f2C;                          /* +2C, cleared by13BA60 */
    union {                               /* +30, command pointer in kind7A */
        uint32_t f30;
        const ps2_object_task_t *command;
    };
    ps2_object_action_list_t *children;     /* +34 */
    const struct ps2_graphic *graphic;      /* +38, borrowed master graphic */
    uint8_t f3C, f3D;                      /* +3C/+3D */
    uint8_t pool_flag;                     /* +40 */
    float f44;                             /* +44 */
    uint32_t f54, f64;                     /* derived target bookkeeping */
    float f6C, f70;
    int16_t f74;
    /* kind9 attack payload (3484E0/348930/349800); f2C holds its float timer bits */
    const struct ps2_graphic *attack_g64, *attack_g68, *attack_g6C; /* +64/+68/+6C */
    float attack_x, attack_y, attack_z;    /* +74/+78/+7C, last target position */
    int16_t attack_f80, attack_f82;        /* +80/+82 */
    uint8_t attack_f4C, attack_f84, attack_f85; /* +4C/+84/+85 */
    /* kind0x66 train payload (35DC40/35E310); f2C holds its float timer bits */
    int32_t make_f48;                      /* +48, word passed to player vt+168 */
    float make_f58;                        /* +58, accumulated work */
    int32_t make_f5C;                      /* +5C, reset on train/research ctor */
    int16_t make_f60;                      /* +60, trained master id */
    /* kind8 missile payload (34EF30); f2C holds its float distance bits */
    float missile_f64, missile_f68, missile_f6C; /* +64/+68/+6C, unit velocity */
    float missile_f70, missile_f74, missile_f78; /* +70/+74/+78 */
    struct ps2_missile_hit_list *missile_hits;   /* +7C, borrowed 1D8900 list */
    uint8_t missile_f80;                         /* +80, hit mode */
    /* kind5 gather payload (34C180/34CA90); f2C holds its float timer bits */
    int32_t gather_f50;                    /* +50, word passed to vt+168 */
    float gather_f64, gather_f68;          /* +64/+68, work duration/elapsed */
    uint8_t gather_f6C, gather_f6D;        /* +6C/+6D, cycle limit/count */
    uint8_t gather_f6E, gather_f6F;        /* +6E/+6F, last random tile x/y */
    /* kinds0x7C/0x7D transform payload (35FE20/365210); f2C holds work bits */
    uint8_t transform_f58;                 /* +58 byte, set2 on completion */
    /* kind0x67 research payload (363680/363810) */
    int32_t research_f48;                  /* +48, word passed to player vt+170/174 */
    int16_t research_f58;                  /* +58, researched technology id */
    /* kind0x68 convert payload (3558E0/356380); f2C holds its float timer bits */
    float convert_f64, convert_f68;        /* +64 range / +68 accumulated time */
    float convert_f70, convert_f74;        /* +70/+74 last tracked target x/y */
    int32_t convert_f78;                   /* +78 lost-target id */
    uint8_t convert_f7C, convert_f7D;      /* +7C target vt+210 / +7D cleared on ctor */
    /* kind0x78 payload (366510); f2C holds its float countdown bits */
    uint8_t countdown_f58, countdown_f59;  /* +58/+59 1000/500 warning sent */
    float k78_f64;                         /* +64 initial countdown seconds */
    /* kind0x68/0x6A/0x6E/0x6F factory payload */
    uint8_t k68_f6C;                       /* +6C byte cleared by 354AD0/354B90 */
    uint8_t k6A_f64;                       /* +64 byte cleared by 360080/360110 */
    float k6F_f64, k6F_f68;                /* +64/+68 -1.0f sentinel in 363A00/363AE0 */
    int32_t k6E_f68;                       /* +68 -1 sentinel in 35A210/35A2E0 */
    /* kind0x6C payload (356F80): borrowed per-player byte flags indexed by
     * the unchecked player+BA0 number; the count is the native bound only */
    uint8_t *k6C_f64;                      /* +64 */
    size_t k6C_f64_count;
};

typedef struct ps2_action_node {
    ps2_action_state_t *action;            /* +00, NULL means unused */
    struct ps2_action_node *next;          /* +04, preserved on release */
} ps2_action_node_t;

#ifdef _arch_dreamcast
enum { PS2_ACTION_COUNT = 512, PS2_ACTION_NODE_COUNT = 1200 };
#else
enum { PS2_ACTION_COUNT = 1000, PS2_ACTION_NODE_COUNT = 4200 };
#endif
typedef struct {
    ps2_action_state_t actions[PS2_ACTION_COUNT]; /* original1095560, stride136 */
} ps2_action_pool_t;
typedef struct {
    ps2_action_node_t nodes[PS2_ACTION_NODE_COUNT]; /* original50A8C0, stride8 */
} ps2_action_node_pool_t;

struct ps2_action_factory_view;

struct ps2_action_queue_view {
    ps2_action_pool_t *actions;
    ps2_action_node_pool_t *nodes;
    ps2_object_action_pool_t *lists;        /* actual global10B68F0 */
    const ps2_object_graphic_view_t *graphics;
    int (*update_list_18)(ps2_object_action_list_t *,
                          const ps2_action_queue_view_t *); /* actual child-list vt+18 */
    ps2_path_pools_t *paths;               /* actual global pair/chain/node storage */
    ps2_behavior_vt5C_t behavior_vt5C;     /* live fC8 state vt+5C for14BEF0 */
    /* Actor world's terrain for task-list vt+0C terrain matches. */
    const ps2_terrain_map_view_t *terrain;
    /* Actual pooled-list vt+10 targets selected by366E20: RGE138F90 for
     * list kind1 and TRIBE27FF20 for kind2. NULL until those complete
     * bodies are bound; a selected missing body is diagnosed. */
    int (*create_rge_task_action)(ps2_object_action_list_t *, const ps2_object_task_t *,
                                  ps2_object_t *, float, float, float,
                                  const ps2_action_queue_view_t *, ps2_action_state_t **);
    int (*create_tribe_task_action)(ps2_object_action_list_t *, const ps2_object_task_t *,
                                    ps2_object_t *, float, float, float,
                                    const ps2_action_queue_view_t *, ps2_action_state_t **);
    const ps2_object_master_change_view_t *master_change; /* RGE vt+68 139DE0 */
    const struct ps2_action_factory_view *factory; /* borrowed services for 138F90/27FF20 */
    const ps2_object_neighbor_view_t *neighbors; /* 26EDF0 wall headings 26E560 */
    int32_t task_by_kind; /* 13C11C as in the original; 0 for the older rules */
};

/* Original type upgrade of the running actions. 139920 (list vt+20) calls
 * every action's vt+48; 139980 (list vt+24) every action's vt+4C with the
 * same three arguments. 13C0D0 (vt+48) finds the last task of the new master
 * of the command's kind (older rules: its id); without a command or task list it only passes
 * NULL/NULL on. No match leaves the action untouched. A match remaps the
 * owner graphic from the NEW task through vt+4C of the owner, then its own
 * vt+4C, the children, and finally the command. */
int ps2_func_139920(ps2_object_action_list_t *, const ps2_object_master_t *,
                    const ps2_action_queue_view_t *);
int ps2_func_139980(ps2_object_action_list_t *, const ps2_object_master_t *,
                    const ps2_object_task_t *, const ps2_object_task_t *);
int ps2_func_13C0D0(ps2_action_state_t *, const ps2_object_master_t *,
                    const ps2_action_queue_view_t *);
/* Original object vt+6C bodies: 13ABF0 RGE unit, 196A60 combat/TRIBE unit,
 * 2738A0 building base, 26EDF0 TRIBE building. All end in 267C20 and leave
 * the object's own master installed. */
int ps2_func_13ABF0(ps2_object_t *, const ps2_object_master_t *,
                    const ps2_action_queue_view_t *);
int ps2_func_196A60(ps2_object_t *, const ps2_object_master_t *,
                    const ps2_action_queue_view_t *);
int ps2_func_2738A0(ps2_object_t *, const ps2_object_master_t *,
                    const ps2_action_queue_view_t *);
int ps2_func_26EDF0(ps2_object_t *, const ps2_object_master_t *,
                    const ps2_action_queue_view_t *);

/* Complete original bodies. Native status is1/-1 except366AF0/3669F0,
 * whose genuine pool-lookup miss is0. No heap ownership is transferred.
 * Releases clear only the original allocation field, even when already0.
 * Missing services are diagnosed at their call positions, after any prior
 * mutations. An invalid foreign node is diagnosed rather than reproducing
 * 138B50's unbounded search. The original inclusive upper bounds can write
 * one past a pool; native one-past pointers are diagnosed instead.
 * Pools must describe the actual live state. */
int ps2_func_366AF0(ps2_action_pool_t *, ps2_action_state_t *);
/* Original work queries retain signed16 percentages without clamping.
 * Completed research/transform actions report100; training also treats
 * state10 as completed. Unsupported dispatcher kinds leave outputs alone. */
int ps2_func_3638E0(const ps2_action_state_t *, int16_t *, int16_t *);
int ps2_func_35E400(const ps2_action_state_t *, int16_t *, int16_t *);
int ps2_func_35CE40(const ps2_action_state_t *, int16_t *);
int ps2_func_35FF90(const ps2_action_state_t *, int16_t *);
int ps2_func_365680(const ps2_action_state_t *, int16_t *);
int ps2_func_347810(const ps2_action_state_t *, int16_t *);
int ps2_func_347880(const ps2_action_state_t *, int16_t *, int16_t *);
/* Original first-free action slot allocation. Only pool_flag changes;
 * stale action fields/methods are deliberately preserved. 366AA0 returns
 * index0..999 or -1 exhausted/diagnosed error. The pointer variants return
 * NULL exhausted/diagnosed error. 366C30 is the real tail-call alias.
 * These allocate storage, not a constructed action or executable order. */
int ps2_func_366AA0(ps2_action_pool_t *pool);
ps2_action_state_t *ps2_func_366B70(ps2_action_pool_t *pool);
ps2_action_state_t *ps2_func_366C30(ps2_action_pool_t *pool);
int ps2_func_138B50(ps2_action_node_pool_t *, ps2_action_node_t *);
int ps2_func_3669F0(ps2_object_action_pool_t *, ps2_object_action_list_t *);
int ps2_func_139580(ps2_object_action_list_t *, const ps2_action_queue_view_t *);
int ps2_func_138D10(ps2_object_action_list_t *, const ps2_action_queue_view_t *);
int ps2_func_138AB0(ps2_object_action_list_t *, const ps2_action_queue_view_t *);
int ps2_func_139E10(ps2_object_t *, const ps2_action_queue_view_t *);
/* Original1397A0: head action vt+34, or0 for an empty list. -1 diagnoses
 * a missing native slot. 13AA40 (RGE vt+B8) clears fCC via138D10 unless
 * 1397A0 is nonzero. */
int ps2_func_1397A0(const ps2_object_action_list_t *);
/* Original139860: head action pointer, or NULL for an empty list. */
ps2_action_state_t *ps2_func_139860(const ps2_object_action_list_t *);
int ps2_func_13AA40(ps2_object_t *, const ps2_action_queue_view_t *);
int ps2_func_13BF50(ps2_action_state_t *, ps2_object_t *);
int ps2_func_13C010(ps2_action_state_t *, ps2_object_t *);
/* Target lookup uses the actual game+404 world, not the owner's registry.
 * Native status is1/-1; a genuine absent/stale target writes NULL to out.
 * Type80 redirects through object+130 when present. 347BD0 only resolves
 * kinds65/6A. The two original resolver bodies are identical. */
int ps2_func_353560(ps2_action_state_t *, const ps2_object_registry_t *game_world,
                    ps2_object_t **out);
int ps2_func_3611F0(ps2_action_state_t *, const ps2_object_registry_t *game_world,
                    ps2_object_t **out);
int ps2_func_347BD0(ps2_action_state_t *, const ps2_object_registry_t *game_world,
                    ps2_object_t **out);
int ps2_func_34A500(ps2_action_state_t *, ps2_object_t *);
int ps2_func_3535E0(ps2_action_state_t *, ps2_object_t *,
                    const ps2_object_registry_t *game_world);
int ps2_func_361270(ps2_action_state_t *, ps2_object_t *,
                    const ps2_object_registry_t *game_world);
int ps2_func_35C6D0(ps2_action_state_t *, ps2_object_t *);
/* Complete pooled vt+5C switch, including genuine no-op unknown kinds.
 * This body alone does not install the pooled action class: its other
 * virtuals remain required. The world argument supplies original game+404. */
int ps2_func_346830(ps2_action_state_t *, ps2_object_t *,
                    const ps2_object_registry_t *game_world);
int ps2_func_13B820(ps2_action_state_t *, const ps2_action_queue_view_t *);
/* Genuine empty base RGE vt+24, never a fallback for derived actions. */
int ps2_func_13BD20(ps2_action_state_t *, int32_t, const ps2_action_queue_view_t *);
/* Original base action (re)initialization and the two pooled-action
 * setup bodies used by13A0A0. They never install a vptr: the action keeps
 * its existing methods. 13BA60 creates children through vt+14 (lists come
 * from view->lists, the actual global10B68F0) and stores the result even
 * when the original pool is exhausted (NULL). 34FA60/34FB10 take the
 * graphic as the original a2/a3; NULL selects owner master+A8, else +10.
 * Status is1, or -1 for diagnosed missing state/methods. */
int ps2_func_13BA60(ps2_action_state_t *, ps2_object_t *owner,
                    const ps2_action_queue_view_t *view);
ps2_object_action_list_t *ps2_func_13BAD0(ps2_action_state_t *, ps2_object_t *,
                                          ps2_object_action_pool_t *lists);
int ps2_func_13B740(ps2_action_state_t *, ps2_object_t *owner, int32_t initialize,
                    const ps2_action_queue_view_t *view);
int ps2_func_34FA60(ps2_action_state_t *, ps2_object_t *owner,
                    const struct ps2_graphic *graphic, float x, float y, float z,
                    float f44, const ps2_action_queue_view_t *view);
int ps2_func_34FB10(ps2_action_state_t *, ps2_object_t *owner, ps2_object_t *target,
                    const struct ps2_graphic *graphic, float f44,
                    const ps2_action_queue_view_t *view);
/* Genuine empty base vt+38 (returns0), with the original order arguments. */
int ps2_func_13BD40(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
/* Head-action vt+38 receives the incoming target and coordinates. A
 * nonzero result means the existing action handled the order, not "busy".
 * Empty lists return0; missing services return diagnosed -1. */
int ps2_func_1397E0(const ps2_object_action_list_t *, ps2_object_t *,
                    float, float, float, const ps2_action_queue_view_t *);
int ps2_func_13BD80(ps2_action_state_t *, int32_t, const ps2_action_queue_view_t *);
int ps2_func_13BE10(ps2_action_state_t *, const ps2_action_queue_view_t *);
/* Base vt+30 releases retired targets and delegates nonempty children to
 * their actual list vt+18; returns the original0/1 or diagnosed -1. */
int ps2_func_13BE90(ps2_action_state_t *, const ps2_action_queue_view_t *);
/* List vt+18: update the head, then vt+2C of following actions, and retire
 * the current head only when the saved head result's low byte equals1.
 * Re-reads the head after its update, retaining original callback mutations. */
int ps2_func_139370(ps2_object_action_list_t *, const ps2_action_queue_view_t *);
/* Complete pooled order-reuse switch and its direct handlers. Type80
 * redirects only the classification lookup, never the stored target.
 * Methods are borrowed real virtuals; no pooled class is installed. */
int ps2_func_3473D0(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_34DE00(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_350C90(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_352080(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_353470(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_354560(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_3590E0(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_35C410(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_35D5D0(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_35ED10(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_35F730(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_360E50(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_362A30(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
int ps2_func_364B60(ps2_action_state_t *, ps2_object_t *, float, float, float,
                    const ps2_action_queue_view_t *);
/* Kind1 movement begin/state/cleanup. Update/path execution and all
 * required owner virtuals remain separate real services, not fallbacks. */
int ps2_func_34FC50(ps2_action_state_t *, int32_t, const ps2_action_queue_view_t *);
int ps2_func_34FD10(ps2_action_state_t *, int32_t, const ps2_action_queue_view_t *);
int ps2_func_34FBD0(ps2_action_state_t *, const ps2_action_queue_view_t *);
/* Original kind1 completion predicate: target footprint or ordered point
 * compared to f44, with no height component. Returns0/1 or diagnosed -1. */
int ps2_func_350440(const ps2_action_state_t *);
/* Original first-free node scan; like the PS2 it inspects only nodes
 * 0..999 of the 4200-node pool and zeroes the chosen node. NULL when none. */
/* 139620 takes the first action out of the list without ending it (NULL when
 * there is none); 1396A0 puts it back in front. */
int ps2_func_139620(ps2_object_action_list_t *self, ps2_action_state_t **out,
                    const ps2_action_queue_view_t *view);
int ps2_func_1396A0(ps2_object_action_list_t *self, ps2_action_state_t *action,
                    const ps2_action_queue_view_t *view);
ps2_action_node_t *ps2_func_138AE0(ps2_action_node_pool_t *nodes);
/* Original list push: owner state>=3 releases the action (366AF0) and calls
 * its vt+68; otherwise pushes a fresh node at the head and calls vt+24(1).
 * Returns the virtual's status; exhausted node scan is diagnosed (the PS2
 * would store through NULL). */
int ps2_func_139430(ps2_object_action_list_t *list, ps2_action_state_t *action,
                    const ps2_action_queue_view_t *view);
/* Original RGE unit vt+310: 138D10(fCC) then, for a non-NULL action,
 * 139430(fCC, action). */
int ps2_func_13A9D0(ps2_object_t *self, ps2_action_state_t *action,
                    const ps2_action_queue_view_t *view);
/* What 139EA0 and 32DA90 do to look: the task of one kind, or of any with -1,
 * that a unit with this master has for the target, or else another master of
 * the same worker (+CE). 1 with *task, 0 without, -1. */
int ps2_action_find_task(ps2_object_t *self, const ps2_object_master_t *master,
                         ps2_object_t *target, int32_t kind, float x, float y,
                         const ps2_action_queue_view_t *view, ps2_object_task_t **task);
/* Original unit vt+AC 139EA0: the kind of task an order would start, -1 for
 * none, and the range it needs. Unlike 13AE00 it never changes the master. */
int ps2_func_139EA0(ps2_object_t *self, ps2_object_t *target, float x, float y,
                    const ps2_action_queue_view_t *view,
                    int (*range_124)(ps2_object_t *, float *), int32_t *kind, float *range);
/* Original RGE unit vt+318 13AE00: select a task from the master's task
 * list (kind -1, mode0) for target at x/y; when none matches and master
 * +CE is set, scan the owner's masters with the same class/type/+CE and
 * switch to the first one with a task through vt+68 (villager job change).
 * *task is NULL when nothing matched. 1 or -1 diagnosed. */
int ps2_func_13AE00(ps2_object_t *self, ps2_object_t *target, float x, float y,
                    const ps2_action_queue_view_t *view, ps2_object_task_t **task);
/* Original RGE unit order body: returns0 (also target==self), 1 when the
 * current head action's vt+38 is nonzero, or -1 diagnosed. Allocates a
 * pooled action (34FB10 for a target, else 34FA60 at x/y/z), updates the
 * fC8 behavior state via147180/1471B0/14BD90, queues through self vt+310
 * and increments fC5. 279430 is the building B0 wrapper (26AD60 0x400). */
int ps2_func_13A0A0(ps2_object_t *self, ps2_object_t *target, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_279430(ps2_object_t *self, ps2_object_t *target, float x, float y, float z,
                    const ps2_action_queue_view_t *view);

/* Base action vt+20 (kind), vt+3C (always0) and vt+54: target_id<0 is
 * NULL, else 332E60 in the owner object's player world. */
int ps2_func_13BD10(const ps2_action_state_t *self, int16_t *kind);
int ps2_func_13BD50(ps2_action_state_t *self, ps2_object_t *target, float x, float y, float z);
int ps2_func_13C470(const ps2_action_state_t *self, ps2_object_t **target);
/* Head-action helpers: 1398F0 head command (NULL when empty), 139820 head
 * vt+3C (0 when empty) and 139720 nonempty test. */
int ps2_func_1398F0(const ps2_object_action_list_t *self, const ps2_object_task_t **command);
int ps2_func_139820(const ps2_object_action_list_t *self, ps2_object_t *target,
                    float x, float y, float z);
int ps2_func_139720(const ps2_object_action_list_t *self);
/* Pooled action-list vt+10: signed list kind1/2 selects the bound 138F90 /
 * 27FF20 body; other kinds produce the original NULL (status0). */
int ps2_func_366E20(ps2_object_action_list_t *self, const ps2_object_task_t *task,
                    ps2_object_t *target, float x, float y, float z,
                    const ps2_action_queue_view_t *view, ps2_action_state_t **result);
/* Original unit order-by-task body. target==self is a no-op. Selects through
 * master tasks vt+0C (mode0). A NULL/kind7 task with master fCE may switch to
 * a same class/type/fCE player master whose list yields a different f06
 * (self vt+68; the last foreign result is kept as in the original). A NULL
 * task with kind!=-1 stops. A head action already running that task and
 * accepting vt+3C, or a kind9 head targeting target and accepting vt+3C,
 * only refreshes the order through vt+31C. Otherwise fCC vt+10 creates the
 * action, which is ordered (vt+31C with its kind) and queued (vt+310); with
 * no action, a moving master (speed>0) orders kind1 and calls vt+B0.
 * The original a2 is unused and omitted. Status1, or -1 diagnosed. */
/* Original order-state setters: RGE13B0B0 maps kind to the fC8 state's
 * 147180/1471B0 codes (unknown kinds use -1/-1), sets the target (14BD90),
 * snapshots self/target vt+220 positions through151490 (a missing target
 * uses x/z/y from the arguments) and resets via14BEF0. TRIBE279910 handles
 * kinds7A/84/87/88/95 with its own codes and calls14BD90 twice; others
 * delegate to13B0B0. NULL fC8 is a no-op. */
int ps2_func_13B0B0(ps2_object_t *self, int16_t kind, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view);
int ps2_func_279910(ps2_object_t *self, int16_t kind, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view);
int ps2_func_13A280(ps2_object_t *self, ps2_object_t *target, int32_t kind,
                    float x, float y, float z, const ps2_action_queue_view_t *view);

#endif
