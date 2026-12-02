#ifndef AOE2DC_PS2_TRIBE_H
#define AOE2DC_PS2_TRIBE_H

#include "ps2_object.h"
#include "ps2_behavior.h"

/* Borrowed interfaces to the actual global application/panels. These are
 * not application classes or replacement vtables. A getter returning NULL
 * is the original absent-panel case; an absent callback is an error. */
typedef struct {
    void *self;
    int (*refresh)(void *self, int32_t mode); /* panel vt+0x28 */
} ps2_tribe_panel_view_t;

typedef struct ps2_tribe_app_view {
    void *self;
    const ps2_tribe_panel_view_t *(*get_panel38)(void *self); /* app vt+0x38 */
    const ps2_tribe_panel_view_t *(*get_panel3C)(void *self); /* app vt+0x3C */
    int (*notify)(void *self, int32_t event, int32_t argument,
                    int32_t a3, int32_t t0, int32_t t1); /* app vt+0x44 */
} ps2_tribe_app_view_t;

/* Extra live player fields, indexed by the actual world+54 slot, not by
 * player number. The caller owns these fields and the diplomacy bytes. */
typedef struct {
    int32_t shared_los;                 /* player+0xC54 */
    const uint8_t *diplomacy;           /* player+0xBD8 */
    size_t diplomacy_count;             /* native bounds */
    uint32_t indirect_mask;             /* player+0xC2C */
    uint32_t indirect[PS2_PLAYER_RELATION_COUNT]; /* player+0xC30 */
} ps2_tribe_player_fields_t;

typedef struct ps2_tribe_resource_view {
    ps2_tribe_player_fields_t *players;  /* borrowed extra fields */
    size_t player_count;
    const ps2_tribe_app_view_t *app;     /* actual global gp-0x7640 services */
} ps2_tribe_resource_view_t;

/* Complete original bodies, with explicit borrowed service views rather
 * than fabricated TRIBE/world/application classes. No vtable is installed.
 * The full mode word matters before the original low-byte comparison:
 * callers must not route this through a uint8_t-mode adapter.
 * 1=completed; -1=diagnosed missing/invalid service, possibly after changes.
 * 3330A0 accepts an absent Gaia slot, but active slots 1..count-1 must exist.
 * Its recomputation precedes the base resource update in 2E2A00.
 * The owner must keep view->app bound to the actual global application.
 * If a callback changes that global, update view->app with it: the next
 * getter/notification reloads the binding, as the original reloads gp-7640.
 * Missing app/getters are diagnosed at their original call positions,
 * after mask changes, not as a precondition for changing masks. */
int ps2_func_3330A0(ps2_object_registry_t *world,
                    const ps2_tribe_resource_view_t *view);
int ps2_func_2E2A00(ps2_object_player_t *self,
                    const ps2_tribe_resource_view_t *view,
                    int16_t id, float amount, uint32_t mode);
/* Original TRIBE player vt+7C adapter. Requires the actual borrowed view
 * at self->tribe_resources; installs no partial class/vtable. */
int ps2_tribe_add_resource(ps2_object_player_t *self, int16_t id,
                            float amount, uint32_t mode);

/* Live, borrowed AI subfields used by 283F70. These are not AI classes,
 * constructors or vtables, and do not implement AI vt+48/vt+4C. The owner
 * keeps list links, sentinels, backing arrays and backpointers bound to
 * the actual AI. No node/array ownership is transferred. */
typedef struct ps2_tribe_build_item {
    int32_t master_id;                    /* item+04 */
    int32_t object_id;                    /* item+08 */
    struct ps2_tribe_build_item *next;     /* item+6C */
    struct ps2_tribe_build_item *prev;     /* item+70 */
    int32_t f80;                         /* item+80 */
    int32_t attempts, pending, completed; /* item+94/+A0/+A4 */
} ps2_tribe_build_item_t;

