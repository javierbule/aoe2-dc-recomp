#ifndef AOE2DC_PS2_OBJECT_H
#define AOE2DC_PS2_OBJECT_H

#include <stddef.h>
#include <stdint.h>
#include "genie_data.h"
#include "ps2_scenario.h"
#include "ps2_spatial.h"
#include "ps2_path.h"
#include "ps2_behavior.h"
#include "ps2_sound.h"

/* Native interfaces for SLES-50282 object dispatch. Offsets below identify
 * the original fields, not the layout of these pointer-safe native structs.
 * These interfaces do not install complete classes or the game loop. */
typedef struct ps2_object ps2_object_t;
typedef struct ps2_object_master ps2_object_master_t;
typedef struct ps2_object_player ps2_object_player_t;
typedef struct ps2_object_pool ps2_object_pool_t;
typedef struct ps2_object_registry ps2_object_registry_t;
typedef struct ps2_object_action_list ps2_object_action_list_t;
typedef struct ps2_object_action_pool ps2_object_action_pool_t;
struct ps2_graphic;
struct ps2_sprite_list;
struct ps2_sprite_creation_view;
struct ps2_graphic_sound_view;
struct ps2_object_graphic_view;
struct ps2_object_damage_view;
struct ps2_object_owner_change_view;
struct ps2_object_derived_motion_view;
struct ps2_object_selection;
struct ps2_object_index;
struct ps2_object_reference_list;
struct ps2_action_node;
struct ps2_action_queue_view;
struct ps2_action_state;
struct ps2_tribe_resource_view;
struct ps2_technology_view;
struct ps2_group_view;
struct ps2_object_destruction_view;
struct ps2_object_master_methods;
struct ps2_technology_attack;
struct ps2_object_point_query_view;
struct ps2_terrain_placement;
struct ps2_terrain_update_view;

typedef struct {
    uint8_t id;                         /* original color+0x18 */
} ps2_object_color_t;

typedef struct {
    float x, y, z;
} ps2_object_vector_t;

typedef struct {
    int (*add)(ps2_object_player_t *self, ps2_object_t *object,
               uint8_t flag1, uint8_t flag4);           /* vt+0x110 */
    int (*remove)(ps2_object_player_t *self, ps2_object_t *object,
                  uint8_t flag1, uint8_t flag4, int16_t index); /* vt+0x114 */
    int (*add_resource)(ps2_object_player_t *self, int16_t id,
                        float amount, uint32_t mode);   /* vt+0x7C, full original word */
    int (*notify_tile)(const ps2_object_player_t *self, int32_t x, int32_t y); /* vt+0x58 */
    int (*is_ally)(const ps2_object_player_t *self, int32_t player); /* vt+0x24, 0/1 or diagnosed -1 */
    int (*is_enemy)(const ps2_object_player_t *self, int32_t player); /* vt+0x20, 0/1 or diagnosed -1 */
    int (*notify_event)(ps2_object_player_t *self, int32_t sender, int32_t target,
                         int32_t event, int32_t value0, int32_t value1,
                         int32_t value2);              /* vt+0x118, native status */
    /* TRIBE-only vt+0x158 (2E1870); the RGE player table has no such slot. */
    int (*notify_location)(ps2_object_player_t *self, int32_t event, int32_t a2,
                           int32_t a3, int32_t value, int32_t t1, float x, float y);
    int (*upgrade)(ps2_object_player_t *self, int16_t from_id, int16_t to_id); /* vt+0xA0 */
} ps2_object_player_vtable_t;

/* RGE vt+58 really is the empty 137E90 body. Never use it for TRIBE,
 * whose original tables select the actual AI notification 2E6EA0. */
int ps2_func_137E90(const ps2_object_player_t *self, int32_t x, int32_t y);
/* RGE vt+118 is the actual empty147FC0; TRIBE uses2E2050 instead. */
int ps2_func_147FC0(ps2_object_player_t *self, int32_t sender, int32_t target,
                     int32_t event, int32_t value0, int32_t value1, int32_t value2);

typedef struct {
    int (*add)(ps2_object_registry_t *self, ps2_object_t *object); /* vt+0x98 */
    int (*remove)(ps2_object_registry_t *self, int32_t id);       /* vt+0x9C */
} ps2_object_registry_vtable_t;

typedef struct {
    ps2_object_t **items;       /* +0x00 */
    int16_t count, capacity;    /* +0x04, +0x06 */
    uint8_t frozen;            /* +0x08, removal suppressed during clearing */
} ps2_object_list_t;

typedef struct ps2_object_node {
    ps2_object_t *object;          /* node+0x00 */
    struct ps2_object_node *next;  /* node+0x04 */
    struct ps2_object_node *prev;  /* node+0x08 */
} ps2_object_node_t;

typedef struct {
    int16_t count;                /* list+0x00 */
    ps2_object_node_t *head;       /* list+0x04 */
} ps2_object_linked_list_t;

enum { PS2_OBJECT_FOOTPRINT_CAPACITY = 200 };
typedef struct {
    ps2_object_player_t *owner; /* original list+0x00 */
    ps2_object_t *objects[PS2_OBJECT_FOOTPRINT_CAPACITY]; /* +0x04 */
    const uint32_t *cells[PS2_OBJECT_FOOTPRINT_CAPACITY]; /* +0x324 */
    uint32_t cell_words[PS2_OBJECT_FOOTPRINT_CAPACITY];  /* +0x644 */
    int16_t ids[PS2_OBJECT_FOOTPRINT_CAPACITY];          /* +0x964 */
    int16_t capacity, count; /* +0xAF4/+0xAF6 */
} ps2_object_footprint_list_t;

enum { PS2_OBJECT_MASTER_LIMIT = 750, PS2_OBJECT_CLASS_LIMIT = 100 };

typedef struct {
    int16_t by_id[PS2_OBJECT_MASTER_LIMIT];
    int16_t by_class[PS2_OBJECT_CLASS_LIMIT];
    int16_t train_other, train_118;
} ps2_object_counts_t;

typedef struct {
    int16_t id;                /* master+0x5A + 2*i */
    float amount;              /* master+0x60 + 4*i */
    uint8_t mode;              /* master+0x70 + i */
} ps2_object_storage_t;

typedef struct {
    int16_t id, count;         /* building+0x150 entry, original stride4 */
} ps2_object_production_t;

typedef struct {
    int16_t id, amount;        /* master+0x12C/+0x12E + 6*i */
    uint8_t mode;             /* master+0x130 + 6*i */
} ps2_object_cost_t;

typedef struct {
    ps2_map_objects_t *map_objects;     /* actual game+404 -> world+3C services */
    ps2_obstruction_view_t *obstructions; /* actual global gp-757C */
    float limit_x, limit_y;             /* owner's map+8E98/+8E9C */
    int16_t scale_x, scale_y;           /* owner's map+8EB4/+8EB2 */
} ps2_object_motion_view_t;

typedef struct {
    int (*set_state)(ps2_object_t *self, int32_t state);  /* vt+0x70, native status */
    int (*state7)(ps2_object_t *self);                   /* vt+0x7C, native status */
    int (*state3)(ps2_object_t *self);                   /* vt+0x80, native status */
    void (*set_angle)(ps2_object_t *self, float angle);  /* vt+0xC4 */
    void (*destroy)(ps2_object_t *self, int mode);       /* vt+0x14 */
    void (*recycle)(ps2_object_t *self);                 /* vt+0x398 */
    void (*initialize)(ps2_object_t *self, const ps2_object_master_t *master,
                       ps2_object_player_t *owner, int mode,
                       float x, float y, float z);     /* vt+0x0C */
    int (*set_elevation)(ps2_object_t *self, float elevation,
                         float *result);              /* vt+0x48 */
    int (*reveal)(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode); /* vt+0xF4 */
    int (*remove_vision)(const ps2_object_t *self, ps2_object_player_t *player,
                          int32_t rectangle, int32_t range, int32_t mode); /* vt+0xF8 */
    int (*speed)(const ps2_object_t *self, float *speed); /* vt+0x114 */
    int (*refresh_heading)(ps2_object_t *self,
                            const struct ps2_sprite_creation_view *sprites); /* vt+0x2E8 */
    int (*set_graphic)(ps2_object_t *self, const struct ps2_object_graphic_view *view,
                        const struct ps2_graphic *graphic); /* vt+0x4C */
    int (*move)(ps2_object_t *self, const struct ps2_object_derived_motion_view *view,
                 float x, float y, float z, float *height); /* vt+0x44, native dispatch view */
    struct ps2_sprite_list *(*create_sprites)(ps2_object_t *self); /* vt+0x2D0 */
    int (*clear_vectors)(ps2_object_t *self);            /* vt+0x1EC */
    ps2_object_action_list_t *(*create_actions)(ps2_object_t *self,
                                                ps2_object_action_pool_t *pool); /* vt+0x324 */
    int (*create_behavior)(ps2_object_t *self, ps2_behavior_pool_t *pool,
                            ps2_path_pools_t *paths,
                            ps2_behavior_point_pool_t *points); /* vt+0x374 */
    int (*detach)(ps2_object_t *self);                  /* vt+0xE8 */
    int (*remove_attachment)(ps2_object_t *self, ps2_object_t *child); /* vt+0xF0 */
    int (*visibility_teardown)(ps2_object_t *self);      /* vt+0x74 */
    int (*cache_footprint)(ps2_object_t *self);          /* vt+0x78 */
    int (*initialize_ghost)(ps2_object_t *self, const ps2_object_master_t *master,
                             ps2_object_player_t *owner, int32_t enabled,
                             ps2_object_t *source, float x, float y, float z); /* vt+0x2DC */
    int (*refresh_ghosts)(ps2_object_t *self);           /* vt+0x2E0 */
    int (*leave_group)(ps2_object_t *self);             /* vt+0x23C */
    int (*delete_object)(ps2_object_t *self,
                          const struct ps2_object_destruction_view *view,
                          int32_t mode);               /* vt+0x08, NOT vt+0x14 */
    int (*add_reference)(ps2_object_t *self, ps2_object_t *source,
                          int16_t kind, int32_t mode); /* vt+0xD0 */
    int (*remove_reference)(ps2_object_t *self, ps2_object_t *source); /* vt+0xD4 */
    int (*set_resource)(ps2_object_t *self, int16_t id, float amount); /* vt+0x90 */
    int (*remove_storage)(ps2_object_t *self);           /* vt+0x384 */
    int (*ignore_obstruction)(const ps2_object_t *self, int32_t player); /* vt+0x2C0, 0/1 or diagnosed -1 */
    int (*diplomacy_changed)(ps2_object_t *self, int32_t player,
                              uint8_t stance);       /* vt+0xA4 */
    int (*can_occupy)(const ps2_object_t *self,
                       const struct ps2_object_point_query_view *view,
                       float x, float y);             /* vt+0x12C, 0/1 or diagnosed -1 */
    int (*get_behavior)(const ps2_object_t *self,
                         ps2_behavior_slot_t **slot);  /* vt+0x164, 1 or diagnosed -1 */
    int (*queue_action)(ps2_object_t *self, struct ps2_action_state *action,
                        const struct ps2_action_queue_view *view); /* vt+0x310 */
    int (*stop_motion)(ps2_object_t *self, ps2_path_pools_t *paths); /* vt+0x274 */
    int (*set_motion_258)(ps2_object_t *self, ps2_path_pools_t *paths,
                          float value);               /* vt+0x258 */
    int (*set_motion_260)(ps2_object_t *self, ps2_path_pools_t *paths,
                          float value);               /* vt+0x260 */
    int (*set_motion_flag)(ps2_object_t *self, int32_t enabled); /* vt+0x144, full-word flag 0x40 */
    int (*change_master)(ps2_object_t *self, const ps2_object_master_t *master,
                         const struct ps2_action_queue_view *view); /* vt+0x68 */
    int (*upgrade_master)(ps2_object_t *self, const ps2_object_master_t *master,
                          const struct ps2_action_queue_view *view); /* vt+0x6C */
    int (*set_order)(ps2_object_t *self, int16_t kind, ps2_object_t *target,
                     float x, float y, float z,
                     const struct ps2_action_queue_view *view); /* vt+0x31C */
    int (*default_order)(ps2_object_t *self, ps2_object_t *target, float x, float y, float z,
                         const struct ps2_action_queue_view *view); /* vt+0xB0 */
    int (*notify_event)(ps2_object_t *self, int32_t sender, int32_t target,
                         int32_t event, int32_t value0, int32_t value1,
                         int32_t value2);              /* vt+0x168, native status */
    int (*get_position)(const ps2_object_t *self,
                          ps2_object_vector_t *position); /* vt+0x220, cached x/z/y */
    int (*is_moving)(const ps2_object_t *self);          /* vt+0x270, 0/1 or diagnosed -1 */
    int (*is_path_ignored)(const ps2_object_t *self);    /* vt+0x148, low byte used by1FF060 */
    int (*get_action_state)(const ps2_object_t *self, uint8_t *state); /* vt+0x14C */
    int (*terrain_speed)(const ps2_object_t *self, int32_t terrain, float *speed); /* vt+0x28C */
    int (*set_motion_orientation)(ps2_object_t *self, const ps2_object_vector_t *direction,
        const float axis[3], const struct ps2_sprite_creation_view *sprites,
        float scratch[3]);                             /* vt+0x240 */
    int (*rotate_motion)(ps2_object_t *self, float angle, const float axis[3],
        const float half_sine[2048], const struct ps2_sprite_creation_view *sprites,
        float scratch[3]);                             /* vt+0x26C */
    int (*desired_direction)(const ps2_object_t *self, const float current[3],
        const float goal[3], float out[3], float scratch[3]); /* vt+0x290 */
    int (*motion_step_status)(const ps2_object_t *self, const float goal[3],
        const float current[3], const float point[3], float scratch[3]); /* vt+0x298 */
    int (*motion_step_point)(float out[3], const ps2_object_t *self, float step,
        const float direction[3], float scratch[3]);      /* vt+0x2A0 */
    int (*motion_priority)(const ps2_object_t *self, int32_t *priority); /* vt+0x27C */
    int (*set_motion_wait)(ps2_object_t *self, float wait); /* vt+0x280 */
    int (*motion_object_id)(const ps2_object_t *self, int32_t *id); /* vt+0x284 */
    int (*motion_member_id)(const ps2_object_t *self, int32_t index,
        int32_t *id);                                    /* vt+0x2C4 */
    int (*motion_speed_candidate)(const ps2_object_t *self, float base,
        float factor, float step, float *speed);          /* vt+0x278 */
    int (*set_secondary_walking_graphic)(ps2_object_t *self,
        const struct ps2_object_graphic_view *view);       /* vt+0x2AC */
    int (*set_walking_graphic)(ps2_object_t *self,
        const struct ps2_object_graphic_view *view);       /* vt+0x2B0 */
    int (*update_damage)(ps2_object_t *self,
        const struct ps2_object_damage_view *view);        /* vt+0x34 */
    int (*prepare_owner_change)(ps2_object_t *self, ps2_object_player_t *owner,
        const struct ps2_object_owner_change_view *view); /* vt+0xB8 */
    int (*destroy_358)(ps2_object_t *self);              /* vt+0x358 */
    int (*turn_motion)(const ps2_object_t *self, const float current[3],
        const float goal[3], float step, int32_t *changed, float *angle,
        float scratch[3]);                               /* vt+0x294 */
    int (*constrain_motion)(ps2_object_t *self, ps2_path_pools_t *paths,
        const float point[3], int32_t force, int32_t changed, float scratch[3]); /* vt+0x29C */
    int (*current_target)(ps2_object_t *self, ps2_object_t **target); /* vt+0xDC, 1 or diagnosed -1 */
    /* vt+0x36C (building 26EC90): three int16 outs, optional flag byte out
     * (original t0, cleared on one path) and a full-word mode (t1). */
    int (*work_state)(ps2_object_t *self, int16_t *task, int16_t *a2, int16_t *a3,
                      uint8_t *flag, int32_t mode);
    /* vt+0x338 (a2 = original attacker register, f15 = factor) and
     * vt+0x32C (area damage), as dispatched by34EF30. */
    int (*attack_338)(ps2_object_t *self, ps2_object_t *target, ps2_object_t *a2,
                      float x, float y, float z, float factor);
    int (*attack_32C)(ps2_object_t *self, ps2_object_t *source, ps2_object_t *skip,
                      ps2_object_t *target, float x, float y, float z);
} ps2_object_vtable_t;

