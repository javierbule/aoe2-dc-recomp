#ifndef AOE2DC_PS2_COMBAT_H
#define AOE2DC_PS2_COMBAT_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_action.h"
#include "ps2_action_attack.h"
#include "ps2_math.h"
#include "ps2_object.h"
#include "ps2_sound.h"
#include "ps2_sprite.h"
#include "ps2_technology.h"
#include "ps2_tribe.h"
#include "ps2_visibility.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PS2_ELF_ATAN_VADDR = 0x004D2310u,
    PS2_ELF_HALF_SINE_VADDR = 0x004D3320u,
    PS2_ATAN_TABLE_LEN = 1025,
    PS2_HALF_SINE_LEN = 2048,
    PS2_ELF_CLIFF_ARCS_VADDR = 0x00486C70u,
    PS2_CLIFF_ARC_COUNT = 25,
    PS2_DIAGONAL_COSTS_LEN = 256
};

/* Original static math tables extracted from AGE2.ELF PT_LOAD plus A* costs. */
typedef struct {
    float atan_table[PS2_ATAN_TABLE_LEN];
    float half_sine[PS2_HALF_SINE_LEN];
    int32_t diagonal_costs[PS2_DIAGONAL_COSTS_LEN];
    float cliff_arcs[PS2_CLIFF_ARC_COUNT][4]; /* by picture: two arcs that look down */
} ps2_math_tables_t;

/* Loads atan_table[1025] and half_sine[2048] from AGE2.ELF PT_LOAD segments
 * and populates diagonal_costs[i] = (float)(i * 22 + i / 2). 0 on success, -1 error. */
int ps2_math_tables_load(ps2_math_tables_t *out, const char *elf_path);

typedef struct ps2_combat_damage_view {
    const ps2_object_terrain_tables_t *terrain_tables;
    const ps2_los_tables_t *los_tables;
    const ps2_sound_view_t *sound;
    const ps2_action_queue_view_t *queue;
    const ps2_object_damage_view_t *damage_view;
    const struct ps2_sprite_creation_view *sprites;
    const ps2_math_tables_t *math;
    const ps2_map_objects_t *map_objects;  /* what stands on each tile, for 2777A0 */
    const uint32_t *world_time_ms;
    int32_t cheat_instant_kill; /* gp-7640 game+9C4 != 0 gate for instant villager/hero rules */
    uint8_t heights; /* PS2_RULES_HEIGHTS */
    int (*spawn_projectile)(ps2_object_t *attacker, const ps2_object_master_t *proj_master,
                            float x, float y, float z,
                            ps2_object_t **out_proj); /* overrides/uses master->create */
    /* Player vt+A4: create an object of that player's own master. */
    int (*create_object)(ps2_object_player_t *player, int32_t id, float x, float y, float z,
                         ps2_object_t **out);
    /* PS2_RULES_COUNTS: 26EF50 for buildings and all the counts of 274320. */
    uint8_t full_counts;
    int (*give_to_gaia)(ps2_object_t *object); /* vt+58 with the first player */
    /* 27B700 on the player's time line: 5 a wonder, 7 a castle razed. */
    int (*razed_event)(ps2_object_player_t *player, uint32_t kind, int32_t victim);
} ps2_combat_damage_view_t;

/* Task lookup & auto-task helpers matching SLES-50282. */
ps2_object_task_t *ps2_func_1C2680(const ps2_object_master_t *master, int32_t task_index);
int ps2_func_139730(const ps2_object_action_list_t *list, int32_t kind);
int ps2_func_13A870(ps2_object_t *self, int32_t task_index,
                    const ps2_action_queue_view_t *view);

/* Unit resource carry (vt+94) and HP heal/add (vt+98). */
int ps2_func_268F50(ps2_object_t *self, int32_t add_mode, int32_t clamp_cap, float amount);
int ps2_func_268FB0(ps2_object_t *self, float amount);

/* Combat reload/range/visibility queries (vt+A0, vt+124, vt+128, vt+100). */
int ps2_func_1962A0(const ps2_object_t *self);
int ps2_func_197CB0(const ps2_object_t *self, float *out);
int ps2_func_197CC0(const ps2_object_t *self, float *out);
int ps2_func_197F40(const ps2_object_t *self, const ps2_object_player_t *player);

/* Facet step delta (1DCB30) and smooth turning (1DCC50, vt+2E4). */
int ps2_func_1DCB30(const ps2_object_t *self, const ps2_object_t *target,
                    float x, float y, const float atan_table[PS2_ATAN_TABLE_LEN],
                    float *out);