typedef struct ps2_tribe_con_item {
    int32_t master_id;                /* item+04 */
    float x, y;                      /* item+10/+14 */
    struct ps2_tribe_con_item *next;   /* item+6C */
    int32_t state;                   /* item+78 */
} ps2_tribe_con_item_t;

typedef struct {
    int32_t master_id;                /* entry+00, -1 is an unused slot */
    uint8_t state, x, y, reserved;    /* entry+04..07; reserved untouched */
} ps2_tribe_ai_location_t;            /* original stride8 */

typedef struct {
    ps2_tribe_ai_location_t *items;    /* InfAI+9C38 inline array */
    int32_t count;                    /* InfAI+1C8C, original signed bound */
    size_t capacity;                  /* native backing-array bound */
} ps2_tribe_ai_location_view_t;

typedef struct {
    const ps2_tribe_con_item_t *sentinel; /* ConAI+1CC; next is ConAI+238 */
    ps2_tribe_ai_location_view_t *locations; /* ConAI+7D0 -> AI+3624 */
} ps2_tribe_con_view_t;

typedef struct {
    const ps2_tribe_con_view_t *construction; /* actual owning AI+2BC8 */
    int32_t *f1F05C;                  /* actual owning AI+1F05C */
} ps2_tribe_ai_owner_view_t;

typedef struct {
    ps2_tribe_build_item_t *sentinel; /* BuildAI+AC; next is BuildAI+118 */
    const ps2_tribe_ai_owner_view_t *owner; /* BuildAI+28A4 backpointer */
} ps2_tribe_build_view_t;

typedef struct {
    int32_t *items;                   /* MainAI+B0 */
    int32_t count, limit;             /* MainAI+B4/+BC */
    size_t capacity;                  /* native backing-array bound */
} ps2_tribe_ai_ids_view_t;

/* Complete original nonvirtual bodies, including construction notification,
 * location-table updates and build-item state changes. 283F70 returns
 * original 0/1, or -1 for a diagnosed missing/invalid native binding.
 * The void original 285480/29DA50 bodies return native status 1/-1.
 * Errors can follow earlier original mutations; no rollback is invented.
 * These are the nonvirtual BuildAI/ConAI prerequisites; complete player and
 * concrete TRIBE MainAI registration bodies are declared below. */
int ps2_func_297AE0(const ps2_object_t *object);
int ps2_func_29DA50(ps2_tribe_ai_location_view_t *self, int32_t master_id,
                    uint32_t x, uint32_t y, int32_t state);
int ps2_func_285480(const ps2_tribe_con_view_t *self,
                    const ps2_object_t *object, int32_t state);
int ps2_func_283F70(const ps2_tribe_build_view_t *self,
                    const ps2_object_t *object, int32_t skip_build_list);
/* Complete BuildAI removal body and MainAI membership bodies. Removal
 * unlinks without freeing; its original result is always 1. 144B70 scans
 * and shifts limit (not count), including stale trailing entries. */
int ps2_func_284310(const ps2_tribe_build_view_t *self, int32_t object_id);
int ps2_func_144AC0(ps2_tribe_ai_ids_view_t *self, const ps2_object_t *object);
int ps2_func_144B70(ps2_tribe_ai_ids_view_t *self, int32_t object_id);

/* Queries borrow the same C8 slot/state used by the original order setters. */
typedef ps2_behavior_state_t ps2_tribe_order_fields_t;
typedef ps2_behavior_slot_t ps2_tribe_order_head_t;

typedef struct ps2_tribe_query_view ps2_tribe_query_view_t;
struct ps2_tribe_query_view {
    ps2_object_player_t *player; /* MainAI+AC, actual owner/world lookup */
    ps2_tribe_ai_ids_view_t *ids;
    /* Actual object's vt+164, not an installed replacement object table. */
    int (*get_order)(const ps2_object_t *, const ps2_tribe_order_head_t **);
    /* Actual AI vt+58. Bind only the real implementation of that class. */
    int (*match_resource)(const ps2_tribe_query_view_t *, int32_t, int32_t, int *);
    int32_t (*resource_class)(int32_t); /* Actual AI vt+54; TRIBE is 2A5F70. */
};