/* Complete original vt148/14C queries, not installed class bindings.
 * 13AF70 reads the current fCC head action each time; an empty head returns
 * byte0 without reading action storage. Missing lists/head actions diagnose.
 * 1DEAD0 calls the actual current vt14C and excludes action states6/7 before
 * testing flag40; a missing virtual must not fall back to a base getter.
 * 151F80 and150420 are the actual no-access base0 bodies. Getter status1/-1
 * is distinct from its returned state byte; errors leave that byte untouched. */
int ps2_func_13AF70(const ps2_object_t *self, uint8_t *state);
int ps2_func_1DEAD0(const ps2_object_t *self);
int ps2_func_151F80(const ps2_object_t *self);
int ps2_func_150420(const ps2_object_t *self, uint8_t *state);
/* Complete moving vt28C body: ignores terrain and has the same arithmetic
 * and unordered graphic-multiplier comparison as1DEA80. No class installed. */
int ps2_func_1E2C90(const ps2_object_t *self, int32_t terrain, float *speed);

/* Complete original base/moving vt+270 queries; no class is installed.
 * Moving query uses the first vector of the actual fBC pair, including
 * unordered length comparisons. */
int ps2_func_13B5A0(const ps2_object_t *self);
int ps2_func_1E0270(const ps2_object_t *self);

/* Actual unconditional-zero base method; not the building271500 override.
 * Exposed only, never installed as a substitute for an unported class. */
int ps2_func_13B6F0(const ps2_object_t *self, int32_t player);
/* Original building override, including BOTH live player vt+24 calls.
 * Never substitute13B6F0 for this method. Returns0/1 or diagnosed-1. */
int ps2_func_271500(const ps2_object_t *self, int32_t player);
/* 270F80's draw gate only: untouched state0 foundations require BOTH
 * player vt+24 alliance queries. Other states/progress bypass the queries.
 * Does not flush deferred terrain or invoke base264450. 0/1 or diagnosed-1. */
int ps2_object_building_draw_visible(const ps2_object_t *self,
                                     const ps2_object_player_t *current);

typedef struct {
    const ps2_object_color_t *color;
    uint8_t sprite, selection, clear_queue_mask, visibility;
} ps2_object_draw_plan_t;

/* 1D1150's per-object dispatch/color decisions, not tile traversal or its
 * 326A80 queue-range changes. tile_visibility is the unmodified tile byte.
 * Returns1 or diagnosed-1, leaving output unchanged on error. */
int ps2_object_draw_plan(const ps2_object_t *self,
                          const ps2_object_player_t *current,
                          uint8_t tile_visibility, ps2_object_draw_plan_t *out);

typedef struct ps2_object_damage_graphic {
    const struct ps2_graphic *graphic; /* loaded reference, never its archive id */
    int16_t graphic_id;                /* serialized lookup key only */
    uint8_t f04, f05, padding06[2];    /* original remaining bytes of stride8 */
} ps2_object_damage_graphic_t;

typedef struct {
    genie_task_data_t data; /* authoritative command scalar data and lookup keys */
    const struct ps2_graphic *graphics[4]; /* original+34/+38/+3C/+40 */
    const ps2_sound_t *sounds[2];         /* original+44/+48 */
} ps2_object_task_t;

struct ps2_object_task_methods;
typedef struct {
    ps2_object_task_t **tasks; /* original+04, owned pointer array */
    int16_t count;            /* original+08, signed */
    size_t capacity;
    uint8_t padding0A[2];
    /* No partial RGE/TRIBE task-list class table is installed. */
    const struct ps2_object_task_methods *methods;
} ps2_object_task_list_t;

/* Actual RGE (4DDAC0) / TRIBE (4DE740) task-list vt+0C and vt+14 slots.
 * Native select returns1 with *result, 0 for the original NULL, or -1. */
struct ps2_object_task_methods {
    int (*select)(const ps2_object_task_list_t *self, ps2_object_t *actor,
                  const ps2_object_master_t *master, ps2_object_t *target,
                  int32_t kind, int32_t mode, float x, float y,
                  const ps2_terrain_map_view_t *terrain, ps2_object_task_t **result);
    int (*filter)(const ps2_object_task_list_t *self, const ps2_object_task_t *task,
                  const ps2_object_t *actor, const ps2_object_t *target);
};

typedef struct {
    ps2_object_task_list_t *lists[PS2_OBJECT_MASTER_LIMIT];
} ps2_object_task_bank_t;

/* Complete command-data initializer/factory, not a task execution engine. */
ps2_object_task_t *ps2_func_2CBC10(ps2_object_task_t *self, int32_t index);
ps2_object_task_t *ps2_func_2CC240(const ps2_object_task_list_t *self,
                                 int32_t kind, int32_t index);
int ps2_func_2CBCF0(ps2_object_task_t *self, const uint8_t *buf, size_t size,
                    const struct ps2_graphic *const *graphics, size_t graphic_count,
                    const ps2_sound_t *const *sounds, size_t sound_count, size_t *consumed);
/* Complete shared RGE/TRIBE task-list vt+14 filter2CC660. The list is
 * unused. Resource tasks (f11==1) reject a target without carried
 * resource/positive amount (NaN passes); f06 3/0x6A reject; f10 selects the
 * original diplomacy rule (0/>=7 is target!=actor). Returns0/1, or
 * diagnosed -1 for any original unchecked dereference/callback missing. */
int ps2_func_2CC660(const ps2_object_task_list_t *self, const ps2_object_task_t *task,
                    const ps2_object_t *actor, const ps2_object_t *target);

/* Complete base RGE task-list vt+0C 2CC2A0. Empty list or mode2 select
 * nothing; a type0x50 target redirects through f130. With a target, three
 * virtual vt+14 passes (f0C if state<3 and master f74; f0A==id; f08==class)
 * honour kind (int16, -1 any). Then x/y==-1.0 stop, else the first f0E
 * matching the in-bounds terrain (no vt+14). terrain borrows the actor
 * owner's world map. master is unused, as in the original. */
int ps2_func_2CC2A0(const ps2_object_task_list_t *self, ps2_object_t *actor,
                    const ps2_object_master_t *master, ps2_object_t *target,
                    int32_t kind, int32_t mode, float x, float y,
                    const ps2_terrain_map_view_t *terrain, ps2_object_task_t **result);

/* Complete data-reader for the verified RGE/TRIBE2CC240 factory (kind1).
 * No callback substitution or vtable installation. First zero-initialize;
 * successful reload releases old owned tasks; failure preserves destination.
 * Negative original counts are retained, with no array, as in2CC080. */
int ps2_func_2CC080(ps2_object_task_list_t *self, const uint8_t *buf, size_t size,
                    const struct ps2_graphic *const *graphics, size_t graphic_count,
                    const ps2_sound_t *const *sounds, size_t sound_count, size_t *consumed);
/* Original branch2CC1B8 targets2CC224: count resets even without an array. */
int ps2_func_2CC1A0(ps2_object_task_list_t *self);
int ps2_func_2CBCA0(ps2_object_task_t *self, int32_t mode);
/* Full750-slot entry171 owner, independent of all civilization owners.
 * Every command is decoded/copied; the input blob may be freed afterwards.
 * NULL banks explicitly leave references unbound. Native loaded banks, when
 * supplied, are bounds-checked. Borrowers must not outlive this bank. */
ps2_object_task_bank_t *ps2_object_task_bank_load(const uint8_t *buf, size_t size,
                    const struct ps2_graphic *const *graphics, size_t graphic_count,
                    const ps2_sound_t *const *sounds, size_t sound_count);
ps2_object_task_bank_t *ps2_object_task_bank_load_archive(
                    const struct ps2_graphic *const *graphics, size_t graphic_count,
                    const ps2_sound_t *const *sounds, size_t sound_count);
void ps2_object_task_bank_release(ps2_object_task_bank_t *bank);

struct ps2_object_master {
    uint8_t type;                /* +0x00, not the scenario unit id */
    int16_t hitpoints;           /* +0x3E */
    int16_t build_time;          /* +0x13E */
    /* master+0xA0 vt+0x34; implementations must initialize a native object. */
    ps2_object_t *(*create)(const ps2_object_master_t *self, ps2_object_player_t *owner,
                            float x, float y, float z);
    int16_t base_id;             /* +0x0A */
    int16_t unit_class;          /* +0x0E */
    int16_t train_location;      /* +0x140 */
    int16_t f172, f178[4], f1A0; /* building definition fields */
    uint8_t f77;                /* +0x77 */
    int16_t id;                 /* +0x08 */
    ps2_object_storage_t storage[3];
    float size_x, size_y, size_z; /* +0x20/+0x24/+0x28 */
    uint8_t elevation_mode;      /* +0x02 */
    float los;                  /* +0x1C */
    uint8_t obstruction_kind, obstruction_category; /* +0x82/+0x83 */
    int16_t terrain_effect_id;   /* +0x58, world+68/+6C table selector */
    int16_t trail_master_id;     /* +0xB4, type30+ only */
    uint8_t trail_mode;          /* +0xB6 */
    float trail_spacing;        /* +0xB8 */
    float speed;                /* +0xA4, type20+ only */
    int16_t standing_graphic_id; /* serialized master+0x10 reference, not a loaded pointer */
    int32_t f15C;               /* type70+ word, used as world graphic index by 279060 */
    int16_t creation_sound_id;  /* serialized master+0x30 reference, not a loaded pointer */
    uint8_t f160;               /* type70+ byte */
    int32_t f158;               /* type70+ word, selects behavior in276D50 */
    float f148;                /* type70+ float, initial object+120 */
    ps2_object_cost_t costs[3];
    int16_t construction_graphic_id; /* serialized master+0x16C reference */
    int16_t f170, f1A2;
    uint8_t f1B0;
    uint8_t f1A8;                /* +0x1A8, TRIBE garrison unit-class mask */
    float f180[4], f190[4];
    uint8_t f40;                 /* +0x40, original overlap deletion filter */
    float f4C, f50;              /* +0x4C/+0x50, terrain rectangle extents */
    uint8_t f03, f90, f91;        /* visibility teardown/index category bytes */
    uint8_t f76, f78;             /* ghost color mode/value */
    int (*create_ghost)(const ps2_object_master_t *self,
                         ps2_object_player_t *owner, ps2_object_t *source,
                         float x, float y, float z, ps2_object_t **result); /* vt+0x74 */
    int16_t f174, f176;            /* type80 terrain/research selectors */
    uint8_t f1B1;
    int16_t building_sound_id;     /* serialized sound reference, NOT a loaded f168 pointer */
    /* Remaining base0xA4 fields. Existing prefix fields are authoritative;
     * there is no second packed/master image. Padding is original data,
     * not the host compiler's padding. */
    uint8_t f01, f41, f42, f43;
    int16_t f04, f06, f0C;
    const struct ps2_graphic *standing_graphic, *secondary_graphic, *dying_graphic;
    const ps2_sound_t *f2C, *creation_sound, *f34, *f38;
    int16_t f3C, f44, f46, f48, f4A, f54;
    uint8_t f56, f57;
    uint32_t f6C;
    uint8_t f73, f74, f75, padding79[3];
    ps2_object_damage_graphic_t *damage_graphics; /* original+7C, shared by1C6C20 */
    size_t damage_capacity;
    uint8_t damage_count, f81;
    uint32_t f84, f88, f8C;
    uint8_t f92, f93;
    float f94, f98, f9C;
    /* Borrowed identity of an actual COMPLETE native method table, or NULL
     * when unbound. Never an ELF address, serialized token or partial table.
     * create/create_ghost remain the existing native factory capabilities. */
    const struct ps2_object_master_methods *base_methods;
    int16_t secondary_graphic_id, dying_graphic_id, f2C_id, f34_id, f38_id;
    /* Complete type30 extension through original0xC8. Types20/25 end at
     * 0xA8 with the existing speed field. All graphic references are borrowed
     * from the loaded bank; serialized lookup keys are never pointers. */
    const struct ps2_graphic *walking_graphic, *secondary_walking_graphic; /* +A8/+AC */
    int16_t walking_graphic_id, secondary_walking_graphic_id;
    float fB0, fBC, fC0, fC4;
    uint8_t paddingB7; /* untouched by both original reader and1C5850 */
    /* Complete family40 extent0xE4; combat-only fields start at original+E4. */
    const ps2_object_task_list_t *tasks; /* +C8, borrowed world command-bank entry */
    int16_t fCC, fD8, fDA;
    uint8_t fCE, paddingCF; /* paddingCF is not written by1C2740 */
    float fD0, fD4;
    const ps2_sound_t *fDC, *fE0;
    int16_t fDC_id, fE0_id;
    /* Borrowed native capabilities for the actual master+A0 virtuals.
     * No partial class table is installed; unbound capabilities stay NULL. */
    int (*motion_limit_58)(const ps2_object_master_t *self, int32_t terrain, float *value);
    int (*motion_limit_5C)(const ps2_object_master_t *self, int32_t terrain, float *value);
    int (*turn_rate)(const ps2_object_master_t *self, float *value); /* vt+64 */
    /* type50/60 fields read by kind8 action 34EB20/34EF30 and 3504D0/34A3B0/138F90 */
    const struct ps2_graphic *attack_graphic; /* +0xE4 */
    int16_t attack_graphic_id;  /* serialized attack graphic key */
    uint8_t fE8, fE9, f12C, f12D, f12E; /* +0xE8/+0xE9/+0x12C/+0x12D/+0x12E */
    int16_t fF6;                /* +0xF6, defense terrain table id */
    float fF8, fFC, f100, f118; /* +0xF8 max range / +0xFC blast / +0x100 reload / +0x118 min range */
    int16_t f104, f106, f108;   /* +0x104 projectile id / +0x106 accuracy / +0x108 attack type */
    float weapon_offset[3];     /* +0x10C/+0x110/+0x114 */
    float f130;                 /* +0x130, missile gravity gate */
    float f1AC;                 /* +0x1AC, type80 garrison heal rate */
    uint8_t f1B2[6];            /* +0x1B2..+0x1B7, kind0x7A per-resource flags (==1) */
    struct ps2_technology_attack *attacks, *armor; /* +F0/+EC, table-owned */
    int16_t attack_count, armor_count; /* +F4/+EA */
    size_t attack_capacity, armor_capacity;
    uint8_t native_attributes, dynamic_attributes;
    int16_t f11C, f11E, f142;
    float f120, f124, f128, f14C, f150, f154;
    uint8_t f144, f145, cost_reserved[3];
    const struct ps2_graphic *f164, *construction_graphic;
    int32_t f164_id;
    const ps2_sound_t *f1A4, *building_sound;
    int16_t f1A4_id;
    const genie_unit_t *genie_def; /* DC: borrowed owner unit_definitions slot for attacks/armours */
};

/* Complete original master constraint/rate getters.1C56E0/1C56F0 return
 * +/-FLT_MAX, not infinities.1C2AE0 reads master+BC;1C3060/1C3070 return0,
 * and1C3090 returns FLT_MAX without accessing self. Native status1/-1 and
 * float out replace the original FPR return. No class/binding installed. */
int ps2_func_1C56E0(const ps2_object_master_t *self, int32_t terrain, float *value);
int ps2_func_1C56F0(const ps2_object_master_t *self, int32_t terrain, float *value);
int ps2_func_1C2AE0(const ps2_object_master_t *self, float *value);
int ps2_func_1C3060(const ps2_object_master_t *self, int32_t terrain, float *value);
int ps2_func_1C3070(const ps2_object_master_t *self, int32_t terrain, float *value);
int ps2_func_1C3090(const ps2_object_master_t *self, float *value);