int ps2_func_1DCC50(ps2_object_t *self, ps2_object_t *target, float x, float y,
                    uint32_t world_time_ms, const float atan_table[PS2_ATAN_TABLE_LEN],
                    const struct ps2_sprite_creation_view *sprites);

/* Elevation multiplier (274C90, vt+108) and armor-subtracted damage (1960D0, vt+88). */
int ps2_func_277450(const ps2_object_t *self, const ps2_object_t *target,
                    const ps2_combat_damage_view_t *view);
int ps2_func_276CA0(const ps2_object_t *self, int16_t attacker_class);
int ps2_func_368B60(const ps2_object_t *self, const ps2_object_t *target,
                    const ps2_combat_damage_view_t *view, float *out);
int ps2_func_1960D0(const ps2_object_t *self, int32_t n_atk,
                    const ps2_technology_attack_t *attacks, float factor,
                    const ps2_object_terrain_tables_t *terrain_tables, float *out);

/* Direct/ranged hit application and projectile firing (195F40, 274320, 195DD0, 195660, 1D8650). */
int ps2_func_195F40(ps2_object_t *self, float factor, int32_t n_atk,
                    const ps2_technology_attack_t *attacks,
                    ps2_object_player_t *attacker_player, ps2_object_t *attacker,
                    const ps2_combat_damage_view_t *view);
int ps2_func_26EF50(ps2_object_t *self, float factor, int32_t n_atk,
                    const ps2_technology_attack_t *attacks,
                    ps2_object_player_t *attacker_player, ps2_object_t *attacker,
                    const ps2_combat_damage_view_t *view);
int ps2_func_274320(ps2_object_t *self, float factor, int32_t n_atk,
                    const ps2_technology_attack_t *attacks,
                    ps2_object_player_t *attacker_player, ps2_object_t *attacker,
                    const ps2_combat_damage_view_t *view);
int ps2_func_195DD0(ps2_object_t *self, ps2_object_t *target, ps2_object_t *source,
                    float x, float y, float z, float factor,
                    const ps2_combat_damage_view_t *view);
int ps2_func_275700(ps2_object_t *self, ps2_object_t *target, ps2_object_t *source,
                    float x, float y, float z, float factor,
                    const ps2_combat_damage_view_t *view);
/* Damage of master+FC tiles around (x, y). */
int ps2_func_2777A0(ps2_object_t *self, ps2_object_t *source, const ps2_object_t *skip,
                    const ps2_object_t *target, float x, float y,
                    const ps2_combat_damage_view_t *view);
int ps2_func_1D8650(ps2_object_t *projectile, ps2_object_t *attacker, ps2_object_t *target,
                    float max_range, uint32_t shot,
                    const ps2_action_queue_view_t *queue);
int ps2_func_1D8710(ps2_object_t *projectile, ps2_object_t *attacker, ps2_object_t *target,
                    float x, float y, float z, float max_range, uint32_t shot,
                    const ps2_action_queue_view_t *queue);
int ps2_func_274FD0(ps2_object_t *self, ps2_object_t *target, ps2_object_t *source,
                    const ps2_combat_damage_view_t *view);
/* The same attack at a point of the ground. */
int ps2_func_274D20(ps2_object_t *self, ps2_object_t *source, float x, float y, float z,
                    const ps2_combat_damage_view_t *view);
int ps2_func_195660(ps2_object_t *self, ps2_object_t *target, ps2_object_t *source,
                    const ps2_combat_damage_view_t *view);

/* Kind9 attack range/LOS/turn check (3499D0). */
int ps2_func_3499D0(ps2_action_state_t *self, int32_t *word,
                    const ps2_action_attack_view_t *view);

/* Nearest object lookup in a player list (1EC080). */
int ps2_func_1EC080(const ps2_object_list_t *list, int32_t id_a, int32_t id_b,
                    uint8_t filter_state, int32_t state, ps2_object_t *reference,
                    float x, float y, ps2_object_t **result);

/* Trail creation (266780, 1DCA30). */
int ps2_func_266780(ps2_object_t *self, const ps2_combat_damage_view_t *view,
                    ps2_object_t **out_trail);
int ps2_func_1DCA30(ps2_object_t *self, const ps2_combat_damage_view_t *view,
                    ps2_object_t **out_trail);

#ifdef __cplusplus
}
#endif

#endif