typedef struct {
    int32_t object_id, master_id, unit_class, order_kind, resource;
    int32_t order_f4A, order_f4C, state, max_carried;
} ps2_tribe_query_filter_t;

/* Original concrete object services; the owner chooses the actual class's
 * implementation. 1392B0 requires object->fC8 to be its actual native order
 * head, not an arbitrary PS2 address. Base RGE's 144D00 genuinely returns
 * NULL. Cached-position 13B360 returns original x/z/y field order. */
int ps2_func_1392B0(const ps2_object_t *, const ps2_tribe_order_head_t **);
int ps2_func_144D00(const ps2_object_t *, const ps2_tribe_order_head_t **);
int ps2_func_26A9E0(const ps2_object_t *, ps2_object_vector_t *);
int ps2_func_2690D0(const ps2_object_t *, const ps2_object_t *, float *);
int ps2_func_2690E0(const ps2_object_t *, const ps2_object_t *,
                    float x, float y, float *);
/* Original point-to-footprint distance, ignoring the height argument.
 * Negative margins clamp to zero; NaN distance is not clamped away. */
int ps2_func_269190(const ps2_object_t *, float x, float y, float z, float *);
/* Complete original squared point-to-footprint distance (no sqrt). */
int ps2_func_269220(const ps2_object_t *, float x, float y, float z, float *);
int ps2_func_144D20(const ps2_tribe_query_view_t *,
                    const ps2_tribe_query_filter_t *, ps2_object_t **);
int ps2_func_2A5F70(int32_t resource);
int ps2_func_2A6000(const ps2_tribe_query_view_t *,
                    int32_t object_id, int32_t resource, int *result);

enum {
    PS2_TRIBE_TAC_B4, PS2_TRIBE_TAC_D4, PS2_TRIBE_TAC_154, PS2_TRIBE_TAC_F4,
    PS2_TRIBE_TAC_124, PS2_TRIBE_TAC_134, PS2_TRIBE_TAC_104, PS2_TRIBE_TAC_114,
    PS2_TRIBE_TAC_LIST_COUNT
};
typedef struct {
    ps2_tribe_ai_ids_view_t *ids[PS2_TRIBE_TAC_LIST_COUNT];
    const ps2_tribe_query_view_t *main_ai; /* TacAI+B0 */
    const int32_t *f980; /* actual strategic_numbers[74], not a second copy */
    ps2_object_vector_t fEFC; /* TacAI+EFC/+F00/+F04 */
    int (*get_position)(const ps2_object_t *, ps2_object_vector_t *); /* object vt+220 */
} ps2_tribe_tactical_registration_view_t;

/* Complete original TacAI registration body. Object virtual boundaries are
 * borrowed explicitly and diagnosed at the original call position. No AI
 * constructor, inferred class binding, or partial AI vtable is installed. */
int ps2_func_2B0D70(ps2_tribe_tactical_registration_view_t *,
                    const ps2_object_t *);

typedef struct {
    int32_t words[6]; /* TacAI+164, stride24; removal copies only words0..4. */
} ps2_tribe_tactical_record_t;
typedef struct ps2_tribe_tactical_group ps2_tribe_tactical_group_t;
struct ps2_tribe_tactical_group {
    ps2_tribe_tactical_group_t *next, *prev; /* +28/+2C */
    int32_t id; /* +30 */
    int32_t members[40]; /* +3C */
    int32_t count; /* +DC */
    void *name_heap; /* label(+4)+C; freed by original 1FE020 */
    uint8_t name_f20, name_f21; /* label(+4)+20/+21 */
};
typedef struct {
    ps2_tribe_tactical_registration_view_t *registration;
    ps2_tribe_ai_ids_view_t *fC4;
    ps2_tribe_tactical_record_t *records; /* exactly 50 records */
    size_t records_capacity;
    int32_t fC14;
    int32_t *fC90;
    size_t fC90_capacity;
    ps2_tribe_tactical_group_t *group_sentinel; /* +614; next is +63C */
    int32_t fC20;
} ps2_tribe_tactical_removal_view_t;