/* Complete1E2E10: computes goal/current angle, calls the actual master64,
 * publishes changed before the cross, and signs the result using goal x
 * current. Missing scratch preserves the preceding changed write and old
 * angle. Master/getter errors leave both outputs untouched. */
int ps2_func_1E2E10(const ps2_object_t *self, const float current[3],
                    const float goal[3], float step, int32_t *changed,
                    float *angle, float scratch[3]);
/* Complete251-word1E30A0 constraint maintenance, NOT a position move.
 * Reads terrain three times through the live owner map and cached x/z/y.
 * Calls actual master58/5C and object28C, preserves original normalizing,
 * angle/cross/zero-product scratch effects and setter ordering. With no
 * fBC pair it calls260 before ever reading point/scratch. Paths and scratch
 * are the real borrowed resources; bindings are required, never substituted.
 * Native force represents original a3 (the turn-changed word); original
 * a2 (the endpoint flag supplied by1E0500) is unused by this concrete body.
 * Returns original1 or diagnosed-1, preserving all preceding mutations. */
int ps2_func_1E30A0(ps2_object_t *self, ps2_path_pools_t *paths,
                    const float point[3], int32_t force, float scratch[3]);

/* Complete heading/orientation/rotation callers.26AA00 projects direction
 * onto XZ, compares against normalized(1,0,1), rounds angle/count and calls
 * the actual26A680 setter.1DFC50 updates heading before reloading direction,
 * stores direction, then normalizes axis x direction into fA8.
 * 1E00E0 borrows the actual global axis/sine backing, rotates/normalizes both
 * cached vectors, dispatches real240, then writes f7C from the live heading.
 * No table/class installed; missing resources preserve preceding mutations.
 * Native status1/-1; scratch is the actual shared vector scratch. */
int ps2_func_26AA00(ps2_object_t *self, const ps2_object_vector_t *direction,
                    const struct ps2_sprite_creation_view *sprites, float scratch[3]);
int ps2_func_1DFC50(ps2_object_t *self, const ps2_object_vector_t *direction, const float axis[3],
                    const struct ps2_sprite_creation_view *sprites, float scratch[3]);
int ps2_func_1E00E0(ps2_object_t *self, float angle, const float axis[3],
                    const float half_sine[2048],
                    const struct ps2_sprite_creation_view *sprites, float scratch[3]);

/* Complete integrator vector virtuals. Equal current/goal copies f9C without
 * reading scratch; otherwise290 XZ-normalizes goal-current.298 compares
 * goal/current/step lengths after the original mode3/4 projection, returning
 * original0/1/2 or diagnosed-1.2A0 returns cached pose without reading any
 * direction/map/scratch when the pair is absent; with a pair it consults
 * the live28C and preserves all preceding scratch writes on failure.
 * Other native statuses are1/-1; no class binding is installed. */
int ps2_func_1E2CE0(const ps2_object_t *self, const float current[3],
                    const float goal[3], float out[3], float scratch[3]);
int ps2_func_1E2F00(const ps2_object_t *self, const float goal[3],
                    const float current[3], const float point[3], float scratch[3]);
int ps2_func_1E3490(float out[3], const ps2_object_t *self, float step,
                    const float direction[3], float scratch[3]);

/* Complete moving priority/wait/id bodies. Wait stores its raw float bits
 * into the current chain's f1C, or touches no chain when fB4 is absent.
 * Getters retain signed-word/signed16 values separately from status1/-1.
 * These capabilities do not install a class binding. */
int ps2_func_13B3B0(const ps2_object_t *self, int32_t *priority);
int ps2_func_1E04C0(ps2_object_t *self, float wait);
int ps2_func_1E04E0(const ps2_object_t *self, int32_t *id);
/* Complete base13B700 and derived2719E0 member-ID bodies. The derived
 * table4DC2D0 reads child[0..3] signed16 IDs; out-of-range indices and
 * empty slots return ID-1, not a diagnosed failure. Base reads no object.
 * Getter status1/-1 is separate from ID; never use base as a fallback. */
int ps2_func_13B700(const ps2_object_t *self, int32_t index, int32_t *id);
int ps2_func_2719E0(const ps2_object_t *self, int32_t index, int32_t *id);
/* Complete278 caller: base+step*factor, actual owner group lookup/live70,
 * task/member gates, then group speed or the original graphic/master clamp.
 * The two member-state calls are retained. Native status1/-1 is separate
 * from float return; missing resources diagnose without changing output.
 * No class/group default or fallback predicate is installed. */
int ps2_func_1E0340(const ps2_object_t *self, float base, float factor,
                    float step, float *speed);
/* Complete2AC/2B0 selectors: missing master+AC/+A8 returns original0
 * without accessing graphic services; otherwise dispatch the live4C and
 * return1. Diagnosed-1 preserves the actual graphic method's effects. */
int ps2_func_1E3650(ps2_object_t *self, const struct ps2_object_graphic_view *view);
int ps2_func_1E3690(ps2_object_t *self, const struct ps2_object_graphic_view *view);

typedef struct ps2_object_master_table {
    /* DC: entries owned by this table, NULL while empty. A loaded table has one
     * per id; a clone packs the present ones, so look entries up by id with
     * ps2_object_master_table_entry. */
    ps2_object_master_t *entries;
    unsigned entry_count;
    const ps2_object_master_t *master[PS2_OBJECT_MASTER_LIMIT];
    unsigned present;
    /* Owns every damage entry allocated by this table, independently of
     * per-master pointers/flag41. Shared clones must not outlive this owner. */
    ps2_object_damage_graphic_t *damage_storage;
    size_t damage_storage_count;
    struct ps2_technology_attack *attribute_storage;
    size_t attribute_storage_count;
} ps2_object_master_table_t;

/* The table's own, writable entry of an id; NULL when absent. */
static inline ps2_object_master_t *ps2_object_master_table_entry(
    const ps2_object_master_table_t *table, int id) {
    if(table == NULL || id < 0 || id >= PS2_OBJECT_MASTER_LIMIT ||
       table->master[id] == NULL)
        return NULL;
    return &table->entries[table->master[id] - table->entries];
}

/* Loads complete base/type20/type25/type30/type40 metadata and ported higher fields
 * from an archive civ. Damage storage belongs to this table, not a master.
 * The table owns its separately allocated entries, so moving the struct
 * keeps every borrowed master pointer valid.
 * Only the verified type-20/25 and type-80 factories are installed. Other
 * factories stay NULL, and no object/class/world initialization is implied.
 * Initialize table to zero before its first load. Successful reload releases
 * its old damage storage; no live clone may still borrow it. Loaded graphic,
 * sound and full-vtable references remain explicitly NULL until bound.
 * Requires the complete entry with no trailing bytes. 0 = success, -1 =
 * diagnosed error (existing table unchanged). The lookup has
 * PS2_OBJECT_MASTER_LIMIT slots; it does not perform the player's master
 * copy/initialization chain. Absent slots remain NULL. */
int ps2_object_master_table_load(ps2_object_master_table_t *table,
                                 const uint8_t *buf, size_t size);
void ps2_object_master_table_release(ps2_object_master_table_t *table);
/* Original per-master clone dispatch for201FC0's non-Gaia branch.
 * Owns independent entries/damage/attributes; loaded references and immutable
 * archive metadata remain borrowed. Initialize the destination to zero.
 * 0 = success, -1 = diagnosed error; failed construction leaves it unchanged. */
int ps2_object_master_table_clone(ps2_object_master_table_t *table,
                                  const ps2_object_master_table_t *source);
/* Resolve genuine loaded base/type30/type40 references; NULL banks explicitly unbind.
 * Out-of-range IDs in supplied banks are errors, never ID-to-pointer casts.
 * Does not bind a method table or install a class. */
int ps2_object_master_bind_references(ps2_object_master_t *master,
                                     const struct ps2_graphic *const *graphics,
                                     size_t graphic_count,
                                     const ps2_sound_t *const *sounds,
                                     size_t sound_count);
/* Original1C22B0 world+9D38[master.id] binding, independent of civ ownership.
 * NULL bank models the original missing-world path. No task execution. */
int ps2_object_master_bind_tasks(ps2_object_master_t *master,
                                  const ps2_object_task_bank_t *bank);

typedef struct {
    genie_civ_t info;
    float *resources;
    /* Parsed Genie definitions indexed by unit id. Damage/attack/armour
     * spans borrow unit_data, owned until this civilization is released. */
    uint8_t *unit_data;
    size_t unit_data_size;
    genie_unit_t *unit_definitions;
    unsigned unit_definition_count;
    ps2_object_master_table_t masters;
} ps2_object_civ_t;

/* Owned, immovable civilization metadata/resources, not a complete class.
 * Follows the 11.5 archive data read by 1EB2B0/2DBAB0/1EB430/32F1F0.
 * Also retains the validated Genie unit table and its source bytes so
 * borrowed damage_data spans stay valid for the civilization's lifetime.
 * Archive loading uses the installed sector source and a private buffer,
 * without disturbing an active scenario memory file/staging area.
 * Failure returns NULL with diagnostics. Release accepts NULL. */
/* DC memory: one bounded hook that frees re-readable caches (decoded
 * graphics) when an allocation fails. It returns nonzero after freeing
 * something; NULL uninstalls it. Not original PS2 code. */
typedef int (*ps2_memory_reclaim_t)(void *context);
void ps2_memory_set_reclaim(ps2_memory_reclaim_t reclaim, void *context);
void *ps2_memory_calloc(size_t count, size_t size);
void *ps2_memory_malloc(size_t size);
/* If there was no room for something since this was last asked. */
int ps2_memory_missed(void);
void *ps2_memory_realloc(void *data, size_t size);
/* Heap bytes still available on the Dreamcast, possibly not contiguous; 0 on
 * the host. For diagnostics. */
size_t ps2_memory_free_bytes(void);

ps2_object_civ_t *ps2_object_civ_load(const uint8_t *buf, size_t size);
ps2_object_civ_t *ps2_object_civ_load_archive(int index);
void ps2_object_civ_release(ps2_object_civ_t *civ);

typedef struct {
    int32_t x, y;
} ps2_explored_tile_t;

typedef struct {
    int32_t capacity, count, added, f0C;
    ps2_explored_tile_t *tiles; /* original +0x10, owned */
} ps2_exploration_queue_t;

enum { PS2_PLAYER_RELATION_COUNT = 9 }; /* player+C00..C20 */

struct ps2_object_player {
    size_t master_count;                /* DC: bounds for player+0x70 */
    const ps2_object_master_t **master;  /* player+0x70 */
    ps2_object_list_t objects;           /* player+0x74 */
    ps2_object_pool_t *pool;             /* DC: original global pools */
    ps2_object_counts_t counts_a;        /* +0xDD4/+0x13B0/+0x1B1C/+0x1B1E */
    ps2_object_counts_t counts_b;        /* +0x1478/+0x1A54/+0x1B20/+0x1B22 */
    ps2_object_registry_t *registry;     /* player+0xB98, native world services view only */
    const ps2_object_player_vtable_t *vtable; /* player+0x1B30 */
    ps2_object_list_t flag1_objects;     /* player+0x80 */
    ps2_object_list_t flag4_objects;     /* player+0x8C */
    size_t resource_count;              /* player+0xBA8 */
    float *resources;                   /* player+0xBAC */
    int32_t resource_f00;               /* player+0x00, gates +0x4C bookkeeping */
    int32_t motion_f04, motion_f08, motion_f0C; /* player+04/+08/+0C, search gates/count */
    float resource_f3C[4];              /* player+3C..48, reserved command costs */
    float resource_f4C[4], resource_f5C[4]; /* player+0x4C/+0x5C */
    struct ps2_technology_view *technology; /* borrowed native player+1B34 */
    int32_t number;                     /* player+0xBA0 */
    uint32_t fog_explored_mask, fog_visible_mask; /* player+0xC24/+0xC28 */
    struct ps2_visibility *visibility;  /* player+0xB94, borrowed native view */
    int32_t relations[PS2_PLAYER_RELATION_COUNT]; /* player+C00, exact ally value is 1 */
    ps2_exploration_queue_t explored_tiles, allied_explored_tiles; /* +BB0/+BC4 */
    struct ps2_ai_exploration *ai_exploration; /* borrowed section at player+1B6C -> AI+3624 */
    ps2_object_footprint_list_t *footprints; /* borrowed player+0x98 */
    struct ps2_object_selection *selection; /* borrowed native selection fields */
    struct ps2_object_index *object_index;  /* borrowed player+0xC64 */
    const ps2_object_color_t *color;        /* borrowed player+0xC68 */
    const struct ps2_tribe_resource_view *tribe_resources; /* borrowed actual TRIBE services */
    struct ps2_object_reference_list *pending_references; /* borrowed player+0xB90 */
    int16_t f1B2E;                         /* original reservation counter */
    uint8_t *diplomacy;                    /* original player+0xBD8, NOT LOS relations+C00 */
    size_t diplomacy_count;               /* native bounds for borrowed byte row */
    int32_t diplomacy_stances[PS2_PLAYER_RELATION_COUNT]; /* player+0xBDC */
    uint8_t fBA6;                          /* player+0xBA6, kind0x78 owner vt+80 gate */
};

/* Original RGE/TRIBE player vt+24. Equality with own full-word number is
 * checked BEFORE world/range/diplomacy accesses; non-self player<=0 is false.
 * Other in-range positive players are allies exactly when their byte is0.
 * Returns0/1 or diagnosed-1; no player class/table is installed. */
int ps2_func_202B90(const ps2_object_player_t *self, int32_t player);
/* Original vt+20: self or non-positive/out-of-range players are not
 * enemies; otherwise the diplomacy byte must be exactly3. */
int ps2_func_202B20(const ps2_object_player_t *self, int32_t player);
/* Original205920: unsigned diplomacy byte, or diagnosed -1 when the
 * native borrowed row cannot hold the original unchecked index. */
int ps2_func_205920(const ps2_object_player_t *self, int32_t player);

/* Original205930 writes the low byte, updates the separate BDC stance
 * word (Gaia0/self1/ally2/neutral3/other4), then notifies the live object
 * list through vt+A4. Earlier changes survive a diagnosed callback error. */
int ps2_func_205930(ps2_object_player_t *self, int32_t player, uint32_t stance);

typedef struct {
    int (*eject)(ps2_object_t *building, ps2_object_t *unit, float x, float y);
} ps2_object_diplomacy_view_t;

/* Original TRIBE unit/building vt+A4 bodies. Any nonzero stance expels
 * a unit from the target player's type80 building;26F910 also expels
 * that player's contained units, in reverse order. A failed exit search
 * still attached afterwards falls through to detach/state7, as originally.
 * The borrowed eject service must implement26F590, not an empty callback. */
int ps2_func_278590(ps2_object_t *self, const ps2_object_diplomacy_view_t *view,
                    int32_t player, uint8_t stance);
int ps2_func_26F910(ps2_object_t *self, const ps2_object_diplomacy_view_t *view,
                    int32_t player, uint8_t stance);

typedef struct {
    const float *minimum_health_fraction; /* actual global4E295C */
    int (*capacity)(ps2_object_t *self, int32_t *result); /* actual object vt+E0 */
} ps2_object_garrison_query_view_t;

/* Original278990 garrison query. Same owner or exactly allied=1 with
 * reciprocal allies; selected master is a full-word index, not a player.
 * Class20 queries task(3,20), ordinary buildings task(3,3), then
 * the actual capacity result's low byte must be exactly1. */
int ps2_func_278990(ps2_object_t *self, ps2_object_player_t *current,
                    int32_t master_id, int32_t allied,
                    const ps2_object_garrison_query_view_t *view);

/* Complete2030D0/203120 search-attempt gate/count bodies used by1E0500.
 * The +08 comparison is signed and strictly less than the full-word
 * argument; -1 disables it. Otherwise +04==-1 allows, or +0C must be
 * strictly below +04. The mutator wraps +0C and preserves other fields.
 * Gate returns original0/1 or diagnosed-1; mutator native status1/-1. */
int ps2_func_2030D0(const ps2_object_player_t *self, int32_t attempt);
int ps2_func_203120(ps2_object_player_t *self);

struct ps2_object {
    const ps2_object_vtable_t *vtable;   /* +0x00 */
    const ps2_object_master_t *master;   /* +0x04 */
    ps2_object_player_t *owner;          /* +0x08 */
    float hitpoints;                    /* +0x30 */
    uint8_t heading;                    /* +0x35 */
    uint8_t pool_type;                  /* +0x38, zero means unused */
    uint8_t state;                      /* +0x39 */
    uint16_t flags;                     /* +0x3E */
    int16_t player_index;               /* +0x26 */
    int16_t id;                         /* +0x24 */
    ps2_object_t *child[4];              /* +0x134 */
    float construction;                 /* +0x170 */
    int16_t carried_resource;            /* +0x3C */
    float carried_amount;                /* +0x40 */
    void *f58;                          /* +0x58, owned native allocation */
    int16_t f5C, f5E;                   /* +0x5C/+0x5E, element layout pending */
    float x, y, z;                      /* +0x44/+0x48/+0x4C */
    ps2_scn_tile_t *tile;                /* +0x18, borrowed current tile */
    struct ps2_obstruction_record *obstruction; /* +0x50, borrowed original pool record */
    int16_t screen_y;                   /* +0x2A, original projected coordinate */
    ps2_object_t *f1C;                  /* +0x1C, attached-object movement gate */
    int16_t screen_x, ground_x, ground_y; /* +0x28/+0x2C/+0x2E */
    const struct ps2_graphic *graphic; /* +0x10, borrowed actual graphic */
    int16_t f124;                       /* +0x124, gates 2796A0 */
    float trail_accumulator;            /* +0x6C */
    float f90, f94, f98;                 /* cached x/z/y, not x/y/z */
    int32_t fC0;                        /* +0xC0, last cache change time */
    uint8_t *fD0[9];                    /* borrowed opaque records, at least8 bytes each */
    ps2_object_t *f130;                /* borrowed type80 target redirect / building gate */
    uint8_t fC6, fC7;                   /* footprint region id/radius low bytes */
    struct ps2_sprite_list *sprites;    /* +0x0C, live list; factory determines ownership */
    const struct ps2_graphic *previous_graphic; /* +0x14 */
    float f7C;                         /* original continuous angle */
    ps2_object_t *f20;                  /* +0x20, first child or next attached sibling */
    void *f54;                         /* +0x54, obstruction chain */
    int16_t f60, f62;
    int32_t f64;
    uint8_t f34, f36, f37, f3A, f3B;
    uint32_t f68;                      /* original opaque word reset by 151BB0 */
    ps2_object_vector_t *f88;           /* owned native vector array, original stride12 */
    int16_t f8C, f8E;                   /* original count/capacity */
    float f70, f74, f78, f80, f84;
    ps2_object_vector_t f9C, fA8;
    ps2_path_chain_t *fB4, *fB8;        /* borrowed from actual global path pools */
    ps2_path_pair_t *fBC;
    uint8_t fC4;
    void *fC8;                         /* reset without dereference by139A10 */
    ps2_object_action_list_t *fCC;      /* borrowed original action-list pool slot */
    uint8_t fC5;
    uint32_t fF4, fF8, fFC;
    int16_t f100[6], f10C, f10E;
    float f110, f114;
    uint8_t f118, f119, f11A;
    uint32_t f11C;
    float f120;
    ps2_object_t *ghost_source;           /* type25+0x6C */
    const ps2_object_color_t *ghost_color; /* +0x70 */
    const ps2_object_master_t *ghost_master; /* +0x74 */
    int16_t ghost_owner, ghost_id;         /* +0x78/+0x7A */
    uint32_t *ghost_cell;                  /* +0x7C */
    uint32_t ghost_f80, ghost_f84;
    uint8_t ghost_f88, ghost_f89, ghost_f8A, ghost_f8B;
    uint8_t f126, f127, f156, f157, f158, f159, f15A, f15B;
    int16_t f154, f168, f16A, f16C, f16E;
    int32_t f178;
    uint32_t f144, f148, f164, f174;
    float f15C, f160;                   /* building rally x/y read by 271B40/26F590 */
    ps2_object_production_t *f150;      /* +0x150, owned malloc array (f157 used) */
    ps2_object_action_list_t *f128, *f12C, *f14C;
    /* type60 projectile fields read by kind8 action 34EF30 */
    float missile_f100;                 /* +0x100, distance threshold */
    uint8_t missile_f106, missile_f107;  /* +0x106/+0x107 */
};

struct ps2_object_action_list {
    ps2_object_t *owner;               /* +04, borrowed */
    struct ps2_action_node *head;     /* +08, borrowed original action-node chain */
    uint8_t kind;                     /* +0C, original pool allocation tag */
};

#ifdef _arch_dreamcast
enum { PS2_OBJECT_ACTION_LIST_COUNT = 4200 };
#else
enum { PS2_OBJECT_ACTION_LIST_COUNT = 4200 };
#endif
struct ps2_object_action_pool {
    ps2_object_action_list_t lists[PS2_OBJECT_ACTION_LIST_COUNT]; /* original stride16 */
};

/* Original pool/list initialization and factories, not action execution.
 * The native view omits PS2 vptr words; pooled vt+28 is the verified
 * 366930 body, which selects real138A40/27F880 by kind1/2.
 * 366760/366850 clear ONLY kind, preserving owner/head as originally.
 * No complete action class or vtable is installed. Discard all borrowed
 * references before resetting a pool; live action payloads are not freed.
 * Initialize: 1=completed, -1=diagnosed input error.
 * Scan: index or-1 on genuine exhaustion (invalid pool also diagnosed).
 * Factories: borrowed list or NULL with diagnostics. */
int ps2_func_366850(ps2_object_action_list_t *self);
int ps2_func_366760(ps2_object_action_pool_t *pool);
int ps2_func_366880(const ps2_object_action_pool_t *pool);
int ps2_func_138A40(ps2_object_action_list_t *self, ps2_object_t *owner);
int ps2_func_27F880(ps2_object_action_list_t *self, ps2_object_t *owner);
int ps2_func_366930(ps2_object_action_list_t *self, ps2_object_t *owner);
ps2_object_action_list_t *ps2_func_3668C0(ps2_object_action_pool_t *pool, ps2_object_t *owner);
ps2_object_action_list_t *ps2_func_366980(ps2_object_action_pool_t *pool, ps2_object_t *owner);
ps2_object_action_list_t *ps2_func_139D40(ps2_object_t *self, ps2_object_action_pool_t *pool);
ps2_object_action_list_t *ps2_func_273320(ps2_object_t *self, ps2_object_action_pool_t *pool);
ps2_object_action_list_t *ps2_func_36A840(ps2_object_t *self, ps2_object_action_pool_t *pool);

typedef struct ps2_object_graphic_view {
    const struct ps2_sprite_creation_view *sprites;
    const struct ps2_graphic *const *graphics; /* actual owner's world+4C */
    size_t graphic_count;
} ps2_object_graphic_view_t;

/* Original graphic replacement and derived vt+4C wrapper. NULL input
 * resolves the master's actual standing-graphic id in the supplied bank.
 * Preserves previous graphic, real removal/addition/dirtying, resets
 * heading and calls the real vt+2E8 only on a change. Resources are borrowed.
 * 1=completed, -1=diagnosed error, possibly after partial mutations. */
int ps2_func_2673D0(ps2_object_t *self, const ps2_object_graphic_view_t *view,
                    const struct ps2_graphic *graphic);
/* Complete base owner-change body, not the derived26DE90 override.
 * Uses the destination's actual master bank, preserves proportional HP,
 * selection/resource/vision/list/graphic order and the final live event.
 * Missing destination master is the original no-op. Earlier mutations
 * survive diagnosed failures; no class or owner-change virtual is installed. */
/* Original207DB0: sum of counts_a.by_class[3,27,39,52,49] (+0x13B6..). */
int32_t ps2_func_207DB0(const ps2_object_player_t *player);
/* Original2E00D0 limit test used by type70 owner change. Masters below
 * type0x46 return0; classes0x31/0x34/0x27/0x1B/3 compare207DB0>=200;
 * otherwise attribute11 > trunc(attribute32), or >100 when the live
 * application field app+0x9BC (1880A0) is nonzero. */
int ps2_func_2E00D0(const ps2_object_player_t *player, const ps2_object_t *object,
                    const int32_t *app_f9BC);
int ps2_func_267530(ps2_object_t *self, ps2_object_player_t *owner,
                    const ps2_object_graphic_view_t *graphics);
int ps2_func_1DC9D0(ps2_object_t *self, const ps2_object_graphic_view_t *view,
                    const struct ps2_graphic *graphic);
/* Tests input equality before fallback; flag100 removes master+15C's
 * actual world graphic, then clears the flag. Restores the old heading
 * after the inherited change/refresh, but not after a diagnosed failure. */
int ps2_func_279060(ps2_object_t *self, const ps2_object_graphic_view_t *view,
                    const struct ps2_graphic *graphic);
int ps2_func_367FA0(ps2_object_t *self, const ps2_object_graphic_view_t *view,
                    const struct ps2_graphic *graphic);
/* Original world-to-screen projection1D0350; the scales are the actual
 * owner's map+8EB4/+8EB2 halfwords. Outputs are truncated signed16. */
void ps2_func_1D0350(int16_t scale_x, int16_t scale_y, float x, float y, float z,
                     int16_t *screen_x, int16_t *screen_y,
                     int32_t offset_x, int32_t offset_y);
typedef struct {
    int32_t sprite_x, sprite_y, ground_x, ground_y;
} ps2_object_screen_anchors_t;
/* Native composition of 266D20 signed16 offsets, 31F8C0's signed16 tile
 * anchor and 264450's full-word sums (1829F0 narrows them when drawing lists).
 * Recomputes offsets for the manual live spawn;
 * does not mutate position/elevation or implement the full draw virtual.
 * 1=completed, -1=diagnosed invalid map/position/output. */
int ps2_object_screen_anchors(const ps2_object_t *self, const ps2_scn_map_t *map,
                              int32_t origin_x, int32_t origin_y,
                              ps2_object_screen_anchors_t *out);
typedef struct {
    int16_t points[12][2];
    uint8_t count, color;
    int16_t health[8]; /* native type2 payload: bounds, filled end/flag, empty start/flag */
    uint8_t has_health;
} ps2_object_selection_geometry_t;

/* 264AD0's normal play mode2 geometry, including the circular1F1800 branch.
 * The viewport supplies the object's projected anchor; map projection uses
 * the original30/15 scales and terrain slopes. Colors remain palette indices.
 * Does not mutate obstruction radius or submit GS packets. Layer11=outline,
 * layer30=health, consumed by320A60. 1=completed, -1=diagnosed input error. */
int ps2_object_selection_geometry(const ps2_object_t *self,
                                  const ps2_scn_map_t *map, uint8_t flags,
                                  int32_t x, int32_t y,
                                  ps2_object_selection_geometry_t *out);
typedef struct ps2_object_damage_view {
    const ps2_object_graphic_view_t *graphics; /* vt+4C argument and sprite pools */
    int16_t scale_x, scale_y;                  /* owner's map+8EB4/+8EB2 */
} ps2_object_damage_view_t;
/* Complete shared vt+34 damage-graphic update266430 (RGE, type70 and
 * buildings). Percent is 100-1233E0(100*hp/master hp) as a byte; entries
 * select the LAST threshold strictly below old/new percent. Mode2 uses the
 * live vt+4C (removal restores master standing unless the new entry is
 * also mode2); modes0/1 add/remove overlays at order0x5A, mode1 using two
 * shared-RNG offsets and1D0350. Nonpositive master HP or no entries:
 * no write. 1=completed, -1=diagnosed error, possibly after mutations. */
int ps2_func_266430(ps2_object_t *self, const ps2_object_damage_view_t *view);
int ps2_func_26A680(ps2_object_t *self, uint32_t heading,
                    const struct ps2_sprite_creation_view *sprites);
int ps2_func_1DCF10(ps2_object_t *self, const struct ps2_sprite_creation_view *sprites);
int ps2_func_26EE70(ps2_object_t *self, const struct ps2_sprite_creation_view *sprites);
/* Complete object frame forwarding through the original sprite-list methods.
 * Missing graphic/list is a no-op (getter0). Frame arguments keep low8 bits.
 * The supplied pool is the actual global node pool, not a substitute list. */
int ps2_func_268470(ps2_object_t *self, const struct ps2_sprite_creation_view *sprites,
                    int32_t frame);
int ps2_func_2684B0(const ps2_object_t *self, const struct ps2_sprite_creation_view *sprites);

struct ps2_effect_manager;
struct ps2_effect_emission_view;
typedef genie_terrain_effect_t ps2_object_terrain_effect_t; /* original stride16 */
typedef struct {
    const ps2_object_terrain_effect_t *records;
    size_t count;
} ps2_object_terrain_effect_bank_t;
typedef struct {
    genie_terrain_tables_t data;
    const float *costs[GENIE_TERRAIN_TABLE_COUNT]; /* actual world+68 */
    ps2_object_terrain_effect_bank_t effects[GENIE_TERRAIN_TABLE_COUNT]; /* world+6C */
} ps2_object_terrain_tables_t;

/* Owned 32F3E0 resource data, not a world constructor. Bound references point
 * inside this immovable allocation and survive archive/staging shutdown.
 * Requires EOF. An effect token without its cost table is an unresolved PS2
 * pointer and is diagnosed, never installed as a native bank. */
ps2_object_terrain_tables_t *ps2_object_terrain_tables_load(const uint8_t *buf, size_t size);
ps2_object_terrain_tables_t *ps2_object_terrain_tables_load_archive(void);
void ps2_object_terrain_tables_release(ps2_object_terrain_tables_t *tables);

typedef struct {
    ps2_obstruction_record_t *records[28]; /* original938FD0..93903C; next word is hits[0] */
    int32_t count;                         /* original gp-7574 */
    int32_t excluded_id;                   /* original gp-7550, signed16 source */
    int32_t list_excluded_id;              /* original gp-7548, distinct fallback */
    int32_t segment_excluded_id;           /* original gp-7568 */
    int32_t hit_count;                     /* original gp-7570 */
    ps2_obstruction_hit_t hits[25];        /* original939040 */
    int32_t smoothing_excluded_id;         /* original gp-7558, distinct fallback */
} ps2_object_point_workspace_t;

typedef struct ps2_object_point_query_view {
    ps2_obstruction_view_t *obstructions; /* actual global gp-757C */
    const ps2_object_terrain_tables_t *terrain_tables; /* actual owner's world+68 */
    ps2_object_point_workspace_t *workspace; /* same SHARED bank for all callers */
} ps2_object_point_query_view_t;

/* Original moving-object point clearance test: terrain mask then radius,
 * own-id exclusion and the complete hierarchical query, logical capacity25.
 * The workspace is borrowed and immovable; its excluded_id remains installed
 * in the manager after return, not a pointer to a temporary local.
 * Normal completion disables/zeros radius but preserves the exclusion and
 * other query side effects. Earlier mutations survive a diagnosed error.
 * Negative coordinates need no object/view. 1=clear,0=blocked/outside,
 * -1=diagnosed missing native storage. No class/world/orders are installed. */
int ps2_func_1DD7E0(const ps2_object_t *self,
                    const ps2_object_point_query_view_t *view, float x, float y);
/* Same query with a borrowed exclusion list. NULL/nonpositive length selects
 * the separate gp-7548 own-id fallback. The selected list remains installed. */
int ps2_func_1DD980(const ps2_object_t *self,
                    const ps2_object_point_query_view_t *view,
                    const int32_t *ids, int32_t id_count, float x, float y);
/* Actual base vt+12C is unconditional zero, NOT a clearance fallback. */
int ps2_func_14AEF0(const ps2_object_t *self,
                    const ps2_object_point_query_view_t *view, float x, float y);

typedef struct {
    const ps2_object_point_query_view_t *point;
    const ps2_scn_map_t *game_map; /* actual global game's world/map, not owner or manager */
} ps2_object_segment_query_view_t;