int ps2_func_144D10(const ps2_tribe_query_view_t *, int32_t, ps2_object_t **);
int ps2_func_2BEDE0(ps2_tribe_tactical_removal_view_t *, int32_t,
                    ps2_tribe_tactical_record_t **);
int ps2_func_2BEF50(ps2_tribe_tactical_removal_view_t *, int32_t);
int ps2_func_2BBCD0(ps2_tribe_tactical_removal_view_t *, int32_t);
int ps2_func_2AC2B0(const ps2_tribe_tactical_group_t *, int32_t);
int ps2_func_2ABFA0(ps2_tribe_tactical_group_t *, int32_t);
int ps2_func_2BE490(ps2_tribe_tactical_removal_view_t *, int32_t,
                    ps2_tribe_tactical_group_t **);
int ps2_func_2BDE20(ps2_tribe_tactical_removal_view_t *, int32_t);
int ps2_func_2BE410(ps2_tribe_tactical_removal_view_t *, int32_t);
int ps2_func_2B14C0(ps2_tribe_tactical_removal_view_t *, int32_t);

typedef struct {
    int32_t id, score, associated_id, f0C;
    uint8_t f10, disabled, distance, resource, x, y, f16, reserved;
} ps2_tribe_resource_record_t;
typedef struct {
    ps2_tribe_resource_record_t *items; /* InfAI+199A8+4*kind */
    int32_t count, limit, minimum, best_id; /* +300/+310/+360/+370 */
    size_t capacity;
    ps2_tribe_resource_record_t *inline_items;
    size_t inline_capacity;
} ps2_tribe_resource_records_view_t;
typedef struct {
    int32_t id;
    uint8_t preserved[30];
    uint8_t owner, reserved; /* stride36; owner+22 */
} ps2_tribe_info_object_record_t;
typedef struct {
    const ps2_tribe_query_view_t *main_ai; /* InfAI+BC */
    const ps2_object_registry_t *const *game_world; /* actual global app+404 */
    const ps2_object_region_view_t *region;
    ps2_tribe_ai_ids_view_t *known_objects, *buildings; /* +9BB0/+9BC0 */
    ps2_tribe_info_object_record_t *objects; /* +1CE0 */
    int32_t object_count; /* +274 */
    size_t objects_capacity;
    int32_t *master_counts; /* +10D0 */
    size_t master_counts_capacity;
    int32_t f1C88, f1CBC, f1CC0, f1CC4;
    ps2_tribe_resource_records_view_t resources[4];
    const int32_t *strategic_numbers; /* actual TacAI+858 */
    size_t strategic_numbers_capacity;
} ps2_tribe_info_registration_view_t;

int ps2_func_296E80(ps2_tribe_info_registration_view_t *, int32_t,
                    ps2_tribe_info_object_record_t **);
int ps2_func_297BD0(const ps2_object_t *);
int ps2_func_2B61F0(const int32_t *, size_t, int32_t index, int32_t *);
int32_t ps2_func_29F9D0(float);
int ps2_func_29F260(ps2_tribe_info_registration_view_t *, ps2_object_t *,
                    int32_t allow_tc, int32_t *associated_id, float *distance);
int ps2_func_29F740(ps2_tribe_info_registration_view_t *, int32_t resource);
int ps2_func_29EC20(ps2_tribe_info_registration_view_t *, ps2_object_t *);
int ps2_func_29A690(ps2_tribe_info_registration_view_t *, ps2_object_t *);
int ps2_func_29A960(ps2_tribe_info_registration_view_t *, int32_t object_id);