/* Complete original segment context: shared results/hits, persistent exclusion,
 * radius, terrain mask, optional temporary obstacles and hierarchical query.
 * Reads start/end[0]/[2], clamped locally using game_map and original0.1f;
 * inputs are not changed. Only low8(temporaries)==1 enables setup/cleanup.
 * Normal completion clears radius but leaves filters/results installed.
 * NULL self completes without any access. Returns native1 or diagnosed-1;
 * query counts and hits are in the shared workspace, not the return value.
 * Earlier mutations survive errors. Does not install a world or motion tick. */
int ps2_func_1DB890(const ps2_object_t *self,
                    const ps2_object_segment_query_view_t *view,
                    const float start[3], const float end[3],
                    const int32_t *ids, int32_t id_count,
                    float radius_factor, int32_t temporaries);

typedef struct {
    int32_t *ids;             /* borrowed original9391D0, including bound adjacent words */
    size_t id_slots;          /* physical backing, distinct from logical limit128 */
    int32_t count;            /* shared original gp-7560; workspace stays immovable */
} ps2_object_ignore_workspace_t;

/* Reset count only, leaving the borrowed ID bank unchanged. */
int ps2_func_1DBB80(ps2_object_ignore_workspace_t *workspace);
/* Appends signed16 self ID, then type80 children. The child capacity check
 * follows its append: count127 can write index128 (original9393D0) and reach129.
 * No private spill array is created. Short backing diagnoses before that write,
 * preserving the parent append. NULL self/count>=128 returns0 without append. */
int ps2_func_1DBB90(const ps2_object_t *self, ps2_object_ignore_workspace_t *workspace);
ps2_object_t *ps2_func_1DBE50(ps2_object_t *self);

/* Actual base vt+220, sequentially copying cached+90/+94/+98 rather than
 * current+44/+48/+4C. Returns native status, not an original v0 value. */
int ps2_func_13B360(const ps2_object_t *self, ps2_object_vector_t *position);

/* Complete original candidate clipping against stationary shared records.
 * Resolves record IDs through the actual owner's registry and1DBE50, then
 * calls real vt+114 and BOTH vt+220 getters. Record0 skips the bbox prefilter.
 * Returns the integer adjustment count, or diagnosed-1; may copy the cached
 * position even when returning0 for a sub-epsilon segment. Otherwise point
 * is only committed after adjustments. Shared315110 scratch effects survive
 * errors; no view access beyond workspace/point for a nonpositive count.
 * Does not perform the query, install classes or run the complete integrator. */
int32_t ps2_func_1E2790(const ps2_object_t *self,
                        const ps2_object_point_workspace_t *workspace,
                        float point[3], float vector_scratch[3]);

/* Complete original polyline smoothing. NULL self/node or signed-byte
 * count<3 completes without view access. Own-ID exclusion stays installed
 * at gp-7558; temporaries accumulate until the final original cleanup.
 * Tests each two-step segment with1EE910, keeping blocked intermediate
 * vectors and removing clear ones with1FD6F0. Reads components0/2 without
 * the segment-context map clamp. Errors retain earlier mutations, radius
 * and temporaries; no rollback or partial-success fallback is invented.
 * Native1=completed,-1=diagnosed error, not the original void return. */
int ps2_func_1DBC70(const ps2_object_t *self,
                    const ps2_object_point_query_view_t *view, ps2_path_node_t *node);

typedef struct ps2_object_region_view {
    ps2_region_cache_t *cache;        /* actual owner/world/map+8EEC */
    const float *const *costs;        /* actual world+68 */
    size_t cost_bank_count;           /* native bounds for world+64 */
    int16_t cost_count;               /* actual world+66 */
} ps2_object_region_view_t;

/* Original regional queries, with actual owner/world/map references supplied
 * as an explicit native view, not callbacks or a replacement world.
 * -1 is the only uncached f60 value; other indices use335920 without
 * reading master/cost banks. Misses use the full original generator/cache.
 * 269E50 returns0 for either negative coordinate before any object access.
 * 269F30 queries directed adjacency;269FF0 converts current x then y using
 * the original full-word conversion, without the negative-coordinate gate.
 * Return byte0..255 (including original ordinary0 miss), or-1 diagnosed
 * native error. Earlier cache/f60 mutations survive a later lookup error.
 * No classes, world or gameplay caller are installed by these services. */
int ps2_func_269E50(ps2_object_t *self, const ps2_object_region_view_t *view,
                    int32_t x, int32_t y);
int ps2_func_269F30(ps2_object_t *self, const ps2_object_region_view_t *view,
                    uint32_t first, uint32_t second);
int ps2_func_269FF0(ps2_object_t *self, const ps2_object_region_view_t *view);

typedef struct {
    const struct ps2_terrain_placement *placement; /* actual candidate master vt+3C */
    const struct ps2_terrain_update_view *terrain;
    const ps2_object_region_view_t *regions;
    const ps2_object_point_query_view_t *point;
} ps2_object_perimeter_view_t;

/* Original50-attempt perimeter search, using the shared original RNG.
 * region is full-word except for directed adjacency's low-byte target.
 * Outputs are borrowed, may alias, and retain the last attempted point.
 * RNG32767 selects side4 and leaves both previous outputs unchanged.
 * Calls the actual master vt+3C and candidate object vt+12C; never installs
 * a base fallback for a derived class. Earlier RNG/output/query mutations
 * survive diagnosed errors. 1=found,0=exhausted,-1=diagnosed native error.
 * This service does not construct classes, move objects or issue orders. */
int ps2_func_2699A0(ps2_object_t *self, const ps2_object_perimeter_view_t *view,
                    int32_t region, float *x, float *y, const ps2_object_t *candidate,
                    float center_x, float center_y, float radius_x, float radius_y);

/* Original nonvirtual position store: x/y/z only, no tile/footprint update. */
void ps2_func_2697B0(ps2_object_t *self, float x, float y, float z);
/* Original vt+164 bodies typed as the behavior slot that 276D50 stores in
 * fC8 (ps2_tribe.h types the same bodies as an order head). 1392B0 returns
 * fC8 itself; base 144D00 genuinely returns NULL. */
int ps2_func_1392B0_behavior(const ps2_object_t *self, ps2_behavior_slot_t **slot);
int ps2_func_144D00_behavior(const ps2_object_t *self, ps2_behavior_slot_t **slot);

typedef struct {
    /* Actual member masters' vt+3C placement views, matched by master. */
    const struct ps2_terrain_placement *const *placements;
    size_t placement_count;
    const struct ps2_terrain_update_view *terrain;
    const ps2_object_region_view_t *regions;
    const ps2_object_point_query_view_t *point;
    const struct ps2_object_derived_motion_view *motion; /* member vt+44 */
    float *search_x, *search_y; /* caller-owned original stack scratch */
} ps2_object_member_placement_view_t;

/* Original attached-member placement around self. Iterates 268590 from the
 * last index down; each member searches with 2699A0 around a stack of up to
 * 29 previously placed centers, popping on failure. Once the stack empties,
 * every later member is skipped. A placed member gets 2697B0(self xyz),
 * vt+E8, vt+44(found x/y, self z) and, if vt+164 is non-NULL, writes the
 * point to its behavior state f154/f158. The search outputs persist across
 * members in caller-owned search_x/search_y. Their initial contents are
 * explicit: the original leaves these stack words uninitialized.
 * Returns the placed-count byte, or -1 for a diagnosed native error after
 * earlier mutations. Missing member placement bindings are errors. */
int ps2_func_2697C0(ps2_object_t *self, const ps2_object_member_placement_view_t *view,
                    int32_t region);

typedef struct ps2_object_neighbor_view {
    const ps2_map_objects_t *const *maps; /* actual native sidecars, keyed by owner->registry->map */
    size_t map_count;
    const struct ps2_sprite_creation_view *sprites;
} ps2_object_neighbor_view_t;

/* Original eight-neighbor search and heading/propagation bodies. Resolve the
 * current owner's actual world map on EACH call, including recursion after
 * a refresh callback. Coordinates narrow to signed16 before neighbor steps.
 * Order: U/D/L/R/UL/UR/DL/DR. Keep the first id match even if foreign;
 * owner equality is checked only afterwards. id117/class39 fallback is
 * used only if that first search misses. No regional/search callbacks.
 * 26E230 returns count0..8/-1 and writes each slot in original order.
 * 26E560 skips absent graphic before other resources, requires real vt+2E8
 * except class39, and propagates once per non-NULL slot (no deduplication)
 * for any nonzero FULL-WORD propagate. Returns1/-1; prior effects survive
 * errors. No object/world class is installed. */
int ps2_func_26E230(ps2_object_t *self, const ps2_object_neighbor_view_t *view,
                    ps2_object_t *neighbors[8]);
int ps2_func_26E560(ps2_object_t *self, const ps2_object_neighbor_view_t *view,
                    int32_t propagate);

typedef struct ps2_object_derived_motion_view {
    const ps2_object_motion_view_t *base;
    struct ps2_effect_manager *effects; /* actual owner's world+78 */
    const struct ps2_effect_emission_view *emission;
    const struct ps2_graphic *const *graphics; /* actual owner's world+4C */
    size_t graphic_count;
    const ps2_object_terrain_effect_bank_t *terrain_effects; /* actual world+6C */
    size_t terrain_effect_count;
    int32_t world_timestamp;            /* actual owner's world+18 */
    ps2_scn_region_table_t *regions;     /* actual owner's map region storage */
} ps2_object_derived_motion_view_t;

/* Original type30+ movement, using the actual speed vmethod, base motion,
 * trail masters and terrain tables. Does not install a vtable or backend.
 * The view borrows live resources from the real owner world.
 * Preserves the doubled accumulator on the nonpositive trail-count branch,
 * width-based Y footprint clamp, transition record field asymmetry and
 * cached x/z/y order. 1=completed with terrain height, -1=diagnosed missing
 * resources/methods or callee failure, possibly after partial mutations.
 * No rollback; the caller's height output is unchanged on failure. */
int ps2_func_1DCFE0(ps2_object_t *self, const ps2_object_derived_motion_view_t *view,
                    float x, float y, float z, float *terrain_height);
/* Type50+ extends 1DCFE0: when id>=0 and the truncated tile changes, writes
 * low-byte x/y to offsets6/7 of each non-NULL fD0 record. Other bytes and
 * pointers are preserved. The same completion/error contract applies. */
int ps2_func_197E40(ps2_object_t *self, const ps2_object_derived_motion_view_t *view,
                    float x, float y, float z, float *terrain_height);
/* Building extension clears the previous footprint, calls 197E40, then
 * marks/records the new footprint when tile!=NULL and f130==NULL.
 * The dispatcher selects the original <30/<50/<80/>=80 bodies.
 * Both retain the same partial-mutation/error contract; no class install. */
/* 1CA430 on the ground of a building that is no more (26B710, 26C600). */
int ps2_object_clear_region(ps2_object_t *self);
int ps2_object_mark_region(ps2_object_t *self, ps2_scn_region_table_t *regions);
int ps2_func_26F9E0(ps2_object_t *self, const ps2_object_derived_motion_view_t *view,
                    float x, float y, float z, float *terrain_height);
int ps2_func_367EE0(ps2_object_t *self, const ps2_object_derived_motion_view_t *view,
                    float x, float y, float z, float *terrain_height);

/* Original construction-obstruction transitions, not a building class.
 * 26E940 only deactivates at construction==0 and flag800 clear.
 * 26E9C0 clears flag800, conditionally registers the VISIBILITY word cell
 * (not the obstruction plane), inserts obstruction and records world time.
 * The owner/list/world are reloaded after obstruction callbacks.
 * 1=completed/original skip; -1=diagnosed error, preserving prior mutations. */
int ps2_func_26E940(ps2_object_t *self, ps2_obstruction_view_t *obstructions);
int ps2_func_26E9C0(ps2_object_t *self, ps2_obstruction_view_t *obstructions);

struct ps2_object_initialization_view;
/* Complete type80 constructor body; delegates enabled initialization to
 * 26BA70 and uses the actual shared visibility plane for footprint insertion.
 * Exposed as a body only: no building class or vtable is installed. */
int ps2_func_26B360(ps2_object_t *self,
                    const struct ps2_object_initialization_view *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z);
/* Original type80 building initializer body. Calls the actual base initializer,
 * state/graphic virtuals, terrain/obstruction/overlap services, child factories
 * and three action-list allocations in original order. Child definitions and
 * factories use the original master/owner arguments, while later decisions
 * reload self's live master/owner after callbacks. Does not install a building
 * class or a partial method table. Prior mutations survive errors. */
int ps2_func_26BA70(ps2_object_t *self,
                    const struct ps2_object_initialization_view *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z);

typedef struct ps2_object_initialization_view {
    const ps2_object_graphic_view_t *graphics;
    const ps2_object_derived_motion_view_t *motion;
    const struct ps2_graphic_sound_view *sounds;
    ps2_path_world_view_t *paths; /* actual game world's path storage/list */
    ps2_object_action_pool_t *actions; /* actual global10B68F0 */
    ps2_behavior_pool_t *behaviors;
    ps2_behavior_point_pool_t *behavior_points;
    const struct ps2_object_neighbor_view *neighbors;
    const struct ps2_object_overlap_view *overlap;
    const struct ps2_building_terrain_view *building_terrain;
} ps2_object_initialization_view_t;

typedef struct ps2_object_destruction_view {
    ps2_object_registry_t *const *game_world; /* actual game+404, reloaded on use */
    ps2_obstruction_view_t *obstructions;   /* actual global gp-757C */
    const struct ps2_sprite_creation_view *sprites;
    const ps2_object_vtable_t *base_vtable; /* actual base class, wrapper2639D0 only */
} ps2_object_destruction_view_t;

/* Original base destructor and deleting wrapper. Borrow actual global
 * services: owner is cleared BEFORE spatial/obstruction/group removal.
 * The body does not free self or release a pool slot. The wrapper installs
 * the supplied real base vtable and frees malloc-compatible self only for
 * positive signed16 mode. Never bind it as a derived/pool destructor.
 * A tile with f0F!=0 retains self->tile, as indexed deletion owns removal.
 * Status1/-1; failures preserve prior effects and do not free self. */
int ps2_func_2637C0(ps2_object_t *self, const ps2_object_destruction_view_t *view);
int ps2_func_2639D0(ps2_object_t *self, const ps2_object_destruction_view_t *view, int32_t mode);

typedef struct ps2_object_overlap_view {
    const int32_t *const *game_mode; /* borrowed actual application's mode binding, reloaded */
    const ps2_object_destruction_view_t *destruction;
} ps2_object_overlap_view_t;

/* Original building overlap removal. Player/master arguments truncate to
 * signed16; force remains a full word. Traverses the actual tile buckets
 * in row/column/slot order, with strict original footprint comparisons.
 * Force or application mode7 dispatches 1D09C0 and revisits a swapped slot;
 * otherwise invokes each object's actual vt+7C. The application binding
 * must track replacement of the actual global application.
 * 1=completed/original skip; -1=diagnosed error, preserving prior effects.
 * Does not install a class or substitute a derived deleting wrapper. */
int ps2_func_30FF80(ps2_object_registry_t *self, const ps2_object_overlap_view_t *view,
                    int32_t player, int32_t master, int32_t force, float x, float y);

/* Original base initializer/reset bodies using real borrowed world
 * services and actual virtual methods. Does not install any object class.
 * 263700 resets only the original fields, calling 263A30 iff enabled!=0.
 * 263A30 performs resource grants, ID selection, graphic/RNG/motion,
 * owner registration and current-owner creation sound in original order.
 * Missing methods/resources are diagnosed; partial mutations survive.
 * 1=completed, -1=diagnosed failure. Pool type is supplied by the allocator. */