typedef struct {
    ps2_tribe_ai_ids_view_t *ids;
    ps2_tribe_tactical_registration_view_t *tactical;
    ps2_tribe_tactical_removal_view_t *tactical_removal;
    ps2_tribe_info_registration_view_t *info;
    ps2_tribe_build_view_t *build;
} ps2_tribe_main_registration_view_t;
int ps2_func_2A5EA0(ps2_tribe_main_registration_view_t *, ps2_object_t *);
int ps2_func_2A5F10(ps2_tribe_main_registration_view_t *, int32_t object_id);

typedef struct {
    ps2_object_player_t *player;
    ps2_tribe_main_registration_view_t *ai; /* actual player+1B6C, NULL iff absent */
    ps2_object_linked_list_t *f26AC, *f26B0;
    int (*ai_add)(ps2_tribe_main_registration_view_t *, ps2_object_t *); /* actual AI vt+48 */
    int (*ai_remove)(ps2_tribe_main_registration_view_t *, int32_t); /* actual AI vt+4C */
} ps2_tribe_player_registration_view_t;

/* Original TRIBE player methods, borrowing actual AI/member-list state.
 * The concrete TRIBE AI targets are 2A5EA0/2A5F10, not the base MainAI's
 * empty virtual slots. Native failures retain preceding original mutations.
 * These services do not install a player/AI class or manufacture an AI. */
int ps2_func_2E14C0(ps2_tribe_player_registration_view_t *, ps2_object_t *,
                    uint8_t flag1, uint8_t flag4);
int ps2_func_2E15D0(ps2_tribe_player_registration_view_t *, ps2_object_t *,
                    uint8_t flag1, uint8_t flag4, int16_t index);

/* Complete TRIBE task-list vt+0C 305F30 (task-list methods select slot).
 * Mode1/kind3 targets try garrison (task3/3 gated by the redirected
 * building's f1A8 class mask; actual vt+36C work 0x7C/0x7D yields NULL);
 * kind3 needs a class0x14 target and mode2 selects nothing. A type0x50
 * target redirects through f130, then the original special blocks run in
 * order: relic0x87, resources[95] 2.0/3.0 siege (0x87/0x7A, vt+20),
 * carried-resource deposits, construction0x65, farm (actor vt+DC),
 * class0x14, 0x6F, repair0x6A, then monk/class0x35/0xD/0x252 blocks;
 * otherwise base2CC2A0 with kind -1, mode0. Returns1 *result, 0 NULL, or
 * diagnosed -1 where the original dereferences missing state (e.g. a NULL
 * actor past the mode2 return). No class/vtable is installed. */
int ps2_func_305F30(const ps2_object_task_list_t *self, ps2_object_t *actor,
                    const ps2_object_master_t *master, ps2_object_t *target,
                    int32_t kind, int32_t mode, float x, float y,
                    const ps2_terrain_map_view_t *terrain, ps2_object_task_t **result);

struct ps2_tracker;
typedef struct ps2_tribe_master_change_view {
    struct ps2_tracker *tracker;          /* actual global gp-0x72B0 */
    const ps2_object_registry_t *world;   /* gp-0x72B4 = world+B0 object table */
    /* Borrowed base unit master change 139DE0 (not implemented here). */
    int (*base_change_master)(ps2_object_t *, const ps2_object_master_t *,
                              const struct ps2_action_queue_view *);
    const struct ps2_action_queue_view *base_view;
} ps2_tribe_master_change_view_t;

/* Complete TRIBE unit vt+68 195130. With id>=0, removes the object's
 * tracker entries (old master class, old +F4 mask, tiles from x/y via
 * 123350) through 3278E0; calls base 139DE0(self, master) (return ignored
 * as originally, native negative = -1); then, if id>=0, re-adds them with
 * the new master class and current +F4. Returns 1 or diagnosed -1. */
int ps2_func_195130(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_tribe_master_change_view_t *view);

#endif