int ps2_func_263700(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z);
int ps2_func_263A30(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z);
/* Shared flag4/angle RNG step of263A30; leaves nonrandom graphics unchanged. */
int ps2_object_randomize_heading(ps2_object_t *self);
/* Type20 extends the base initialization: clears f68/flag1, creates the
 * real sprite list through vt+2D0 when absent, then re-adds the standing
 * graphic through vt+4C. The factory allocates owned list storage; clear
 * its nodes with 1824A0 before freeing that storage. NULL on diagnosed
 * allocation failure. No object class/vtable is installed here. */
struct ps2_sprite_list *ps2_func_2641D0(ps2_object_t *self);
int ps2_func_151A80(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z);
int ps2_func_151BB0(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z);

/* Original type25 lifecycle. Initialization borrows the actual world's
 * initialization view; refresh uses its actual spatial sidecar. These
 * bodies do not construct/install an object class. All status methods
 * return1/-1, preserving earlier mutations on diagnosed failures. */
int ps2_func_1A9F40(ps2_object_t *self, const ps2_object_master_t *master,
                    ps2_object_player_t *owner, int32_t enabled,
                    ps2_object_t *source, float x, float y, float z);
int ps2_func_1AA370(ps2_object_t *self, const ps2_object_master_t *master,
                    ps2_object_player_t *owner, float x, float y, float z);
int ps2_func_1AA8A0(ps2_object_t *self);
/* Factory status1 with *result=NULL is the original full-list/pool skip.
 * On native failure result retains a partially initialized reserved object,
 * if any; it is not silently discarded or recycled without a destructor. */
int ps2_func_1C48C0(const ps2_object_master_t *master,
                    ps2_object_player_t *owner, ps2_object_t *source,
                    float x, float y, float z, ps2_object_t **result);
int ps2_func_267EB0(ps2_object_t *self);
int ps2_func_268070(ps2_object_t *self);
int ps2_func_268200(ps2_object_t *self, int32_t state);
int ps2_func_267DD0(ps2_object_t *self);
int ps2_func_267E60(ps2_object_t *self);
/* Original vt+80 of type70/buildings2796E0: class0x2A, or class0x3A with
 * carried amount >0, are no-ops; otherwise the base267E60. */
int ps2_func_2796E0(ps2_object_t *self);
/* Original type70 vt+358 2742C0: classes0x3A/1/0x2A no-op; otherwise sets
 * flag0x200 (26AD30) and calls the live vt+80. */
int ps2_func_2742C0(ps2_object_t *self);
/* Original building vt+358 26E710: flag0x200, then26E750. 26E750 clears
 * player bits (26A540) before deselection, refunds each flagged master
 * cost scaled by the unbuilt fraction (state<2 and hp>=1; 1 when flag0x800
 * and hp>0; clamped to1) through owner vt+7C(..,0), zeroes hp, calls vt+7C
 * when state<2 and flag0x800, then owner vt+158(6,-1,0,f178,-1,x,y). */
int ps2_func_26E750(ps2_object_t *self);
int ps2_func_26E710(ps2_object_t *self);
/* Original TRIBE player vt+158 2E1870 with an absent AI (player+1B6C NULL)
 * is a no-op; present AI paths (284410/299EF0) are diagnosed, not ported. */
int ps2_func_2E1870(ps2_object_player_t *self, int32_t event, int32_t a2, int32_t a3,
                    int32_t value, int32_t t1, float x, float y);

/* Borrowed services for the type70 owner change. game/game_notify are the
 * live gp-7640 object and its vt+48 (message0xDAC8 after a limit kill). */
typedef struct ps2_object_owner_change_view {
    const ps2_object_graphic_view_t *graphics;      /* vt+4C */
    const struct ps2_object_damage_view *damage;    /* vt+34 */
    const struct ps2_action_queue_view *queue;      /* 13AB90 vt+310 */
    const int32_t *app_f9BC;                        /* 2E00D0 via1880A0 */
    ps2_behavior_vt5C_t behavior_vt5C;              /* 150F50 */
    void *game;
    int (*game_notify)(void *game, int32_t message, int32_t player);
    const struct ps2_object_production_cancel_view *production; /* building vt+B8 */
} ps2_object_owner_change_view_t;
/* Original13AB90: vt+B8(owner), base267530, then vt+310(NULL). */
int ps2_func_13AB90(ps2_object_t *self, ps2_object_player_t *owner,
                    const ps2_object_owner_change_view_t *view);
/* Original type70 vt+58 274970. Recolors the nine fD0 records (only when
 * id>=0), delegates class1 to13AB90, else: missing destination master is a
 * no-op; deselect, 2643C0, owner vt+114/vt+110, vision removal, 272A90
 * -1/+1 around the owner store, hp reset to the old master maximum with
 * vt+34, proportional hp, standing vt+4C, vt+34, reveal, 264290, queue
 * reset150F50(world time), vt+168 0x20B, and for pool type0x46 over the
 * 2E00D0 limit vt+358 plus game vt+48(0xDAC8, number). */
int ps2_func_274970(ps2_object_t *self, ps2_object_player_t *owner,
                    const ps2_object_owner_change_view_t *view);
/* Original2E01E0 affordability checks all slots, including unpaid ones,
 * optional building f1A0 and population11/4/32/80. Failure starts atFFFF.
 * Pending flags independently subtract player3C and4C for currencies0..3.
 * 2E03F0 forwards NULL/skip_population/0/0, then directly debits paid slots
 * of the original master, not the alternate. Neither aggregates repeated
 * currencies. 1=affordable/paid,0=original refusal,-1=diagnosed binding error. */
int ps2_func_2E01E0(const ps2_object_player_t *, int16_t, float,
                   uint16_t *, uint32_t, uint32_t, uint32_t);
int ps2_func_2E03F0(ps2_object_player_t *, int16_t, float, uint32_t);
/* Original TRIBE player helpers. 2E04D0 refunds the three cost slots of a
 * type>=0x46 master (signed id>=0 with nonzero mode) into resources; lower
 * types do nothing. 2E6C60 stores minus the storage amounts of id4 (0 for a
 * NULL master). Out-of-native-bank ids/resources and a NULL refund master
 * (an original fault) are diagnosed. */
int ps2_func_2E04D0(ps2_object_player_t *self, int16_t id);
int ps2_func_2E6C60(const ps2_object_player_t *self, int32_t id, float *out);
/* Original building production queue release26FF60: only when f157==0,
 * frees a non-NULL f150 (native free), clears it and sets f156=0. */
void ps2_func_26FF60(ps2_object_t *self);
/* Original building research entry26FC20: allocate366B70, construct363410,
 * clear f12C via138D10 and insert/begin139430. Returns original0 on pool
 * exhaustion,1 after submission, or -1 on a diagnosed native binding error. */
int ps2_func_26FC20(ps2_object_t *self, int16_t tech, int32_t notification,
                    const struct ps2_action_queue_view *view);
/* Original building/creatable work-state hierarchy. Only an admitted
 * production branch in26EC90 clears the optional flag; mode is unused. */
int ps2_func_270900(ps2_object_t *, int16_t *, int16_t *);
int ps2_func_2794A0(ps2_object_t *, int16_t *, int16_t *, int16_t *);
int ps2_func_26EC90(ps2_object_t *, int16_t *, int16_t *, int16_t *,
                   uint8_t *, int32_t);
typedef struct ps2_object_production_cancel_view {
    const struct ps2_action_queue_view *queue;      /* 138D10 on f14C */
    void *game;                                     /* gp-7640 */
    int (*game_notify)(void *game, int32_t message, int32_t player, int32_t value); /* vt+44 */
} ps2_object_production_cancel_view_t;
/* Original26FCC0: cap total15, reduce quantity until2E03F0 pays, reserve
 * quantity*-storage4 through owner7C(mode0), grow15 and merge only the last
 * matching entry. Full queue uses shared game84 view (queue field unused).
 * Full-word quantity is preserved until native short/byte stores.
 * 1=queued,0=original refusal/full,-1=diagnosed error without invented rollback. */
int ps2_func_26FCC0(ps2_object_t *, int16_t, int32_t,
                   const ps2_object_production_cancel_view_t *);
/* Original building production cancel270530: for each of f157 queue
 * entries, count x2E04D0 refunds and owner vt+7C(0x50, count*-2E6C60, 0);
 * pending research f154!=-1 sends game vt+44(0x7D, number, f154) and
 * resets it; then f157=0, 138D10(f14C), f158=0, f159++ and26FF60. */
int ps2_func_270530(ps2_object_t *self, const ps2_object_production_cancel_view_t *view);
/* Original26FFB0: takes up to `quantity` units of that id out of its last
 * queue run and refunds them; the first run gone also stops the training. */
int ps2_func_26FFB0(ps2_object_t *self, int16_t id, int32_t quantity,
                    const ps2_object_production_cancel_view_t *view);
/* Original 2701D0: takes the unit at a place of the training queue out, from 0. */
int ps2_func_2701D0(ps2_object_t *self, int32_t place,
                    const ps2_object_production_cancel_view_t *view);
/* Original 26A300: one more object that the searches of self may cross. */
int ps2_func_26A300(ps2_object_t *self, int32_t id);
/* Original type70 vt+B8 1950D0: base13AA40 on the action list, then for a
 * live behavior slot its state vt+5C(0) and target cancellation14BCE0. */
int ps2_func_1950D0(ps2_object_t *self, ps2_object_player_t *owner,
                    const ps2_object_owner_change_view_t *view);
/* Original building vt+B8 270EF0: master ids0x32/0xC7/0x114 do nothing;
 * otherwise1950D0, then with a f12C head action 1397A0 (result ignored) and
 * 138D10(f12C), else production cancel270530. */
int ps2_func_270EF0(ps2_object_t *self, ps2_object_player_t *owner,
                    const ps2_object_owner_change_view_t *view);

typedef struct {
    const struct ps2_terrain_placement *placement; /* produced master's actual vt+3C */
    const struct ps2_terrain_update_view *terrain;
} ps2_object_spawn_search_view_t;

/* Original building exit-point probes. 272880 tries (x,y), then cumulative
 * y-=dy, x+=dx, y+=dy with vt3C(NULL,1,1,1,0,0,1,NULL,NULL); 2729D0 tries
 * one point with height object self. A zero result byte writes both outputs
 * and returns1; otherwise0 (outputs untouched), -1 diagnosed. */
int ps2_func_272880(ps2_object_t *self, const ps2_object_spawn_search_view_t *view,
                    const ps2_object_master_t *master, float *out_x, float *out_y,
                    float x, float y, float dx, float dy);
int ps2_func_2729D0(ps2_object_t *self, const ps2_object_spawn_search_view_t *view,
                    const ps2_object_master_t *master, float *out_x, float *out_y,
                    float x, float y);
/* Original complete 271B40 building exit search. Marks the four outer
 * corners blocked by class0x1B (two332C90 probes each), selects the
 * requested point or (x==-1, f15B, f168!=id) the f15C/f160 rally point as
 * preference, then scans the original seven edge segments in pass1
 * (preference-gated) and pass2 (skipped when the preference x is -1), and
 * finally the unit-step ring at half-size+0.5 with2729D0. Infinite NaN
 * spans are not guarded, as in the original. 1 found /0 none /-1 error. */
int ps2_func_271B40(ps2_object_t *self, const ps2_object_spawn_search_view_t *view,
                    const ps2_object_master_t *master, float *x, float *y);

/* Original vector-buffer growth/clear and pool dispatcher, not pathfinding.
 * The native array uses malloc/free, without the PS2 C++ runtime cookie.
 * Growth preserves count and existing entries, zeroes the rest, and
 * leaves all other object fields intact. Nonpositive requests do nothing;
 * otherwise count must fit the old buffer and new capacity.
 * Growth: 1=allocated, 0=original no-growth branch, -1=diagnosed failure.
 * Clear: 1=completed, -1=invalid object; 369AA0 skips pools below30.
 * Invalid counts or requests above32767 are diagnosed before allocation. */
int ps2_func_1DEDB0(ps2_object_t *self, int32_t capacity);
int ps2_func_1DED60(ps2_object_t *self);
/* vt+1E4: a point to go through before the place of the next order. */
int ps2_func_1DEB80(ps2_object_t *self, float x, float y, float z);
/* Original vt+1E8 tail-dispatch through the actual object's vt+1EC. */
int ps2_func_1DEDA0(ps2_object_t *self);
typedef struct {
    ps2_path_world_view_t *world;     /* actual global game's world+404 */
    float *vector_scratch;           /* actual shared E4A088 vector */
    int (*reset_vectors)(ps2_object_t *self); /* actual object vt+1E8 */
} ps2_object_motion_request_view_t;

/* Full original1DF530 polyline/controller request, not a pathfinder or
 * integrator. Callbacks/resources are borrowed from the actual class/game.
 * Returns1, original allocation-miss0, or diagnosed native-1. Prior
 * mutations survive failure; no class/vtable is constructed here. */
int ps2_func_1DF530(ps2_object_t *self, const ps2_object_motion_request_view_t *view,
                    int32_t target_id, int32_t flag1, int32_t flag2, int32_t node_id,
                    float x, float y, float z, float range);
int ps2_func_369AA0(ps2_object_t *self);
/* Complete derived reset and type30 initializer bodies. The reset calls
 * the real vt+1EC and releases path chains/pairs through their pools.
 * 1DBEA0 preserves the original two resets and enabled32 behavior.
 * 1DC180 adds flag2 random continuous angle (no discrete clamp), then
 * always refreshes vt+2E8. Missing methods/resources fail explicitly,
 * preserving preceding mutations. No class/world is installed. */
int ps2_func_1E3710(ps2_object_t *self, ps2_path_world_view_t *paths);
int ps2_func_1DBEA0(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z);
int ps2_func_1DC180(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z);
/* Type40 clears C8 before the inherited reset, then initializes C5/CC
 * through real vt+324. Type50 also clears D0/C6/C7/F4/F8 before that
 * initialization, then FC/flag80 afterward. Missing/exhausted action
 * storage is diagnosed, including the original NULL assignment to CC.
 * Same completion/error contract as the derived initializers above. */
int ps2_func_139A10(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z);
int ps2_func_139C80(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z);
int ps2_func_194C60(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z);
int ps2_func_194E90(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z);
/* Type70 keeps the inherited reset/initialization and actual vt+374.
 * Cost grants dispatch through the supplied player's real vt+7C; never
 * substitute the RGE body for TRIBE. Native failures retain mutations,
 * including an allocated C8. Does not install a class or own the pools. */
int ps2_func_272C20(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z);
int ps2_func_272E80(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z);

/* Original speed queries at vt+114. Base uses master+A4, multiplying by
 * graphic+1C only when it is not <=0 (including NaN). Derived returns0
 * for positive f124 without reading master/graphic. Does not install a
 * vtable or initialize objects. 1=completed, -1=diagnosed invalid input. */
int ps2_func_1DEA80(const ps2_object_t *self, float *speed);
int ps2_func_2796A0(const ps2_object_t *self, float *speed);
/* Original motion stop: zero both pair heights through the actual virtuals,
 * clear vt+144's full-word 0x40 flag, then release26A420's owned vector payload.
 * The two height setters allocate an actual1FC3B0 pair only for nonzero
 * values; neither substitutes a class nor allocates on a zero/null pair.
 * 152190 is the genuinely empty base vt+274, not a derived fallback. */
int ps2_func_152190(ps2_object_t *self, ps2_path_pools_t *paths);
int ps2_func_1DFEF0(ps2_object_t *self, ps2_path_pools_t *paths, float value);
int ps2_func_1DFF80(ps2_object_t *self, ps2_path_pools_t *paths, float value);
int ps2_func_1DEB30(ps2_object_t *self, int32_t enabled);
int ps2_func_1E02D0(ps2_object_t *self, ps2_path_pools_t *paths);

typedef struct ps2_object_audio_view {
    const ps2_object_registry_t *game_world; /* actual game+404, borrowed */
    float camera_x, camera_y;           /* selected player+C6C/+C70 */
    float world_fA4;                    /* object owner's world+A4 */
    int32_t viewport_height;            /* game+6C -> +34 */
    uint8_t map_f8ECD, map_f8ECE;        /* object owner's map, original bytes */
} ps2_object_audio_view_t;

/* Complete original sound spatialization, not screen rendering or playback.
 * The view carries actual world/camera fields, not constructed classes.
 * The original 186010 selector resolves the player from game_world.
 * Genuinely absent world/player/visibility is an original skip leaving
 * BOTH outputs unchanged. Filtered/outside objects instead write0/-5000.
 * Otherwise preserves SDK float32 conversions, signed-word wrapping, pan
 * clamp/attenuation correction and return threshold. Outputs may alias.
 * 1=original audible result, 0=original skip/inaudible, -1=diagnosed missing
 * native inputs or zero viewport on a path actually requiring division.
 * Does not read master. Inputs/storage must remain live and stable. */
int ps2_func_26A700(const ps2_object_t *self, const ps2_object_audio_view_t *view,
                    int32_t *pan, int32_t *attenuation);
/* Original production sound 26F8A0. sound is the caller-resolved actual
 * owner+8->B98->44->65C pointer; NULL is the original skip, as is an
 * inaudible/absent 26A700 result. Plays with both filters -1.
 * 1=played/completed, 0=original skip, -1=diagnosed native error. */
typedef struct ps2_object_production_sound_view {
    const ps2_object_audio_view_t *audio;
    const ps2_sound_t *sound;
    const ps2_sound_view_t *playback;
} ps2_object_production_sound_view_t;
int ps2_func_26F8A0(const ps2_object_t *self, const ps2_object_production_sound_view_t *view);
/* Original 186010 player selection from game+404. Bounds use the actual
 * native player array size (zero represents original nonpositive count).
 * NULL world, invalid current index and a NULL slot are genuine absences.
 * Native status1 plus *player=NULL for absence; -1 diagnoses missing output
 * or a missing array for an otherwise valid index. Does not select a default. */
int ps2_func_186010(const ps2_object_registry_t *world, ps2_object_player_t **player);

/* Player vt+0x64. Returns NULL for original filtered ids or missing masters.
 * Missing native factories/methods and invalid input produce diagnostics.
 * A created object remains owned by its factory, including on an error. */
ps2_object_t *ps2_func_2DCC30(ps2_object_player_t *self, int16_t type, uint8_t state,
                             float x, float y, float z, float angle);

/* Building work: 1 = complete/inactive, 0 = unfinished, -1 = native error.
 * A foundation still off the map (flag 0x800) is an error: whoever builds it
 * calls 26E9C0 and 271220 first (ps2_action_build_view_t.start). */
int ps2_func_26EAB0(ps2_object_t *self, float amount);

#ifdef _arch_dreamcast
enum {
    PS2_POOL_NORMAL_COUNT = 3800,
    PS2_POOL_TYPE10_COUNT = 3000,
    PS2_POOL_TYPE60_COUNT = 80,
    PS2_POOL_TYPE25_COUNT = 500
};
#else
enum {
    PS2_POOL_NORMAL_COUNT = 3800,
    PS2_POOL_TYPE10_COUNT = 3000,
    PS2_POOL_TYPE60_COUNT = 200,
    PS2_POOL_TYPE25_COUNT = 500
};
#endif

/* DC: the large pools keep the original limits but get their storage in
 * immovable blocks on first use; a map with few objects does not pay for the
 * rest. Blocks stay allocated until ps2_object_pool_release. */
enum {
    PS2_POOL_BLOCK_OBJECTS = 32,
    PS2_POOL_NORMAL_BLOCKS = (PS2_POOL_NORMAL_COUNT + PS2_POOL_BLOCK_OBJECTS - 1) /
                             PS2_POOL_BLOCK_OBJECTS,
    PS2_POOL_TYPE10_BLOCKS = (PS2_POOL_TYPE10_COUNT + PS2_POOL_BLOCK_OBJECTS - 1) /
                             PS2_POOL_BLOCK_OBJECTS,
    PS2_POOL_TYPE25_BLOCKS = (PS2_POOL_TYPE25_COUNT + PS2_POOL_BLOCK_OBJECTS - 1) /
                             PS2_POOL_BLOCK_OBJECTS
};

struct ps2_object_pool {
    ps2_object_t *normal[PS2_POOL_NORMAL_BLOCKS];
    ps2_object_t *type10[PS2_POOL_TYPE10_BLOCKS];
    ps2_object_t type60[PS2_POOL_TYPE60_COUNT];
    ps2_object_t *type25[PS2_POOL_TYPE25_BLOCKS];
    const ps2_object_vtable_t *type25_vtable; /* 1C48C0 uses the class of the slot */
    int32_t recycled, next, remaining; /* gp-0x71D4, -0x71D0, -0x71CC */
};

/* Original pool bookkeeping, not object construction. The owner must supply
 * the original native constructors/vtables before factories use these slots.
 * Reset only clears pool_type and counters; it does not destroy live objects. */
void ps2_func_366F90(ps2_object_pool_t *pool);
/* Native storage helpers. Slot access allocates the zeroed block on demand;
 * NULL is a diagnosed bad index or out of memory. Release frees the blocks,
 * not the pool itself, and does not destroy live objects. */
ps2_object_t *ps2_object_pool_normal_slot(ps2_object_pool_t *pool, size_t index);
ps2_object_t *ps2_object_pool_type10_slot(ps2_object_pool_t *pool, size_t index);
ps2_object_t *ps2_object_pool_type25_slot(ps2_object_pool_t *pool, size_t index);
void ps2_object_pool_release(ps2_object_pool_t *pool);
ps2_object_t *ps2_func_367230(ps2_object_pool_t *pool, uint8_t type);

/* Native result: 0 = released (or NULL), -1 = invalid/missing native service.
 * Unlike the original, foreign pointers and double releases are diagnosed. */
int ps2_func_367470(ps2_object_pool_t *pool, ps2_object_t *object);
/* Complete the same native bookkeeping after a successful typed destructor,
 * without calling the vtable destructor again. 0/-1, including normal-pool
 * fallback slots for type10. Does not destroy object-owned state. */
int ps2_object_pool_release_destroyed(ps2_object_pool_t *pool,
                                      ps2_object_t *object);

/* Master factories for pool types 20 and 80. Require a fully ported native
 * vt+0x0C initializer; an absent one fails without consuming a pool slot. */
ps2_object_t *ps2_func_1C2DC0(const ps2_object_master_t *master,
                             ps2_object_player_t *owner, float x, float y, float z);
ps2_object_t *ps2_func_2D5E60(const ps2_object_master_t *master,
                             ps2_object_player_t *owner, float x, float y, float z);

enum { PS2_OBJECT_REGISTRY_CAPACITY = 10000 }; /* func_32E8C0 */

struct ps2_object_registry {
    ps2_object_t *objects[PS2_OBJECT_REGISTRY_CAPACITY]; /* world+0xB0 */
    int32_t capacity;                  /* world+0x9CF4 */
    int32_t cursor;                    /* world+0x88 */
    int32_t forced_id;                 /* world+0x8C */
    uint8_t forced;                    /* world+0x90 */
    int32_t count;                     /* world+0x9CF0 */
    const ps2_object_registry_vtable_t *vtable;
    ps2_scn_map_t *map;                /* world+0x3C, borrowed active map */
    uint32_t *visibility_tiles;        /* DC: borrowed original shared word plane */
    int32_t visibility_disabled;       /* DC: original global update gate */
    const struct ps2_los_tables *los_tables; /* DC: borrowed original static span tables */
    int16_t current_player;            /* world+0x98 */
    size_t player_count;               /* DC: bounds for world+0x54 */
    ps2_object_player_t **players;      /* world+0x54, borrowed player array */
    const ps2_scn_region_table_t *region_table; /* DC: borrowed original map+8ED0..8EDC metadata */
    int32_t timestamp;                 /* world+0x18 */
    int16_t step_ms;                   /* world+0x20, frame delta in ms */
    uint8_t mode;                      /* world+0x31 */
    int32_t ai_active_player;          /* world+0x9D04, AI timer player gate */
    uint32_t ai_player_time[PS2_SCN_MAX_PLAYERS]; /* world+0x9D08[player] */
    const ps2_object_initialization_view_t *initialization; /* borrowed actual services */
    ps2_map_objects_t *map_objects;     /* borrowed sidecar for this world's map */
    const struct ps2_group_view *groups; /* borrowed actual world group lists/workspace */
    uint8_t several_screens;            /* DC: a game of two consoles */
    struct ps2_hidden_ground *hidden_ground; /* DC: only then, may be NULL; ps2_terrain.h */
    /* DC: a bit for each slot of `objects` that 332F60 filled and 333000 has
     * not emptied: a quarter of the 10000 are in use, spread everywhere. */
    uint32_t used[(PS2_OBJECT_REGISTRY_CAPACITY + 31) / 32];
};

/* DC: the first slot from i on with an object, or the capacity. What is
 * created or removed after i during a walk is taken into account. */
static inline int32_t ps2_object_registry_next(const ps2_object_registry_t *self, int32_t i) {
    while(i < self->capacity) {
        uint32_t left = self->used[i >> 5] >> (i & 31);
        if(left == 0) {
            i = (i | 31) + 1;
            continue;
        }
        for(; (left & 1u) == 0; left >>= 1)
            ++i;
        return i;
    }
    return self->capacity;
}

/* Startup initialization of the registry/map/visibility view, not a world.
 * Clears borrowed references without destroying objects, map or word plane. */
void ps2_object_registry_init(ps2_object_registry_t *registry);
/* Negative/out-of-range IDs are ordinary lookup misses, as in the original. */
ps2_object_t *ps2_func_332E60(const ps2_object_registry_t *registry, int32_t id);
/* Original314550 scans the named player's private master task list.
 * Query fields use low8 bits; stored f06/f08 remain signed16. */
int ps2_func_314550(const ps2_object_registry_t *world, int32_t player,
                    int32_t master_id, uint32_t kind, uint32_t work);
/* Selects an ID, without registering/reserving an object in its slot.
 * On exhaustion the original returns capacity (out of range); DC diagnoses
 * the failure and returns -1, preserving the original cursor update. */
int32_t ps2_func_332EA0(ps2_object_registry_t *registry);

/* Dense player object lists: caller owns the item buffer and objects.
 * Full compares signed counts, as the original factory gate does.
 * Append returns its slot index, or -1 on failure; it does not set +0x26.
 * Remove prefers a valid supplied index, otherwise searches for object.
 * Native remove result: 1 = removed, 0 = frozen/missing, -1 = invalid list. */
int ps2_func_1EBA00(const ps2_object_list_t *list);
int ps2_func_1EBAA0(ps2_object_list_t *list, ps2_object_t *object);
int ps2_func_1EBB10(ps2_object_list_t *list, ps2_object_t *object, int16_t index);

/* Original dense-list master query. Match signed master ids against the
 * full requested word; state filtering uses the low byte. Either coordinate
 * exactly -1 returns the first match; otherwise choose the nearest, retaining
 * the first on ties and replacing it on unordered/NaN comparisons.
 * The optional reference uses the actual regional view/cache. These borrowed
 * objects are not cloned or registered. Output is NULL on miss/error.
 * 1=found, 0=miss, -1=diagnosed invalid native list/binding. */
int ps2_func_1EC350(const ps2_object_list_t *list, int32_t master_id,
                    int32_t filter_state, uint32_t state, ps2_object_t *reference,
                    const ps2_object_region_view_t *regions, float x, float y,
                    ps2_object_t **result);

/* Node lists own their allocated nodes, not their object payloads.
 * Insert at head; duplicates and NULL payloads retain original semantics.
 * Remove a supplied member node (ignoring object), or search the payload.
 * Native result: 1 = removed, 0 = empty/missing, -1 = invalid/foreign node.
 * Allocation failure is diagnosed and leaves the list unchanged. */
int ps2_func_1EC970(ps2_object_linked_list_t *list);
int ps2_func_1EC9E0(ps2_object_linked_list_t *list);
ps2_object_node_t *ps2_func_1ECAE0(ps2_object_linked_list_t *list, ps2_object_t *object);
int ps2_func_1ECA30(ps2_object_linked_list_t *list, ps2_object_t *object,
                    ps2_object_node_t *node);

/* 1ECBD0/1ECBF0/1ECD00: borrowed cells and objects, no ownership transfer.
 * The native list has the original fixed 200-slot capacity. Init preserves
 * unused slots; removal swaps the last occupied entry and clears its slot. */
int ps2_func_1ECBD0(ps2_object_footprint_list_t *list, ps2_object_player_t *owner);
int ps2_func_1ECBF0(ps2_object_footprint_list_t *list, ps2_object_t *object,
                    const uint32_t *cell);
int ps2_func_1ECD00(ps2_object_footprint_list_t *list, ps2_object_t *object);
/* Whoever stops seeing an object of the list gets a memory of it. The 0x20D
 * that a computer gets too says nothing that its explored map does not. */
int ps2_func_1ECE10(ps2_object_footprint_list_t *list);

/* Original player statistics update. 1 = counted, 0 = original skip branch,
 * -1 = invalid native table. Counter arithmetic preserves 16-bit wrapping. */
int ps2_func_207AB0(ps2_object_player_t *self, int32_t id, int32_t amount);
int ps2_func_207C30(ps2_object_player_t *self, int32_t id, int32_t amount);

/* RGE registration bodies, not TRIBE's AI/special-list overrides.
 * Callers retain ownership of item buffers and objects.
 * Add returns the player list index, world add/remove return 1 (remove: 0
 * for an out-of-range id), and reassign returns the new player list index.
 * Native errors return -1 with diagnostics; prior bookkeeping may have run.
 * Reassignment requires the owner's actual native virtual methods. */
int ps2_func_2077B0(ps2_object_player_t *self, ps2_object_t *object,
                    uint8_t flag1, uint8_t flag4);
/* True when an add result of -1 is 1EBAA0's original full-list skip (the
 * object stays registered in the world with player_index -1), not an error. */
int ps2_object_player_add_skipped(const ps2_object_player_t *self, int index,
                                  uint8_t flag1, uint8_t flag4);
int ps2_func_207890(ps2_object_player_t *self, ps2_object_t *object,
                    uint8_t flag1, uint8_t flag4, int16_t index);
int ps2_func_332F60(ps2_object_registry_t *self, ps2_object_t *object);
int ps2_func_333000(ps2_object_registry_t *self, int32_t id);
int ps2_func_264120(ps2_object_t *self);
extern const ps2_object_player_vtable_t ps2_rge_object_player_vtable;
extern const ps2_object_registry_vtable_t ps2_rge_object_registry_vtable;

/* RGE vt+0x7C, not the TRIBE override: 1 = updated, 0 = original id skip,
 * -1 = invalid native storage. mode is ignored by the base implementation. */
int ps2_func_204160(ps2_object_player_t *self, int16_t id, float amount, uint32_t mode);
/* Original dead-unit reservation: non-gaia players (player+0xBA0 != 0) stop
 * at 50 live reservations (+0x1B2E); 1 = reserved, 0 = refused. */
int ps2_func_208260(ps2_object_player_t *self);
/* Original reservation release, with signed16 wrapping and no zero clamp. */
int ps2_func_2082A0(ps2_object_player_t *self);
/* Original class-selected resource37/40 count, written directly rather
 * than through vt+7C. Other classes do not access the owner.
 * 1 = completed/unchanged, -1 = diagnosed invalid native storage. */
int ps2_func_272A90(ps2_object_t *self, float amount);
/* Object resource initialization: 1 = completed, -1 = native error.
 * 264220 keeps the last mode-0 slot whose id is not -1.
 * 264290 applies nonnegative mode-1/2 slots through the owner's actual
 * vt+0x7C. This is not a class initializer or a TRIBE fallback. */
int ps2_func_264220(ps2_object_t *self);
int ps2_func_264290(ps2_object_t *self);
/* Destructor prerequisite: refund mode-2 master storage through the owner's
 * actual vt+0x7C, in slot order. No TRIBE substitute is installed here. */
int ps2_func_2643C0(ps2_object_t *self);
/* Original 264330: the mode-2-only inverse of 2643C0, adding +amount for
 * each slot with id>=0 through the owner's actual vt+0x7C(..,0). */
int ps2_func_264330(ps2_object_t *self);

/* Borrowed actual services for the RGE master change (all objects). */
typedef struct ps2_object_master_change_view {
    const struct ps2_object_damage_view *damage;    /* vt+34 argument */
    const struct ps2_object_graphic_view *graphics; /* vt+4C argument */
    const struct ps2_sprite_creation_view *sprites; /* 1DCAA0 vt+2E8 argument */
    ps2_obstruction_view_t *obstructions;           /* actual global gp-757C */
} ps2_object_master_change_view_t;
/* Original RGE master change 267A80. Only state<3: 2643C0; hp temporarily
 * set to the OLD master maximum (proportional hp new*hp/old computed
 * first); state2 vt+34; with a tile (+18) vt+F8(owner,0,-1,0); 207AB0 and
 * 207C30(old id,-1); 1EDF20; master store; 207AB0/207C30(new id,+1); with
 * a tile vt+F4(owner,0,-1,0); 1EDA80; vt+4C(new standing graphic, even
 * NULL); proportional hp; state2 vt+34; 264330. state>=3 is a no-op.
 * 1 = completed, -1 = diagnosed missing service after preceding changes. */
int ps2_func_267A80(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_object_master_change_view_t *view);
/* Original 1DCAA0: 267A80, then f70/f74/f78/f84/f80 = 0 (also after the
 * state>=3 no-op) and the live vt+2E8. */
int ps2_func_1DCAA0(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_object_master_change_view_t *view);
/* Original vt+6C family: a type upgrade (2056E0), NOT a master change. The
 * object keeps its own master, whose table entry then receives the new data;
 * only the vision, hitpoints, damage graphics and current graphic follow.
 * 267C20: placed state2 objects vt+F8(owner,0,-1,0) then vt+F4(owner,0,
 * (int)new los,0); hp = new max*(short)hp/old max in integers (unchanged
 * when the old max is0); state2 vt+34 with hp at the OLD maximum; standing/
 * dying graphic remap through vt+4C with the final hp; state2 vt+34 again
 * while the new master is installed; the old master is restored.
 * 1DF2C0: walking/secondary walking graphic remap first (absent new graphic
 * is skipped), then 267C20. 1 = completed, -1 = diagnosed missing service. */
int ps2_func_267C20(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_object_master_change_view_t *view);
int ps2_func_1DF2C0(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_object_master_change_view_t *view);
/* Original RGE unit vt+68 139DE0: 1DCAA0 with view->master_change, then
 * 138D10(fCC). */
int ps2_func_139DE0(ps2_object_t *self, const ps2_object_master_t *master,
                    const struct ps2_action_queue_view *view);
/* Original building vt+384/+388 storage removal/addition. Modes>=4 qualify,
 * not just mode4. Removal also clears carried resource4 via actual vt+90.
 * The owner/master are reloaded at each original callback boundary.
 * 1=completed, -1=diagnosed missing service after any preceding changes. */
int ps2_func_26C1F0(ps2_object_t *self);
int ps2_func_26C2D0(ps2_object_t *self);
int ps2_func_268F40(ps2_object_t *self, int16_t id, float amount);
/* Original building vt+7C retirement: conditional actual vt+384,139E10,
 * current owner's footprint removal, then flag8000 clear. Requires the
 * actual class-selected setters/queue; no building class is installed.
 * Errors keep earlier resource/queue/state changes. */
int ps2_func_26C360(ps2_object_t *self, const struct ps2_action_queue_view *view);
/* Original child-chain predicate: an attached f1C suppresses f20 traversal. */
int ps2_func_268500(const ps2_object_t *self);
/* Original count/index queries over acyclic f20 chains. Count is suppressed
 * when self is attached; indexing is not and compares the full signed word.
 * Count returns -1 on invalid self; index returns NULL on miss/error. */
int ps2_func_268530(const ps2_object_t *self);
ps2_object_t *ps2_func_268590(const ps2_object_t *self, int32_t index);
/* Original attachment bodies, not full class vtables. 268980 appends and
 * copies x/y only; callers supply acyclic chains and a detached child.
 * 2689C0 removes a member (NULL/missing is unchanged). 268940 dispatches
 * the parent's actual vt+F0; 2685C0 reloads the head after each vt+E8.
 * Native results: 1 = completed/unchanged, -1 = diagnosed invalid service. */
int ps2_func_268980(ps2_object_t *self, ps2_object_t *child);
int ps2_func_2689C0(ps2_object_t *self, ps2_object_t *child);
int ps2_func_268940(ps2_object_t *self);
/* Original TRIBE detach extension: calls parent vt+F0, then, only after
 * f1C changes and parent master.type==80, parent vt+F8(owner,0,5,0).
 * Rechecks f1C afterwards before clearing f118; callbacks may reattach.
 * Returns native1/-1, preserving preceding mutations on diagnosed error.
 * No class table is installed. */
int ps2_func_276080(ps2_object_t *self);
int ps2_func_2685C0(ps2_object_t *self);

enum { PS2_OBJECT_SELECTION_CAPACITY = 40 };
typedef struct ps2_object_selection {
    ps2_object_t *primary;          /* player+0xCA8 */
    ps2_object_t *items[PS2_OBJECT_SELECTION_CAPACITY]; /* player+0xCAC */
    int32_t count;                  /* player+0xD50 */
    int32_t *cache;                 /* borrowed original global gp-0x78A0 */
} ps2_object_selection_t;

/* Original selection removal services on the actual borrowed player/global
 * fields. 206010 truncates the index to signed16, clears the WHOLE f36 byte,
 * shifts up to count-1 and searches backward from the original index for
 * a replacement primary. 205F70 counts non-NULL slots while scanning.
 * No UI notification, destructor or player class is supplied.
 * 1 = completed/unchanged, -1 = diagnosed invalid native storage/index. */
int ps2_func_206010(ps2_object_selection_t *self, int32_t index);
int ps2_func_205F70(ps2_object_selection_t *self, ps2_object_t *object);

typedef struct ps2_object_reference_node {
    uint8_t payload[0x24];               /* original +0x00..+0x23, preserved */
    ps2_object_t *first, *second;         /* +0x24/+0x28, borrowed */
    uint32_t f2C;
    struct ps2_object_reference_node *next; /* +0x30 */
} ps2_object_reference_node_t;

typedef struct ps2_object_reference_list {
    ps2_object_reference_node_t *head;    /* player+B90 -> +0x00 */
    int32_t count;                       /* +0x04 */
} ps2_object_reference_list_t;

/* Original pending-reference removal. Lists own malloc-compatible nodes,
 * not the referenced objects. Remove unlinks/frees the first matching node;
 * purge saves next before removing every node whose first OR second equals
 * object (including NULL), and leaves unrelated payloads unchanged.
 * Counter decrement wraps as a signed word. No command execution or list
 * producer is supplied. 1 = completed/unchanged, -1 = invalid native list. */
int ps2_func_317410(ps2_object_reference_list_t *self, ps2_object_reference_node_t *node);
int ps2_func_316010(ps2_object_reference_list_t *self, ps2_object_t *object);

typedef struct {
    int32_t id;
    uint32_t data;                       /* opaque original second word */
} ps2_object_index_record_t;

typedef struct ps2_object_index {
    ps2_object_index_record_t **records;  /* original +0x00 */
    int32_t *counts;                     /* +0x08 */
    int32_t enabled;                     /* +0x10, full-word gate */
    size_t category_count;
    const size_t *capacities;            /* native backing bounds */
} ps2_object_index_t;

/* Original per-category id removal, needed by object vt+74. Returns the
 * removed index, 0 for an empty category, or -1 for disabled/missing id.
 * The id/category arguments are full words. First match wins; swap-last
 * copies both opaque words bit-for-bit and leaves the stale final record.
 * The counter is reread AFTER the copy and decremented with word wrapping.
 * Native storage errors also return -1, with diagnostics and no mutations. */
int32_t ps2_func_328300(ps2_object_index_t *self, int32_t id, int32_t category);
/* Complete matching producer: reads the actual global object-id table,
 * appends duplicates, and packs floor(x)/floor(y) low bytes into data's high
 * half (low half zero). Rereads/increments the count after the writes.
 * No allocation. Disabled/absent objects do not access
 * the category arrays. 1 = completed/unchanged, -1 = native storage error. */
int ps2_func_328230(ps2_object_index_t *self, const ps2_object_registry_t *registry,
                    int32_t id, int32_t category);
/* Original nearest-record query, only reader of the index (from 14EE90).
 * Category must be 0 <= category < enabled (+0x10). Distance to the packed
 * tile bytes is floor(0.61 + 1.4*min) + (max-min); the first strictly
 * smaller record not present in exclude[0..count) wins. Its data low byte
 * receives min(distance, 255). The native fourth argument is unused and
 * omitted. Returns the borrowed record or NULL. */
ps2_object_index_record_t *ps2_func_3283C0(ps2_object_index_t *self, int32_t x, int32_t y,
                                           int32_t category, const int32_t *exclude,
                                           int32_t exclude_count);

/* Original movement predicates: mode2 tests actual speed vt+114 ==0;
 * mode1 requires height and both footprint extents not <=0 (NaNs retain
 * the original unordered comparisons). Modes3/4 return1, all others0.
 * Returns0/1 or a diagnosed-1; no path/class/world is constructed. */
int ps2_func_26AC40(const ps2_object_t *self, int32_t mode);

/* Original flag helpers. 26AD30 tests the entire enabled argument, not its
 * low byte; the store keeps the low 16 mask bits. Query returns 0/1,
 * mutations return 1, and invalid native objects return -1 diagnostically. */
int ps2_func_26AD20(const ps2_object_t *self, uint32_t mask);
int ps2_func_26AD30(ps2_object_t *self, uint32_t mask, int32_t enabled);
int ps2_func_26AD60(ps2_object_t *self, uint32_t mask);

/* Original flag-1 transition: compares the low enabled byte, then uses the
 * full argument in its deferred flag-2 branches. Disabling an already
 * registered object calls its actual owner remove/add methods and saves
 * the new player index without selecting an ID. 1 = completed/no change,
 * -1 = diagnosed native error; preceding mutations are not rolled back.
 * Does not supply TRIBE methods or a class initializer. */
int ps2_func_26A540(ps2_object_t *self, int32_t enabled);
/* Original RGE reference-count methods. Additional virtual arguments are
 * ignored by these base bodies; derived classes must use their real methods.
 * The counter saturates only on increment at250; removal does not clamp
 * an already larger byte. Prior mutations survive diagnosed service errors. */
int ps2_func_269030(ps2_object_t *self, ps2_object_t *source,
                    int16_t kind, int32_t mode);
int ps2_func_269060(ps2_object_t *self, ps2_object_t *source);
/* Original derived removal uses the pure151E70 counter decrement, not
 * RGE269060's registration transition.196500 then notifies actual vt+168
 * when source.id>=0; a later native error preserves the decrement.
 * The pooled common vt+20 tables all select147BD0.196AD0 narrows the
 * first3 arguments for that state call, but preserves full words for
 * owner vt+118. Missing real class services return a diagnosed-1.
 * These typed dispatch capabilities do not install a game-world class. */
int ps2_func_151E70(ps2_object_t *self);
int ps2_func_196500(ps2_object_t *self, ps2_object_t *source);
int ps2_func_196AD0(ps2_object_t *self, int32_t sender, int32_t target,
                     int32_t event, int32_t value0, int32_t value1, int32_t value2);

/* Constructor cleanup of +0x58/+0x5C/+0x5E, not object destruction.
 * f58 must be NULL or owned malloc/calloc/realloc storage. Does not
 * destroy referenced payloads. 1 = reset, -1 = invalid native object. */
int ps2_func_26A420(ps2_object_t *self);

/* Original visual height; missing master and type-80 flag-0x800 return zero.
 * 1 = success, -1 = diagnosed invalid object/output (output unchanged). */
int ps2_func_3675D0(const ps2_object_t *self, float *height);

/* Original elevation setters: mode 0 replaces z, mode 1 only raises it,
 * other modes preserve it. Derived 1DD650 also updates flag 0x20 according
 * to equality with the requested elevation and current tile presence.
 * 367F60 dispatches by pool_type (<30 base, otherwise derived).
 * 1 = success with resulting z, -1 = diagnosed invalid object/master/output.
 * No tile registration, movement or world construction is performed. */
int ps2_func_267380(ps2_object_t *self, float elevation, float *result);
int ps2_func_1DD650(ps2_object_t *self, float elevation, float *result);
int ps2_func_367F60(ps2_object_t *self, float elevation, float *result);

/* Original base position update, not pathfinding or an object constructor.
 * The explicit view supplies actual global map/obstruction services and
 * the original map limits/scales; it never falls back to a sandbox/world.
 * Uses the real occupancy, vision vmethods, height and obstruction bodies.
 * f1C !=NULL returns original height0 without reading view or coordinates.
 * Otherwise preserves callback order, 0.001f upper clamp, all17 slopes,
 * the original out-of-table flat case, and signed-short projection wrapping.
 * The output is TERRAIN height, not necessarily the object's resulting z.
 * 1=completed, -1=diagnosed native error without rollback/output mutation.
 * Borrowed maps/tiles/view must stay live and stable in shape; actual
 * global occupancy must manage this object's owner map when accessed.
 * No class vptr is installed and derived position overrides are separate. */
int ps2_func_266D20(ps2_object_t *self, const ps2_object_motion_view_t *view,
                    float x, float y, float z, float *terrain_height);
/* Marks the original footprint through owner->registry->map and 1C9E00.
 * Uses SDK truncation/saturation and low-word bound arithmetic; object z
 * does not participate. Requires a master and a borrowed live map.
 * 1 = success (including a wholly outside footprint), -1 = diagnosed error. */
int ps2_func_26A460(const ps2_object_t *self);

typedef struct ps2_object_motion_tick_view {
    const ps2_path_world_view_t *owner_world; /* actual owner's world/list/step */
    ps2_path_world_view_t *game_world;        /* actual global game+404 */
    const ps2_object_registry_t *game_registry;
    const ps2_path_cache_view_t *cache;
    ps2_path_collision_search_view_t *collision;
    ps2_path_tile_search_view_t *tile;        /* actual global A97F10 controller */
    const ps2_object_segment_query_view_t *segment;
    const ps2_object_point_query_view_t *point;
    const ps2_object_region_view_t *terrain;
    const ps2_object_derived_motion_view_t *motion;
    const struct ps2_sprite_creation_view *sprites;
    ps2_object_ignore_workspace_t *ignored; /* immovable actual9391D0/count */
    int32_t *allowed;                       /* actual9393E0, shared with collision */
    size_t allowed_slots;
    const int32_t *grid_enabled, *polygon_enabled, *tile_enabled;
    const float *axis, *half_sine, *fallback_point; /* actual global backing */
    float *scratch;                         /* shared E4A088 */
    ps2_path_node_t *temporary;              /* initialized, immovable stack-node backing */
    ps2_path_search_node_t **detached;        /* retained failed search constructor */
    ps2_path_chain_t **pending_chain;        /* retained unattached allocation on error */
} ps2_object_motion_tick_view_t;

/* Complete original2209-word movement integrator, not a class constructor.
 * Resources and current virtuals are borrowed and checked at their accesses.
 * Preserves wait/search gates, chain ownership/swaps, full route fallbacks,
 * shared workspaces, original0/1/2 results and mutations before diagnosed-1.
 * Tile search receives the original NULL cost output, not a global float.
 * Before another search, callers must recover/clear pending_chain and
 * detached and release temporary's owned payloads. Failed output nodes stay
 * in the real game-world list; no rollback or finally cleanup is invented.
 * No partial runtime table, synthetic world, substitute route or tick installed. */
int ps2_func_1E0500(ps2_object_t *self, const ps2_object_motion_tick_view_t *view);
/* Original tail jump into 1E0500; same borrowed context and effect contract. */
int ps2_func_1E04F0(ps2_object_t *self, const ps2_object_motion_tick_view_t *view);

#endif
